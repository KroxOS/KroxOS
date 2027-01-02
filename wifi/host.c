/* The card, seen from a program. On Linux through VFIO: the IOMMU lets the card reach our memory and nothing else. */
#include "all.h"
#include "krox.h"
#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <linux/vfio.h>
struct pci_dev card; static struct pci_bus bus0; const char *fw_dir = "/usr/lib/firmware"; bool pretend;
static u8 fake_cfg[4096]; static int box = -1, grp = -1, dev = -1, irq = -1; static u64 cfg_at; static void *bar; static size_t bar_len; static char addr[32], drv_before[64];
enum { ARENA = 64 << 20, UNIT = 256, UNITS = ARENA / UNIT }; static u8 *arena; static u64 IOVA = 0x10000000; static u32 arena_len = ARENA, units = UNITS; static int own = -1; /* our own kernel: /dev/krox-card */ static u32 big[UNITS]; static u8 used[UNITS]; static u32 hint;
/* How the card is started (KROX_MODE): 1 from a reset, 2 short packets, 4 memory without cache, 8 what it is to read is put out of the processor's cache by hand */
static u32 mode = 1; bool by_hand; static struct { u8 *p; size_t n; } rings[48];
static void out(const void *p, size_t n) { const u8 *a = (const u8 *)((uintptr_t)p & ~63ul), *e = (const u8 *)p + n; for (; a < e; a += 64) __builtin_ia32_clflush(a); __sync_synchronize(); }
void hand_rings(void) { for (int i = 0; i < 48; i++) if (rings[i].p) out(rings[i].p, rings[i].n); }
static u32 envn(const char *n, u32 v) { const char *s = getenv(n); return s ? (u32)strtoul(s, NULL, 0) : v; }
/* What Linux writes is 2; the tests write other things to see the card refuse (KROX_LOCK). */
u32 host_lock(void) { return envn("KROX_LOCK", 2) & 3; }
/* memory for the card */
void *arena_get(size_t n) { u32 k = (u32)((n + UNIT - 1) / UNIT), run = 0; for (int pass = 0; pass < 2; pass++) { for (u32 i = pass ? 0 : hint; i < units; i++) { if (used[i]) { run = 0; i += big[i] ? big[i] - 1 : 0; continue; } if (++run == k) { u32 a = i + 1 - k; memset(used + a, 1, k); big[a] = k; hint = i + 1; return arena + (size_t)a * UNIT; } } run = 0; hint = 0; } fprintf(stderr, "no memory left for the card\n"); return NULL; }
void arena_put(void *p) { if (!p) return; u32 a = (u32)((u8 *)p - arena) / UNIT; if (a >= units || !big[a]) { fprintf(stderr, "memory given back twice\n"); abort(); } memset(used + a, 0, big[a]); big[a] = 0; if (a < hint) hint = a; }
static void *page_get(size_t n) { u32 k = (u32)((n + 4095) / 4096 * 16), run = 0; for (u32 i = 0; i < units; i++) { if (used[i]) { run = 0; continue; } if (!run && i % 16) continue; if (++run == k) { u32 a = i + 1 - k; memset(used + a, 1, k); big[a] = k; return arena + (size_t)a * UNIT; } } return NULL; }
void *dma_get(size_t n, dma_addr_t *at) { u8 *p = page_get(n); if (!p) return NULL; memset(p, 0, n); *at = IOVA + (u64)(p - arena); for (int i = 0; i < 48; i++) if (!rings[i].p) { rings[i].p = p; rings[i].n = n; break; } if (by_hand) out(p, n); return p; } void dma_put(void *p, size_t n) { (void)n; for (int i = 0; i < 48; i++) if (rings[i].p == p) rings[i].p = NULL; arena_put(p); }
dma_addr_t dma_in(void *p, size_t n, bool to) { (void)to; u8 *b = p; if (b < arena || b + n > arena + arena_len) { fprintf(stderr, "the card was given memory it cannot reach\n"); abort(); } if (by_hand) out(p, n); __sync_synchronize(); return IOVA + (u64)(b - arena); } void dma_out(dma_addr_t a, size_t n) { if (by_hand) out(arena + (a - IOVA), n); __sync_synchronize(); }
/* its settings */
int host_cfg(bool w, unsigned off, unsigned n, u32 *v) { if (off + n > 4096) return -EINVAL; if (own >= 0 && !pretend) { struct { u32 off, n, v; } c = { off, n, w ? *v : 0 }; int r = ioctl(own, w ? 0x5703 : 0x5702, &c); if (!w) *v = r ? 0 : c.v; return r ? -EIO : 0; } if (pretend) { if (w) memcpy(fake_cfg + off, v, n); else { *v = 0; memcpy(v, fake_cfg + off, n); } return 0; } if (off + n > 256 && getenv("KROX_NOEXT")) { if (!w) *v = 0; return -EINVAL; } ssize_t r = w ? pwrite(dev, v, n, (off_t)(cfg_at + off)) : (*v = 0, pread(dev, v, n, (off_t)(cfg_at + off))); return r == (ssize_t)n ? 0 : -EIO; }
void *host_bar(int n, size_t *l) { if (n != 2) { *l = 0; return NULL; } *l = bar_len; return bar; }
/* The card that is not there: knows its address and agrees to everything. */
u32 pretend_read(const volatile void *p) { size_t o = (size_t)((const u8 *)p - (u8 *)bar); u32 v = *(const volatile u32 *)p; static const u8 fuse[] = { 0, 0, 0, 0, 0x38, 0x08, 2, 0, 0, 0xaa, 0xbb, 1, 0x35, 0x9d, 1, 1 }; if (o == 0x30) { u32 a = v >> 16 & 0x7ff; return (v & ~0xffu) | 1u << 29 | (a < sizeof fuse ? fuse[a] : 0xff); }
    /* what it can do: one stream each way */ if (o == 0x8164) return v | 1; if (o == 0x8150) return 3 | 4 << 8 | 1 << 16; if (o == 0x8154) return 1; if (o == 0x815c) return 1 << 8 | 1 << 16;
    /* pages: all free */ if (o == 0x8a9c) { u32 m = *(u32 *)((u8 *)bar + 0x8a94) & 0x1fff; return m | m << 16; }
    return v; }
