/* The disc the system started from, and the pages of the system image that are in memory.
   Read only: this file holds no command that writes to a disc, for any kind of disc.
   Two kinds are known: virtio (virtual machines) and a CD drive on AHCI/SATA (real or virtual).
   Reading waits for the disc on the spot; the kernel is not interrupted while it works (see k.h). */
#include "k.h"
enum { AHEAD = 16, SEC2K = 2048 };
extern void map_regs(u64, u64);
static bool (*rd)(u32 lba, const u64 *pages, u32 n);          /* n whole pages from 2048-byte sector lba on */
static const char *kind;
static inline void rest(void) { __asm__ volatile("pause"); }

/* ---- virtio ---- */
typedef struct { u64 a; u32 len; u16 fl, next; } VDesc; typedef struct { u16 fl, idx, ring[]; } VAvail; typedef struct { u16 fl, idx; struct { u32 id, len; } ring[]; } VUsed;
static struct Vb { u16 io, n; VDesc *d; VAvail *a; volatile VUsed *u; u8 *h; u16 last; } vb;
static bool vb_read(u32 lba, const u64 *pg, u32 n) {
    struct { u32 type, prio; u64 sector; } *h = (void *)vb.h; h->type = 0 /* read */; h->prio = 0; h->sector = (u64)lba * 4; volatile u8 *st = vb.h + 16; *st = 0xff;
    vb.d[0] = (VDesc){ V2P(vb.h), 16, 1, 1 }; for (u32 i = 0; i < n; i++) vb.d[i + 1] = (VDesc){ pg[i], PG, 3, (u16)(i + 2) }; vb.d[n + 1] = (VDesc){ V2P(vb.h + 16), 1, 2, 0 };
    vb.a->ring[vb.last % vb.n] = 0; __asm__ volatile("" ::: "memory"); vb.last++; vb.a->idx = vb.last; __asm__ volatile("mfence"); outw(vb.io + 16, 0);
    for (u64 e = now_ns() + 30 * SEC; vb.u->idx != vb.last; rest()) if (now_ns() > e) return false;
    __asm__ volatile("" ::: "memory"); return *st == 0;
}
static bool vb_init(u32 bar) {
    if (!(bar & 1)) return false;
    u16 io = (u16)(bar & ~3u); memset(&vb, 0, sizeof vb); vb.io = io; outb(io + 18, 0); outb(io + 18, 1); outb(io + 18, 3); outl(io + 4, 0); outw(io + 14, 0); u16 n = (u16)inl(io + 12); if (n < AHEAD + 2 || n > 4096) return false;
    u64 sz = UP(16ul * n + 6 + 2ul * n, PG) + UP(6 + 8ul * n, PG) + PG, p = pcontig((u32)(sz / PG)); u8 *v = P2V(p); memset(v, 0, sz);
    vb.n = n; vb.d = (VDesc *)v; vb.a = (VAvail *)(v + 16ul * n); vb.u = (VUsed *)(v + UP(16ul * n + 6 + 2ul * n, PG)); vb.h = v + sz - PG; vb.a->fl = 1; outl(io + 8, (u32)(p / PG)); outb(io + 18, 7); return true;
}