#ifdef TESTAP
void ap_hear(u8 *f, unsigned n, bool enc, int ch); void ap_time(void);
/* The card says which packets are gone: into the ring it has for that. */
static void pretend_done(u16 seq, int qsel) { u8 *r = bar; u32 ring = *(u32 *)(r + 0x1108), num = *(u16 *)(r + 0x1022); u16 *ix = (u16 *)(r + 0x1054); if (ring < IOVA || !num) return; u32 hw = ix[1] % num; struct { u16 size, tag; u32 at; } __attribute__((packed)) *bd = (void *)(arena + (ring - IOVA) + hw * 8); u32 *d = (u32 *)(arena + (bd->at - IOVA)); memset(d, 0, 24); d[0] = 24 | 3u << 14; d[1] = 4 | 10u << 24; d[5] = (u32)seq << 16 | (u32)qsel << 8; ix[1] = (u16)((hw + 1) % num); *(u32 *)(r + 0x10b4) |= 1; }
static void pretend_sent(size_t o, u16 from, u16 upto) {
    int c = (int)(o - 0x1058) / 4; if (o == 0x1078) c = 8; if (c > 8 || c < 0) return; u32 ring = *(u32 *)((u8 *)bar + 0x1110 + c * 8), num = *(u16 *)((u8 *)bar + 0x1024 + c * 2); if (ring < IOVA || !num) return; static u8 f[2400];
    for (u32 i = from % num; i != upto % num; i = (i + 1) % num) { struct { u16 len, opt; u32 at; } __attribute__((packed)) *bd = (void *)(arena + (ring - IOVA) + i * 8), *a; u32 *wd = (u32 *)(arena + (bd->at - IOVA)); int body = bd->len >= 24 + 24 + 8 + 8 ? 48 : 24; u16 seq = *(u16 *)((u8 *)wd + body) & 0x7fff; a = (void *)((u8 *)wd + body + 8); if (a->at < IOVA || a->len > sizeof f) { fprintf(stderr, "AP: a packet with a wrong address\n"); abort(); } memcpy(f, arena + (a->at - IOVA), a->len); bool enc = body == 48 && wd[6 + 2] & 1 << 8; int q = (int)(wd[2] >> 17 & 63); pretend_done(seq, q); ap_hear(f, a->len, enc, c); }
}
#endif
/* Rings to the card: everything handed over has been taken at once. */
void pretend_write16(u16 v, volatile void *p) { size_t o = (size_t)((u8 *)p - (u8 *)bar); if ((o >= 0x1058 && o <= 0x1080) || o == 0x137c || o == 0x1380) {
#ifdef TESTAP
    u16 was = ((volatile u16 *)p)[1]; ((volatile u16 *)p)[1] = v; if (o >= 0x1058 && o <= 0x1078) pretend_sent(o, was, v);
#else
    ((volatile u16 *)p)[1] = v;
#endif
} }
/* A packet arrives: a header of the card (long form), then the frame. */
void pretend_rx(const u8 *f, u32 n, int type, u32 w3);
void pretend_rx(const u8 *f, u32 n, int type, u32 w3) {
    u8 *r = bar; u32 ring = *(u32 *)(r + 0x1100), num = *(u16 *)(r + 0x1020); u16 *ix = (u16 *)(r + 0x1050); if (ring < IOVA || ring >= IOVA + ARENA || !num) return; u32 hw = ix[1] % num; if ((hw + 1) % num == ix[0]) return;
    struct { u16 size, tag; u32 at; } __attribute__((packed)) *bd = (void *)(arena + (ring - IOVA) + hw * 8); if (bd->at < IOVA || bd->at >= IOVA + ARENA || bd->size < n + 36) return; u32 *d = (u32 *)(arena + (bd->at - IOVA)); memset(d, 0, 36); d[0] = (n + 36) | 3u << 14; d[1] = n | (u32)type << 24 | 1u << 31; static u32 burst; d[2] = 4u << 16 | (++burst & 7) << 4; d[4] = w3; memcpy(d + 9, f, n); ix[1] = (u16)((hw + 1) % num); *(u32 *)(r + 0x10b4) |= 1;
}
/* Three networks nobody has, then rubbish: what the air brings must never break us. */
int pretend_bad; static void pretend_air(void) {
    static u64 next; static u32 k; if (now_us() < next) return; next = now_us() + 3000; u8 f[600] = { 0x80 }; memset(f + 4, 255, 6); u32 w = k++ % (pretend_bad ? 40 : 3); static const char *nm[3] = { "Deneme WPA2", "Deneme WPA3", "Deneme acik" }; static const u8 rsn[3][22] = { { 48, 20, 1, 0, 0, 15, 172, 4, 1, 0, 0, 15, 172, 4, 1, 0, 0, 15, 172, 2, 0, 0 }, { 48, 20, 1, 0, 0, 15, 172, 4, 1, 0, 0, 15, 172, 4, 1, 0, 0, 15, 172, 8, 0xc0, 0 } };
    if (w < 3 && hw0 && hw0->conf.chandef.chan && hw0->conf.chandef.chan->band != NL80211_BAND_2GHZ) return;
    if (w < 3) { u32 n = 36; f[10] = f[16] = 2; f[15] = f[21] = (u8)(w + 1); f[32] = 100; f[34] = w < 2 ? 0x11 : 1; f[n++] = 0; f[n++] = 11; memcpy(f + n, nm[w], 11); n += 11; f[n++] = 3; f[n++] = 1; f[n++] = (u8)(w * 5 + 1); memcpy(f + n, "\1\x8\x82\x84\x8b\x96\x0c\x12\x18\x24\x32\4\x30\x48\x60\x6c\5\4\0\2\0\0\xdd\7\0\x50\xf2\2\0\1\0", 31); n += 31; if (w < 2) { memcpy(f + n, rsn[w], 22); if (!w && getenv("AP_PLAY") && !strcmp(getenv("AP_PLAY"), "psk256")) f[n + 19] = 6; n += 22; } pretend_rx(f, n + 4, 0, 0); return; }
    u8 g[900]; get_random_bytes(g, sizeof g); u32 n = (g[0] | g[1] << 8) % 560; if (w & 1) { memcpy(g + 2, f, 10); g[2] = w & 2 ? 0x80 : 0x50; } pretend_rx(g + 2, n, w % 5 ? 0 : g[899] % 12, w % 7 ? 0 : g[898] << 8);
}
void pci_set_master(struct pci_dev *d) { u16 c; pci_read_config_word(d, 4, &c); pci_write_config_word(d, 4, c | 6); }
int pci_find_ext_capability(struct pci_dev *d, int id) { int o = 0x100; for (int i = 0; i < 64 && o >= 0x100; i++) { u32 h; if (pci_read_config_dword(d, o, &h) || !h || h == ~0u) return 0; if ((int)(h & 0xffff) == id) return o; o = (int)(h >> 20) & 0xffc; } return 0; }
static int pcie_cap(struct pci_dev *d) { u8 p; pci_read_config_byte(d, 0x34, &p); for (int i = 0; i < 48 && p; i++) { u8 id; pci_read_config_byte(d, p, &id); if (id == 0x10) return p; pci_read_config_byte(d, p + 1, &p); } return 0; }
int pcie_capability_read_word(struct pci_dev *d, int o, u16 *v) { int c = pcie_cap(d); *v = 0; return c ? pci_read_config_word(d, c + o, v) : -EINVAL; } int pcie_capability_set_word(struct pci_dev *d, int o, u16 b) { int c = pcie_cap(d); u16 v; if (!c) return -EINVAL; pci_read_config_word(d, c + o, &v); return pci_write_config_word(d, c + o, v | b); }
/* firmware files, also packed ones */
int firmware_part(const struct firmware **f, const char *name, void *buf, size_t size, size_t off) { const struct firmware *a; int r = request_firmware(&a, name, NULL); if (r) return r; size_t n = off < a->size ? min(size, a->size - off) : 0; memcpy(buf, a->data + off, n); struct firmware *o = calloc(1, sizeof *o); o->size = n; o->data = buf; *f = o; release_firmware(a); return 0; }
int request_firmware(const struct firmware **out, const char *name, struct device *d) {
    (void)d; *out = NULL; char p[512]; FILE *f; bool pipe = false; snprintf(p, sizeof p, "%s/%s", fw_dir, name); f = fopen(p, "rb"); if (!f) { snprintf(p, sizeof p, "%s/%s.zst", fw_dir, name); if (access(p, R_OK)) return -ENOENT; snprintf(p, sizeof p, "zstd -dcq '%s/%s.zst'", fw_dir, name); f = popen(p, "r"); pipe = true; if (!f) return -ENOENT; }
    size_t cap = 4 << 20, n = 0, r; u8 *b = malloc(cap); while (n < cap && (r = fread(b + n, 1, cap - n, f))) n += r; int e = pipe ? pclose(f) : fclose(f); if (e || !n) { free(b); return -ENOENT; } struct firmware *w = calloc(1, sizeof *w); w->size = n; w->data = b; *out = w; u8 h[32]; void sha256(const void *, size_t, u8 *); sha256(b, n, h); printf("firmware: %s, %zu KB, %02x%02x%02x%02x\n", name, n / 1024, h[0], h[1], h[2], h[3]); return 0;
}
void release_firmware(const struct firmware *f) { if (!f) return; free((void *)f); }
/* ---- finding and taking it ---- */
static bool put(const char *path, const char *t) { int f = open(path, O_WRONLY); if (f < 0) return false; bool ok = write(f, t, strlen(t)) == (ssize_t)strlen(t); close(f); return ok; }
static u32 hex(const char *d, const char *n) { char p[128], b[32] = ""; snprintf(p, sizeof p, "/sys/bus/pci/devices/%s/%s", d, n); int f = open(p, O_RDONLY); if (f < 0) return 0; ssize_t r = read(f, b, sizeof b - 1); close(f); return r > 0 ? (u32)strtoul(b, NULL, 16) : 0; }
static void base(const char *link, char *o, size_t n) { char b[256]; ssize_t r = readlink(link, b, sizeof b - 1); *o = 0; if (r > 0) { b[r] = 0; char *s = strrchr(b, '/'); snprintf(o, n, "%s", s ? s + 1 : b); } }
static int fail(const char *w) { fprintf(stderr, "%s: %s\n", w, strerror(errno)); return -1; }
/* On our own kernel the card, its registers and the memory it may reach come from one place. */
static int own_open(void) {
    if (pretend) { arena = mmap(NULL, ARENA, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); return arena == MAP_FAILED ? fail("memory") : 0; } struct { u32 id, sub, rev, pad; u64 blen, mem, mlen; } i; if (ioctl(own, 0x5701, &i)) return fail("/dev/krox-card"); if (!i.id) { fprintf(stderr, "No Wi-Fi card we know in this computer.\n"); return -1; }
    bar_len = i.blen; bar = mmap(NULL, bar_len, PROT_READ | PROT_WRITE, MAP_SHARED, own, 0); if (bar == MAP_FAILED) return fail("registers"); arena_len = (u32)min(i.mlen, (u64)ARENA); units = arena_len / UNIT; IOVA = i.mem; arena = mmap(NULL, arena_len, PROT_READ | PROT_WRITE, MAP_SHARED, own, 1l << 30); if (arena == MAP_FAILED) return fail("memory for the card");
    card.vendor = (u16)i.id; card.device = (u16)(i.id >> 16); card.subsystem_vendor = (u16)i.sub; card.subsystem_device = (u16)(i.sub >> 16); card.revision = (u8)i.rev; card.irq = 1; snprintf(addr, sizeof addr, "krox"); printf("card: %04x:%04x (board %04x:%04x, revision %02x), registers %zu KB\n", card.vendor, card.device, card.subsystem_vendor, card.subsystem_device, card.revision, bar_len / 1024); static const u8 way[5] = { 1 | 8, 1, 1 | 2 | 8, 8, 1 | 2 | 4 }; mode = envn("KROX_MODE", way[(envn("KROX_TRY", 1) + 4) % 5]); by_hand = mode & 8; if (ioctl(own, 0x5707, &mode)) return fail("starting the card"); printf("way %u\n", mode); { char t[900]; int q = open("/proc/krox-card", O_RDONLY); ssize_t k = q < 0 ? 0 : read(q, t, sizeof t - 1); if (k > 0) { t[k] = 0; fputs(t, stdout); } if (q >= 0) close(q); } fflush(stdout); pci_set_master(&card); return 0;
}
int host_net(bool up, const u8 *mac) { return own < 0 ? -1 : ioctl(own, up ? 0x5705 : 0x5706, mac); } void host_in(u8 *p, unsigned n) { if (own >= 0 && write(own, p, n) < 0) {} } int host_out(u8 *p, unsigned n) { return own < 0 ? -1 : (int)read(own, p, n); } int host_ear = -1; u64 host_rest = 2000;
int host_open(const char *which) {
    own = open("/dev/krox-card", O_RDWR | O_CLOEXEC); if (own < 0 && errno != ENOENT) return fail("/dev/krox-card"); if (own >= 0) { card.bus = &bus0; if (own_open()) return -1; if (!pretend) return 0; }
    mode = envn("KROX_MODE", 1); by_hand = mode & 8; IOVA = envn("KROX_IOVA", (u32)IOVA); arena_len = envn("KROX_ARENA", ARENA >> 20) << 20; if (!arena_len || arena_len > ARENA) arena_len = ARENA; units = arena_len / UNIT; if (own < 0) {
    arena = mmap(NULL, ARENA, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_POPULATE, -1, 0); if (arena == MAP_FAILED) return fail("memory");
    } card.bus = &bus0; const struct pci_device_id *id = the_driver->id_table;
#ifdef TEST_ID /* another Realtek card, only to practise taking and giving back */
    static const struct pci_device_id other[2] = { { .vendor = 0x10ec, .device = TEST_ID } }; id = other;
#endif
    if (pretend) { bar_len = 1 << 20; bar = calloc(1, bar_len); fake_cfg[0x82] = 1; *(u16 *)((u8 *)bar + 10) = 32; card.vendor = 0x10ec; card.device = (u16)id->device; return 0; }
    DIR *d = opendir("/sys/bus/pci/devices"); if (!d) return fail("/sys/bus/pci"); struct dirent *e; while ((e = readdir(d))) { if (e->d_name[0] == '.' || (which && !strstr(e->d_name, which))) continue; if (hex(e->d_name, "vendor") != 0x10ec) continue; u32 x = hex(e->d_name, "device"); for (const struct pci_device_id *i = id; i->vendor; i++) if (i->device == x) { snprintf(addr, sizeof addr, "%.31s", e->d_name); card.device = (u16)x; } } closedir(d);
    if (!addr[0]) { fprintf(stderr, "No card of this kind (10ec:%04x) in this computer.\n", id->device); return -1; }
    card.vendor = 0x10ec; card.subsystem_vendor = (u16)hex(addr, "subsystem_vendor"); card.subsystem_device = (u16)hex(addr, "subsystem_device"); card.revision = (u8)hex(addr, "revision"); printf("card: %04x:%04x at %s (board %04x:%04x, revision %02x)\n", card.vendor, card.device, addr, card.subsystem_vendor, card.subsystem_device, card.revision);
    char p[160], g[64]; snprintf(p, sizeof p, "/sys/bus/pci/devices/%s/driver", addr); base(p, drv_before, sizeof drv_before); printf("driver until now: %s\n", drv_before[0] ? drv_before : "none"); snprintf(p, sizeof p, "/sys/bus/pci/devices/%s/iommu_group", addr); base(p, g, sizeof g);
    if (!g[0]) { fprintf(stderr, "This computer's IOMMU is off. Turn on VT-d / AMD-Vi / SVM in the firmware settings; without it the card could write anywhere, and that is not done here.\n"); return -1; }
    snprintf(p, sizeof p, "/sys/kernel/iommu_groups/%s/devices", g); int n = 0; if ((d = opendir(p))) { while ((e = readdir(d))) if (e->d_name[0] != '.') { u32 cl = hex(e->d_name, "class"); if (cl >> 16 == 6) continue; n++; if (strcmp(e->d_name, addr)) printf("in the same group: %s (class %06x)\n", e->d_name, cl); } closedir(d); } if (n > 1) { fprintf(stderr, "The card shares its IOMMU group with other devices, so it cannot be taken alone.\n"); return -1; }
    if (system("modprobe vfio-pci 2>/dev/null")) fprintf(stderr, "vfio-pci could not be loaded\n");
    snprintf(p, sizeof p, "/sys/bus/pci/devices/%s/driver_override", addr); if (!put(p, "vfio-pci")) return fail("driver_override (run it with sudo)"); snprintf(p, sizeof p, "/sys/bus/pci/devices/%s/driver/unbind", addr); if (drv_before[0]) put(p, addr); put("/sys/bus/pci/drivers_probe", addr);
    snprintf(p, sizeof p, "/dev/vfio/%s", g); for (int i = 0; i < 50 && access(p, F_OK); i++) usleep(50000); grp = open(p, O_RDWR); if (grp < 0) return fail(p); struct vfio_group_status st = { .argsz = sizeof st }; if (ioctl(grp, VFIO_GROUP_GET_STATUS, &st) || !(st.flags & VFIO_GROUP_FLAGS_VIABLE)) { fprintf(stderr, "the IOMMU group cannot be used\n"); return -1; }
    box = open("/dev/vfio/vfio", O_RDWR); if (box < 0 || ioctl(grp, VFIO_GROUP_SET_CONTAINER, &box) || ioctl(box, VFIO_SET_IOMMU, VFIO_TYPE1v2_IOMMU)) return fail("IOMMU");
    struct vfio_iommu_type1_dma_map m = { .argsz = sizeof m, .flags = VFIO_DMA_MAP_FLAG_READ | VFIO_DMA_MAP_FLAG_WRITE, .vaddr = (u64)arena, .iova = IOVA, .size = arena_len }; if (ioctl(box, VFIO_IOMMU_MAP_DMA, &m)) return fail("memory for the card");
    dev = ioctl(grp, VFIO_GROUP_GET_DEVICE_FD, addr); if (dev < 0) return fail("device"); if (mode & 1) ioctl(dev, VFIO_DEVICE_RESET);
    struct vfio_region_info r = { .argsz = sizeof r, .index = VFIO_PCI_CONFIG_REGION_INDEX }; if (ioctl(dev, VFIO_DEVICE_GET_REGION_INFO, &r)) return fail("settings"); cfg_at = r.offset; r = (struct vfio_region_info){ .argsz = sizeof r, .index = VFIO_PCI_BAR2_REGION_INDEX }; if (ioctl(dev, VFIO_DEVICE_GET_REGION_INFO, &r) || !r.size) return fail("registers"); if (mode & 2) { int c = pcie_cap(&card); u32 v; if (c && !host_cfg(false, (unsigned)c + 16, 2, &v)) { v &= ~3u; host_cfg(true, (unsigned)c + 16, 2, &v); } if (c && !host_cfg(false, (unsigned)c + 8, 2, &v)) { v = (v & ~0x78f0u & ~0x10u) | 2u << 12; host_cfg(true, (unsigned)c + 8, 2, &v); } } { int c = pcie_cap(&card); u32 a = 0, b = 0; if (c) { host_cfg(false, (unsigned)c + 8, 4, &a); host_cfg(false, (unsigned)c + 16, 4, &b); } printf("way %u, line %x %x, memory %lx\n", mode, a, b, (unsigned long)IOVA); } bar_len = r.size; bar = mmap(NULL, bar_len, PROT_READ | PROT_WRITE, MAP_SHARED, dev, (off_t)r.offset); if (bar == MAP_FAILED) return fail("registers");
    pci_set_master(&card); irq = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC); char b[sizeof(struct vfio_irq_set) + 4]; struct vfio_irq_set *s = (void *)b; *s = (struct vfio_irq_set){ .argsz = sizeof b, .flags = VFIO_IRQ_SET_DATA_EVENTFD | VFIO_IRQ_SET_ACTION_TRIGGER, .index = VFIO_PCI_MSI_IRQ_INDEX, .count = 1 }; memcpy(s->data, &irq, 4); if (ioctl(dev, VFIO_DEVICE_SET_IRQS, s)) { printf("no MSI, asking the card regularly instead\n"); close(irq); irq = -1; }
    card.irq = 1; printf("taken: registers %zu KB, %s\n", bar_len / 1024, irq >= 0 ? "MSI" : "polling"); return 0;
}
/* The card's state at two moments: before it is woken, and before its program is sent. Written down where it works (KROX_SAVE), compared where it does not. */
static const struct { u32 a, n; } part[] = { { 0, 0x400 }, { 0x1000, 0x400 }, { 0x8000, 0xd00 } }; enum { WORDS = 0x1500 / 4 }; static u32 seen[2][WORDS]; static int cuts[2] = { -1, -1 };
void host_look(int when, int cut) {
    if (pretend || cuts[when] >= 0) return; cuts[when] = cut; u32 k = 0; for (size_t p = 0; p < ARRAY_SIZE(part); p++) for (u32 o = 0; o < part[p].n; o += 4) seen[when][k++] = *(volatile u32 *)((u8 *)bar + part[p].a + o);
    const char *f = getenv("KROX_SAVE"); if (when && f) { FILE *o = fopen(f, "wb"); if (o) { fwrite(seen, sizeof seen, 1, o); fclose(o); printf("state of the card written to %s\n", f); } }
}
static void differ(void) {
    static u32 good[2][WORDS]; FILE *f = fopen("/usr/share/krox/wifi-good.bin", "rb"); if (!f) return; size_t r = fread(good, sizeof good, 1, f); fclose(f); if (r != 1) return;
    for (int w = 0; w < 2; w++) { if (cuts[w] < 0) continue; printf("%s it differs (place good now):", w ? "Before sending" : "Asleep"); int n = 0; u32 k = 0; for (size_t p = 0; p < ARRAY_SIZE(part); p++) for (u32 o = 0; o < part[p].n; o += 4, k++) { u32 a = part[p].a + o; if (good[w][k] == seen[w][k] || (a >= 0x10d8 && a < 0x1300)) continue; if (n++ < 90) printf("%s%x %x %x;", n % 6 == 1 ? "\n  " : " ", a, good[w][k], seen[w][k]); } printf("\n  %d places\n", n); }
}
/* It did not start: what the card and the line say about it, before anything is reset. */
void host_why(void) {
    if (pretend || !bar || bar == MAP_FAILED) return; static const u16 at[] = { 0x1e0, 0x83f0, 0xf4, 0x1000, 0x1010, 0x101c, 0x1080, 0x1038, 0x1160, 0x1164, 0x10b4, 0x11c4, 0x11d8, 0x16c, 0x1f4 }; printf("card says:"); for (size_t i = 0; i < ARRAY_SIZE(at); i++) printf(" %x=%x", at[i], *(volatile u32 *)((u8 *)bar + at[i]));
    int c = pcie_cap(&card), a = pci_find_ext_capability(&card, 1); u32 s = 0, u = 0, k = 0, cmd = 0; host_cfg(false, 4, 4, &cmd); if (c) host_cfg(false, (unsigned)c + 8, 4, &s); if (a) { host_cfg(false, (unsigned)a + 4, 4, &u); host_cfg(false, (unsigned)a + 16, 4, &k); } printf("\nline says: command %x state %x errors %x %x\n", cmd, s, u, k); differ(); fflush(stdout);
}
/* gives the card back to the driver it had */
void host_close(void) { if (own >= 0) { close(own); own = -1; addr[0] = 0; return; } if (pretend || !addr[0]) return; if (bar && bar != MAP_FAILED) munmap(bar, bar_len); if (irq >= 0) close(irq); if (dev >= 0) close(dev); if (grp >= 0) close(grp); if (box >= 0) close(box); char p[160]; snprintf(p, sizeof p, "/sys/bus/pci/devices/%s/driver/unbind", addr); put(p, addr); snprintf(p, sizeof p, "/sys/bus/pci/devices/%s/driver_override", addr); put(p, "\n"); put("/sys/bus/pci/drivers_probe", addr); snprintf(p, sizeof p, "/sys/bus/pci/devices/%s/driver", addr); char n[64]; base(p, n, sizeof n); printf("card given back to: %s\n", n[0] ? n : "nobody (restart the computer)"); addr[0] = 0; }
void host_wait(u64 us) { if (pretend) pretend_air();
#ifdef TESTAP
    if (pretend) { void ap_storm(void); ap_time(); ap_storm(); }
#endif
     if (own >= 0) { struct pollfd p[2] = { { own, POLLIN, 0 }, { host_ear, POLLIN, 0 } }; if (poll(p, host_ear < 0 ? 1 : 2, (int)(min(us, pretend ? 2000ull : us) + 999) / 1000) > 0 && p[0].revents) { u32 n; if (ioctl(own, 0x5704, &n)) {} } return; } if (irq < 0) { usleep((useconds_t)min(us, 500ull)); return; } struct pollfd p = { irq, POLLIN, 0 }; if (poll(&p, 1, (int)(us + 999) / 1000) > 0) { u64 v; if (read(irq, &v, 8) < 0) {} } }