/* ---- CD drive on AHCI ---- */
static volatile u32 *hp; static u8 *hm;                                /* registers of the port; its lists: commands 0, answers 1024, table 2048 */
static bool hwait(u32 reg, u32 bits, u32 val, u64 ms) { for (u64 e = now_ns() + ms * 1000000; (hp[reg / 4] & bits) != val; rest()) if (now_ns() > e) return false; return true; }
static bool hstart(void) {
    hp[6] &= ~1u; if (!hwait(0x18, 1u << 15, 0, 1000)) return false; hp[6] &= ~0x10u; if (!hwait(0x18, 1u << 14, 0, 1000)) return false;
    u64 p = V2P(hm); hp[0] = (u32)p; hp[1] = (u32)(p >> 32); hp[2] = (u32)p + 1024; hp[3] = (u32)(p >> 32); hp[5] = 0; hp[12] = ~0u; hp[4] = ~0u; hp[6] |= 0x10; if (!hwait(0x20, 0x88, 0, 5000)) return false;
    hp[6] |= 1; return true;
}
static bool cd_once(u32 lba, const u64 *pg, u32 n) {
    u32 *c = (u32 *)hm; u8 *t = hm + 2048; memset(c, 0, 32); memset(t, 0, 0x80); u32 k = n * 2; c[0] = 5 | 1u << 5 | n << 16; u64 tp = V2P(t); c[2] = (u32)tp; c[3] = (u32)(tp >> 32);
    t[0] = 0x27; t[1] = 0x80; t[2] = 0xa0; t[3] = 1; u8 *a = t + 0x40; a[0] = 0xa8 /* READ(12) */; a[2] = (u8)(lba >> 24); a[3] = (u8)(lba >> 16); a[4] = (u8)(lba >> 8); a[5] = (u8)lba; a[8] = (u8)(k >> 8); a[9] = (u8)k;
    for (u32 i = 0; i < n; i++) { u32 *d = (u32 *)(t + 0x80 + i * 16); d[0] = (u32)pg[i]; d[1] = (u32)(pg[i] >> 32); d[2] = 0; d[3] = PG - 1; }
    __asm__ volatile("mfence"); hp[4] = ~0u; hp[14] = 1;
    for (u64 e = now_ns() + 30 * SEC; hp[14] & 1; rest()) if (hp[4] & 1u << 30 || now_ns() > e) return false;
    __asm__ volatile("" ::: "memory"); return !(hp[4] & 1u << 30) && !(hp[8] & 1) && c[1] == n * PG;
}
static bool cd_read(u32 lba, const u64 *pg, u32 n) { for (int i = 0; i < 5; i++) { if (cd_once(lba, pg, n)) return true; if (!hstart()) return false; } return false; }

/* ---- where the image lies on the disc (ISO 9660, or a partition) ---- */
static u32 img_lba; static u8 page1[PG] __attribute__((aligned(4096)));
static bool sec(u32 lba) { u64 p = (u64)page1 - KBASE; return rd(lba, &p, 1); }
static bool same_name(const u8 *a, u32 n, const char *b) { u32 i = 0; for (; i < n && a[i] != ';' && b[i]; i++) { u8 c = a[i]; if (c >= 'A' && c <= 'Z') c |= 32; if (c != (u8)b[i]) return false; } return !b[i] && (i == n || a[i] == ';'); }
static bool find(u32 *lba, u32 *len, const char *nm) {
    u32 at = *lba, end = at + (*len + SEC2K - 1) / SEC2K; if (end - at > 4096) return false;
    for (; at < end; at++) { if (!sec(at)) return false; for (u32 o = 0; o + 34 <= SEC2K && page1[o] >= 34 && o + page1[o] <= SEC2K; o += page1[o]) { u8 *r = page1 + o; if (33u + r[32] > r[0] || !same_name(r + 33, r[32], nm)) continue; if (r[25] & 0x80) return false; memcpy(lba, r + 2, 4); memcpy(len, r + 10, 4); return true; } }
    return false;
}
/* An installed KroxOS has the image in a partition of its own, as it is (GPT; only the first entries are looked at). */
static bool part(const u8 *head) {
    if (!sec(0) || memcmp(page1 + 512, "EFI PART", 8)) return false;
    u64 at[16]; u32 size, n = 0; memcpy(&size, page1 + 512 + 84, 4); if (size < 128 || size > 256) return false;
    for (u32 o = 1024; o + size <= PG && n < NEL(at); o += size) { u64 a; memcpy(&a, page1 + o + 32, 8); if (a && !(a & 3) && a >> 2 < 1ul << 31) at[n++] = a >> 2; }
    for (u32 i = 0; i < n; i++) if (sec((u32)at[i]) && !memcmp(page1, head, 32)) { img_lba = (u32)at[i]; return true; }
    return false;
}
static bool holds(const u8 *head) {
    if (part(head)) return true;
    if (!sec(16) || memcmp(page1, "\1CD001", 6)) return false;
    u32 l, n; memcpy(&l, page1 + 158, 4); memcpy(&n, page1 + 166, 4); if (!find(&l, &n, "krox") || !find(&l, &n, "system.img") || !sec(l)) return false;
    if (memcmp(page1, head, 32)) return false;
    img_lba = l; return true;
}
static u32 pr(u32 at, u32 o) { outl(0xcf8, at | o); return inl(0xcfc); }
static void pw(u32 at, u32 o, u32 v) { outl(0xcf8, at | o); outl(0xcfc, v); }
static bool ahci(u64 bar, const u8 *head) {
    map_regs(bar, 0x1100); if (!hm) hm = P2V(pallocz()); volatile u32 *h = P2V(bar); h[1] |= 1u << 31; if (!(h[0] >> 31)) return false;
    for (u32 i = 0; i < 32; i++) {
        if (!(h[3] >> i & 1)) continue;
        hp = h + (0x100 + i * 0x80) / 4; if ((hp[10] & 15) != 3 || !hstart() || hp[9] != 0xeb140101) continue;         /* only drives for discs */
        rd = cd_read; kind = "CD drive"; if (holds(head)) return true;
    }
    return false;
}
static bool scan(u32 bus, int depth, const u8 *head) {
    for (u32 d = 0; d < 32; d++) for (u32 fn = 0; fn < 8; fn++) {
        u32 at = 1u << 31 | bus << 16 | d << 11 | fn << 8, id = pr(at, 0); if (id == ~0u) { if (!fn) break; continue; }
        u32 cls = pr(at, 8) >> 16, hdr = pr(at, 12) >> 16 & 0xff;
        if (cls == 0x604 && depth < 8) { u32 sub = pr(at, 0x18) >> 8 & 0xff; if (sub > bus && scan(sub, depth + 1, head)) return true; }
        if (id == 0x10011af4) { pw(at, 4, (pr(at, 4) & 0xffff) | 5 | 1u << 10); if (vb_init(pr(at, 0x10))) { rd = vb_read; kind = "virtio disk"; if (holds(head)) return true; } }
        if (cls == 0x106) { pw(at, 4, (pr(at, 4) & 0xffff) | 6 | 1u << 10); if (ahci(pr(at, 0x24) & ~15ul, head)) return true; }
        if (!fn && !(hdr & 0x80)) break;
    }
    return false;
}

/* ---- pages of the image in memory ----
   cache[i] is the frame that holds page i of the image, or 0. The cache owns one reference; a program that has the page
   mapped owns another. Pages never change, so one that nobody maps can be dropped at any time and read again. */
static u32 *cache; static u64 npg, hand, ram; u64 img_cached, img_reads;
void img_init(const u8 *img, u64 len, u64 total) {
    if (len >= total) { ram = V2P(img); return; }
    if (!scan(0, 0, img)) panic("The KroxOS disc was not found on this machine. Start again and choose the Krox entry that says \"from RAM\".");
    npg = total / PG; cache = kzalloc(npg * 4); kprintf("System disc: %s, read only\n", kind);
}
bool img_in_ram(void) { return ram; }
bool img_has(u64 no) { return ram || cache[no]; }
u64 img_page(u64 no, u64 lo, u64 hi) {
    if (ram) return ram + no * PG;
    if (cache[no]) return (u64)cache[no] * PG;
    u64 a = MAX(lo, DOWN(no, AHEAD)), e = MIN(hi, DOWN(no, AHEAD) + AHEAD), s = no, t = no + 1; while (s > a && !cache[s - 1]) s--; while (t < e && !cache[t]) t++;
    u64 p[AHEAD] = { 0 }; u32 n = (u32)(t - s); for (u32 i = 0; i < n; i++) p[i] = palloc();
    if (!rd(img_lba + (u32)(s * 2), p, n)) panic("The KroxOS disc stopped answering (page %lu). Is it still there?", s);
    for (u32 i = 0; i < n; i++) cache[s + i] = (u32)(p[i] / PG);
    img_cached += n; img_reads += n; return p[no - s];
}
/* Drops up to n pages that no program has mapped. */
void img_drop(u64 n) { for (u64 i = 0; i < npg && n; i++) { hand = hand + 1 < npg ? hand + 1 : 0; u32 f = cache[hand]; if (f && pcount((u64)f * PG) == 1) { cache[hand] = 0; img_cached--; pput((u64)f * PG); n--; } } }
