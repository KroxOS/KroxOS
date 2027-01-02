/* The disc the system started from, and the pages of the system image that are in memory.
   What the system is made of is only read. Writing (disk_raw) exists for two things only, the virtual disk called KROXDISK, and on a stick
   the one file krox-data.img, which holds a file system of that name; store.c is the one that uses it, for the blocks that KroxOS itself set
   aside there. Where the pieces of that file lie is read once at the start; nothing else on a stick can be reached by writing.
   Three kinds are known: virtio (virtual machines), a CD drive on AHCI/SATA (real or virtual), and a USB stick (usb.c), where the image
   is a file on a FAT32 partition.
*/
#include "k.h"
enum { AHEAD = 16, SEC2K = 2048, NREQ = 8 };
extern void map_regs(u64, u64);
/* A request under way. The disc works on its own; its interrupt says when a request is done, and until then other threads run.
   Only where sleeping is impossible (a page missing in the middle of a system call) is the disc waited for on the spot. */
typedef struct { bool busy, raw; u8 op; int st; u32 lba, n; u64 sec; /* USB: in 512 bytes */ u64 no; u64 pg[AHEAD]; } Req;      /* op 0 read, 1 write, 4 make it last, 8 its name; raw: the asker takes the answer (st) himself */
static Req rq[NREQ]; static int nreq; static Wq dq;                  /* dq: threads that wait for a page or for a free request */
static void (*go)(int k); static int (*done)(int k);                 /* start; 0 under way, 1 read, -1 failed */
static const char *kind; u32 disk_pci; static int irq = -1;
static inline void rest(void) { __asm__ volatile("pause"); }

/* ---- virtio ---- */
typedef struct { u64 a; u32 len; u16 fl, next; } VDesc; typedef struct { u16 fl, idx, ring[]; } VAvail;
static struct Vb { u16 io, n; VDesc *d; VAvail *a; u8 *h; u16 last; bool keep; /* it can be told to make things last */ } vb;       /* h: for each request a head of 16 bytes and the answer */
static void vb_go(int k) {
    Req *q = &rq[k]; u8 *hd = vb.h + k * 32; struct { u32 type, prio; u64 sector; } *h = (void *)hd; h->type = q->op; h->prio = 0; h->sector = (u64)q->lba * 4; *(volatile u8 *)(hd + 16) = 0xff;
    u16 b = (u16)(k * (AHEAD + 2)); vb.d[b] = (VDesc){ V2P(hd), 16, 1, (u16)(b + 1) }; for (u32 i = 0; i < q->n; i++) vb.d[b + 1 + i] = (VDesc){ q->pg[i], q->op == 8 ? 20 : PG, q->op == 1 ? 1 : 3, (u16)(b + 2 + i) }; vb.d[b + 1 + q->n] = (VDesc){ V2P(hd + 16), 1, 2, 0 };
    vb.a->ring[vb.last % vb.n] = b; __asm__ volatile("" ::: "memory"); vb.last++; vb.a->idx = vb.last; __asm__ volatile("mfence"); outw(vb.io + 16, 0);
}
static int vb_done(int k) { u8 s = *(volatile u8 *)(vb.h + k * 32 + 16); __asm__ volatile("" ::: "memory"); return s == 0xff ? 0 : s ? -1 : 1; }
static bool vb_init(u32 bar) {
    if (!(bar & 1)) return false;
    u16 io = (u16)(bar & ~3u); memset(&vb, 0, sizeof vb); vb.io = io; outb(io + 18, 0); outb(io + 18, 1); outb(io + 18, 3); vb.keep = inl(io) & 1u << 9; outl(io + 4, vb.keep ? 1u << 9 : 0); outw(io + 14, 0); u16 n = (u16)inl(io + 12); if (n < AHEAD + 2 || n > 4096) return false;
    u64 sz = UP(16ul * n + 6 + 2ul * n, PG) + UP(6 + 8ul * n, PG) + PG, p = pcontig((u32)(sz / PG)); u8 *v = P2V(p); memset(v, 0, sz); nreq = MIN(NREQ, n / (AHEAD + 2));
    vb.n = n; vb.d = (VDesc *)v; vb.a = (VAvail *)(v + 16ul * n); vb.h = v + sz - PG; outl(io + 8, (u32)(p / PG)); outb(io + 18, 7); go = vb_go; done = vb_done; return true;
}

/* ---- CD drive on AHCI ---- */
static volatile u32 *hba, *hp; static u8 *hm;                          /* registers; memory for the port: commands 0, answers 1024, table 2048 */
static bool hwait(u32 reg, u32 bits, u32 val, u64 ms) { for (u64 e = now_ns() + ms * 1000000; (hp[reg / 4] & bits) != val; rest()) if (now_ns() > e) return false; return true; }
static bool hstart(void) {
    hp[6] &= ~1u; if (!hwait(0x18, 1u << 15, 0, 1000)) return false; hp[6] &= ~0x10u; if (!hwait(0x18, 1u << 14, 0, 1000)) return false;
    u64 p = V2P(hm); hp[0] = (u32)p; hp[1] = (u32)(p >> 32); hp[2] = (u32)p + 1024; hp[3] = (u32)(p >> 32); hp[5] = 0; hp[12] = ~0u; hp[4] = ~0u; hp[6] |= 0x10; if (!hwait(0x20, 0x88, 0, 5000)) return false;
    hp[6] |= 1; return true;
}
static void cd_go(int z) {
    (void)z; u32 lba = rq[0].lba, n = rq[0].n; u32 *c = (u32 *)hm; u8 *t = hm + 2048; memset(c, 0, 32); memset(t, 0, 0x80); u32 k = n * 2; c[0] = 5 | 1u << 5 | n << 16; u64 tp = V2P(t); c[2] = (u32)tp; c[3] = (u32)(tp >> 32);
    t[0] = 0x27; t[1] = 0x80; t[2] = 0xa0; t[3] = 1; u8 *a = t + 0x40; a[0] = 0xa8 /* READ(12) */; a[2] = (u8)(lba >> 24); a[3] = (u8)(lba >> 16); a[4] = (u8)(lba >> 8); a[5] = (u8)lba; a[8] = (u8)(k >> 8); a[9] = (u8)k;
    for (u32 i = 0; i < n; i++) { u32 *d = (u32 *)(t + 0x80 + i * 16); d[0] = (u32)rq[0].pg[i]; d[1] = (u32)(rq[0].pg[i] >> 32); d[2] = 0; d[3] = PG - 1; }
    __asm__ volatile("mfence"); hp[4] = ~0u; hp[5] = 0x4000003b; hp[14] = 1;            /* done, and every kind of failure, interrupt */
}
static int cd_done(int z) {
    (void)z; bool bad = hp[4] & 1u << 30; if (hp[14] & 1 && !bad) return 0;
    __asm__ volatile("" ::: "memory"); if (!bad && !(hp[8] & 1) && ((u32 *)hm)[1] == rq[0].n * PG) return 1;
    hstart(); return -1;
}

/* ---- USB stick ---- */
void usb_start(void); int usb_disk_next(int), usb_disk_done(void); void usb_disk_go(int op, u64 sec, const u64 *pg, u32 n);
static void us_send(Req *q) { usb_disk_go(q->op, q->sec ? q->sec : (u64)q->lba * 4, q->pg, q->n); } static void us_go(int k) { us_send(&rq[k]); }
/* A stick does one thing at a time. What store.c asks has a place of its own, so that who waits on the spot for a page never waits for a thread that cannot run. */
static Req own_q; static bool own_hw; static int own_bad; /* it is with the stick now */ static int us_done(int k) { (void)k; return usb_disk_done(); }
typedef struct { u32 pg, n; u64 sec; } Run; static Run *runs; static u32 nrun;        /* the pieces of the image file: pages pg.. lie from sector sec on */
static Run *druns; static u32 ndrun;      /* the same for krox-data.img; its pages are counted from part_lo on */
static Run *drun(u64 p) { u32 a = 0, b = ndrun; while (b - a > 1) { u32 m = (a + b) / 2; if (druns[m].pg <= p) a = m; else b = m; } return &druns[a]; }
static Run *run_of(u64 p) { u32 a = 0, b = nrun; while (b - a > 1) { u32 m = (a + b) / 2; if (runs[m].pg <= p) a = m; else b = m; } return &runs[a]; }

/* ---- where the image lies on the disc (ISO 9660, or a partition) ---- */
static u32 img_lba; static u8 page1[PG] __attribute__((aligned(4096)));
/* one page, waiting on the spot: only while the disc is looked for */
u64 part_lo, part_n; bool disk_ours;                                       /* the partition with the files, in pages; the disc is the virtual one of KroxOS */
static bool sec(u32 lba) { for (int t = 0; t < 5; t++) { rq[0] = (Req){ .lba = lba, .n = 1, .pg = { (u64)page1 - KBASE } }; go(0); int r; for (u64 e = now_ns() + 30 * SEC; !(r = done(0)); rest()) if (now_ns() > e) return false; if (r > 0) return true; } return false; }
static bool same_name(const u8 *a, u32 n, const char *b) { u32 i = 0; for (; i < n && a[i] != ';' && b[i]; i++) { u8 c = a[i]; if (c >= 'A' && c <= 'Z') c |= 32; if (c != (u8)b[i]) return false; } return !b[i] && (i == n || a[i] == ';'); }
static bool find(u32 *lba, u32 *len, const char *nm) {
    u32 at = *lba, end = at + (*len + SEC2K - 1) / SEC2K; if (end - at > 4096) return false;
    for (; at < end; at++) { if (!sec(at)) return false; for (u32 o = 0; o + 34 <= SEC2K && page1[o] >= 34 && o + page1[o] <= SEC2K; o += page1[o]) { u8 *r = page1 + o; if (33u + r[32] > r[0] || !same_name(r + 33, r[32], nm)) continue; if (r[25] & 0x80) return false; memcpy(lba, r + 2, 4); memcpy(len, r + 10, 4); return true; } }
    return false;
}
/* An installed KroxOS has the image in a partition of its own, as it is (GPT; only the first entries are looked at). */
static bool part(const u8 *head) {
    if (!sec(0) || memcmp(page1 + 512, "EFI PART", 8)) return false;
    u64 at[16], lo = 0, len = 0; u32 size, n = 0; memcpy(&size, page1 + 512 + 84, 4); if (size < 128 || size > 256) return false;
    for (u32 o = 1024; o + size <= PG && n < NEL(at); o += size) { u64 a; memcpy(&a, page1 + o + 32, 8); if (a && !(a & 3) && a >> 2 < 1ul << 31) at[n++] = a >> 2; u64 z; memcpy(&z, page1 + o + 40, 8); if (a && !(a & 7) && z > a && z - a > len) { lo = a; len = z - a + 1; } }
    for (u32 i = 0; i < n; i++) if (sec((u32)at[i]) && !memcmp(page1, head, 32)) { img_lba = (u32)at[i]; if (lo >> 2 != at[i]) { part_lo = lo / 8; part_n = len / 8; } return true; }
    return false;
}
static bool holds(const u8 *head) {
    if (part(head)) return true;
    if (!sec(16) || memcmp(page1, "\1CD001", 6)) return false;
    u32 l, n; memcpy(&l, page1 + 158, 4); memcpy(&n, page1 + 166, 4); if (!find(&l, &n, "krox") || !find(&l, &n, "system.img") || !sec(l)) return false;
    if (memcmp(page1, head, 32)) return false;
    img_lba = l; return true;
}
/* A file on FAT32, as people copy it onto a stick: krox/system.img. */
static bool rd(u64 sec) { for (int t = 0; t < 5; t++) { rq[0] = (Req){ .sec = sec, .n = 1, .pg = { (u64)page1 - KBASE } }; go(0); int r; for (u64 e = now_ns() + 10 * SEC; !(r = done(0)); rest()) if (now_ns() > e) return false; if (r > 0) return true; } return false; }
static struct { u64 fat, data; u32 spc, top; u64 have; } ft; static u32 fbuf[1024];
static u32 f_next(u32 c) { u64 s = ft.fat + DOWN(c / 128, 8); if (ft.have != s + 1) { if (!rd(s)) return 0; memcpy(fbuf, page1, PG); ft.have = s + 1; } u32 v = fbuf[c % 1024] & 0xfffffff; return v >= 2 && v < ft.top ? v : 0; }
static u32 f_find(u32 c, const char *nm, u32 *size) { for (int guard = 0; c && guard < 4096; guard++, c = f_next(c)) for (u32 s = 0; s < ft.spc; s += 8) { if (!rd(ft.data + (u64)(c - 2) * ft.spc + s)) return 0; for (u32 o = 0; o < MIN(ft.spc - s, 8u) * 512; o += 32) { u8 *r = page1 + o; if (!*r) return 0; if (*r != 0xe5 && (r[11] & 0xf) != 0xf && !(r[11] & 8) && !memcmp(r, nm, 11)) { *size = *(u32 *)(r + 28); return (u32)*(u16 *)(r + 20) << 16 | *(u16 *)(r + 26); } } } return 0; }
/* A file with a long name in folder c. */
static u32 f_long(u32 c, const char *nm, u32 *size) {
    u16 got[64]; u32 len = (u32)strlen(nm); bool ok = false; memset(got, 0, sizeof got);
    for (int guard = 0; c && guard < 4096; guard++, c = f_next(c)) for (u32 s = 0; s < ft.spc; s += 8) {
        if (!rd(ft.data + (u64)(c - 2) * ft.spc + s)) return 0;
        for (u32 o = 0; o < MIN(ft.spc - s, 8u) * 512; o += 32) {
            u8 *r = page1 + o; if (!*r) return 0; if (*r == 0xe5) { ok = false; continue; }
            if ((r[11] & 0x3f) == 0xf) { u32 k = (r[0] & 0x1fu); if (r[0] & 0x40) { memset(got, 0, sizeof got); ok = true; } if (!k || k > 4) { ok = false; continue; } u16 *g = got + (k - 1) * 13; memcpy(g, r + 1, 10); memcpy(g + 5, r + 14, 12); memcpy(g + 11, r + 28, 4); continue; }
            bool same = ok && !(r[11] & 0x18) && !got[len]; for (u32 i = 0; same && i < len; i++) { u16 v = got[i]; if (v >= 'A' && v <= 'Z') v |= 32; same = v == (u8)nm[i]; } ok = false;
            if (same) { *size = *(u32 *)(r + 28); return (u32)*(u16 *)(r + 20) << 16 | *(u16 *)(r + 26); }
        }
    }
    return 0;
}
/* The pieces of a file of z bytes that begins at c. */
static bool pieces(u32 c, u32 z, Run **to, u32 *n) {
    u32 cap = 0, per = ft.spc / 8, want = (u32)(UP((u64)z, PG) / PG), at = 0; Run *r = NULL; *n = 0;
    while (at < want) { if (!c) { kfree(r); *to = NULL; *n = 0; return false; } u64 s = ft.data + (u64)(c - 2) * ft.spc; if (*n && r[*n - 1].sec + (u64)r[*n - 1].n * 8 == s) r[*n - 1].n += per; else { if (*n == cap) r = krealloc(r, (cap = cap ? cap * 2 : 64) * sizeof *r); r[(*n)++] = (Run){ at, per, s }; } at += per; c = f_next(c); }
    *to = r; return true;
}
static bool fat_at(u64 lo, const u8 *head) {
    if (!rd(lo) || page1[510] != 0x55 || page1[511] != 0xaa || *(u16 *)(page1 + 11) != 512 || *(u16 *)(page1 + 22) || !page1[13]) return false; u32 fsz = *(u32 *)(page1 + 36), all = *(u32 *)(page1 + 32), root = *(u32 *)(page1 + 44); ft.spc = page1[13]; ft.fat = lo + *(u16 *)(page1 + 14); ft.data = ft.fat + (u64)page1[16] * fsz; ft.have = 0; if (!fsz || ft.spc < 8) return false; ft.top = (u32)((all - (ft.data - lo)) / ft.spc) + 2;
    u32 z, c = f_find(root, "KROX       ", &z); if (!c || !(c = f_find(c, "SYSTEM  IMG", &z)) || !rd(ft.data + (u64)(c - 2) * ft.spc) || memcmp(page1, head, 32)) return false;
    if (!pieces(c, z, &runs, &nrun)) return false;
    /* what people do on this stick */
    u32 dz, d = f_long(root, "krox-data.img", &dz); if (d && dz >= 64u << 20 && !(dz % PG) && pieces(d, dz, &druns, &ndrun) && rd(druns[0].sec) && *(u16 *)(page1 + 1024 + 56) == 0xef53 && !memcmp(page1 + 1024 + 120, "KROXDISK", 9)) { part_lo = 1; part_n = dz / PG; disk_ours = true; }
    return true;
}
static bool fat(const u8 *head) {
    if (!rd(0)) return false; u32 lo[4]; for (int i = 0; i < 4; i++) { u8 *e = page1 + 446 + i * 16; lo[i] = e[4] == 0x0b || e[4] == 0x0c || e[4] == 0xef ? *(u32 *)(e + 8) : 0; } bool gpt = page1[450] == 0xee; if (fat_at(0, head)) return true;
    for (int i = 0; i < 4; i++) if (lo[i] && fat_at(lo[i], head)) return true;
    if (gpt) { u64 g[8]; u32 n = 0; if (!rd(0) || memcmp(page1 + 512, "EFI PART", 8)) return false; for (u32 i = 0; i < 8; i++) { memcpy(&g[n], page1 + 1024 + i * 128 + 32, 8); if (g[n]) n++; } for (u32 i = 0; i < n; i++) if (fat_at(g[i], head)) return true; }
    return false;
}
bool usb_more(u32 ms), usb_next_controller(void); void usb_say(void);
static bool sticks_(const u8 *head) { for (int i = 0; (i = usb_disk_next(i));) { go = us_go; done = us_done; nreq = 1; kind = "USB stick"; part_n = 0; if (fat(head)) { irq = 99; /* usb.c tells us */ return true; } if (holds(head)) { irq = 99; part_n = 0; return true; } } return false; }
static bool sticks(const u8 *head) { usb_start(); do { if (sticks_(head)) return true; kprintf("USB: waiting for the stick\n"); while (usb_more(6000)) if (sticks_(head)) return true; usb_say(); } while (usb_next_controller()); return false; }
void disk_usb(void);
static u32 pr(u32 at, u32 o) { outl(0xcf8, at | o); return inl(0xcfc); }
static void pw(u32 at, u32 o, u32 v) { outl(0xcf8, at | o); outl(0xcfc, v); }
static bool ahci(u64 bar, const u8 *head) {
    map_regs(bar, 0x1100); if (!hm) hm = P2V(pallocz()); volatile u32 *h = hba = P2V(bar); h[1] |= 1u << 31; if (!(h[0] >> 31)) return false;
    for (u32 i = 0; i < 32; i++) {
        if (!(h[3] >> i & 1)) continue;
        hp = h + (0x100 + i * 0x80) / 4; if ((hp[10] & 15) != 3 || !hstart() || hp[9] != 0xeb140101) continue;         /* only drives for discs */
        go = cd_go; done = cd_done; nreq = 1; kind = "CD drive"; if (holds(head)) { h[1] |= 2; return true; }
    }
    return false;
}
static void mine(u32 at) { extern void pic_open(int); disk_pci = at; irq = (int)(pr(at, 0x3c) & 0xff); if (irq > 0 && irq < 16) pic_open(irq); else irq = -1; }
static bool scan(u32 bus, int depth, const u8 *head) {
    for (u32 d = 0; d < 32; d++) for (u32 fn = 0; fn < 8; fn++) {
        u32 at = 1u << 31 | bus << 16 | d << 11 | fn << 8, id = pr(at, 0); if (id == ~0u) { if (!fn) break; continue; }
        u32 cls = pr(at, 8) >> 16, hdr = pr(at, 12) >> 16 & 0xff;
        if (cls == 0x604 && depth < 8) { u32 sub = pr(at, 0x18) >> 8 & 0xff; if (sub > bus && scan(sub, depth + 1, head)) return true; }
        if (id == 0x10011af4) { pw(at, 4, ((pr(at, 4) & 0xffff) | 5) & ~(1u << 10)); if (vb_init(pr(at, 0x10))) { kind = "virtio disk"; if (holds(head)) { mine(at); if (part_n) { memset(page1, 0, 32); rq[0] = (Req){ .op = 8, .n = 1, .pg = { (u64)page1 - KBASE } }; go(0); int r; while (!(r = done(0))) rest(); disk_ours = r > 0 && !memcmp(page1, "KROXDISK", 9); } return true; } outb(vb.io + 18, 0); } pw(at, 4, (pr(at, 4) & 0xffff) | 1u << 10); }
        if (cls == 0x106) { pw(at, 4, ((pr(at, 4) & 0xffff) | 6) & ~(1u << 10)); if (ahci(pr(at, 0x24) & ~15ul, head)) { mine(at); return true; } pw(at, 4, (pr(at, 4) & 0xffff) | 1u << 10); }
        if (!fn && !(hdr & 0x80)) break;
    }
    return false;
}

/* ---- pages of the image in memory ----
   cache[i] is the frame that holds page i of the image; 0: not here; COMING: the disc is reading it. The cache owns one reference;
   a program that has the page mapped owns another. Pages never change, so one that nobody maps can be dropped at any time and
   read again. */
enum { COMING = ~0u };
static u32 *cache; static u64 npg, hand; static bool ram; u64 img_cached, img_reads;
/* In memory the image is one piece, or several that follow each other: where each begins and the first page after it. */
static struct { u64 at, end; } piece[64]; static u32 npiece;
void img_part(u64 at, u64 len) { if (npiece < NEL(piece)) { piece[npiece].at = at; piece[npiece].end = (npiece ? piece[npiece - 1].end : 0) + UP(len, PG) / PG; npiece++; } }
static u64 ram_page(u64 no) { u32 a = 0, b = npiece - 1; while (a < b) { u32 m = (a + b) / 2; if (no < piece[m].end) b = m; else a = m + 1; } return piece[a].at + (no - (a ? piece[a - 1].end : 0)) * PG; }
void img_init(const u8 *img, u64 len, u64 total) {
    wq_init(&dq); if (len >= total) { if (!npiece) img_part(V2P(img), len); ram = true; return; } if (npiece) panic("The system did not come into memory whole (%lu of %lu MB).", len >> 20, total >> 20);
    if (!scan(0, 0, img) && !sticks(img)) panic("The KroxOS disc was not found on this machine. Start again and choose the Krox entry that says \"from RAM\".");
    memset(rq, 0, sizeof rq); npg = total / PG; cache = kzalloc(npg * 4); kprintf("System disc: %s, read only%s%s\n", kind, nrun ? ", a file on FAT32" : "", ndrun && part_n ? "; what you do is kept" : "");
}
bool img_in_ram(void) { return ram; }
/* Files that lie elsewhere on the disc page by page get numbers behind those of the image (slots): where[] says which page of the
   disc each one is, 0 for a hole. All that follows treats them like the image. */
enum { CH = 4096 }; static u32 *xc[16384], *xw[16384]; static u64 nslot;
static inline u32 *at_(u64 no) { return no < npg ? &cache[no] : &xc[(no - npg) / CH][(no - npg) % CH]; }
static inline u32 where(u64 no) { return no < npg ? 1 : xw[(no - npg) / CH][(no - npg) % CH]; }
static inline bool next_to(u64 a, u64 b) { return (b < npg && (!nrun || run_of(a) == run_of(b))) || (a >= npg && where(a) && where(a) + 1 == where(b) && (!ndrun || drun(where(a) - part_lo) == drun(where(b) - part_lo))); }
u64 img_slots(u64 n) { if (ram || !n || nslot + n > NEL(xc) * CH) return 0; u64 a = nslot; nslot += n; for (u64 i = a / CH; i <= (nslot - 1) / CH; i++) if (!xc[i]) { xc[i] = kzalloc(CH * 4); xw[i] = kzalloc(CH * 4); } return npg + a; }
void img_place(u64 no, u32 page) { xw[(no - npg) / CH][(no - npg) % CH] = page; }
bool img_sys(u64 no) { return no && no < npg; }
u32 img_where(u64 no) { return no < npg ? 0 : where(no); }
bool img_has(u64 no) { return ram || (*at_(no) && *at_(no) != COMING); }
/* Takes in what the disc has finished. */
static void reap(void) {
    bool any = false;
    if (own_hw) { int r = done(0); if (!r) return; if (r < 0 && own_q.op != 4 && ++own_bad < 6) { us_send(&own_q); return; } own_hw = false; own_q.st = r; wq_wake(&dq); return; }
    for (int k = 0; k < nreq; k++) {
        Req *q = &rq[k]; if (!q->busy || q->st) continue;
        int r = done(k); if (!r) continue;
        if (q->raw) { q->st = r; any = true; continue; }
        static int bad; if (r < 0) { if (++bad > 20) panic("The KroxOS disc cannot be read (page %lu). Is it still there?", q->no); go(k); continue; }
        bad = 0; for (u32 i = 0; i < q->n; i++) *at_(q->no + i) = (u32)(q->pg[i] / PG);
        img_cached += q->n; img_reads += q->n; q->busy = false; any = true;
    }
    if (any) wq_wake(&dq);
}
void disk_usb(void) { if (go == us_go) reap(); }
void disk_irq(int n) { if (n != irq) return; if (vb.io && go == vb_go) (void)inb(vb.io + 19); else if (hba) { u32 s = hp[4]; if (!(s & 1u << 30)) hp[4] = s; } reap(); if (hba) hba[2] = ~0u; }
/* Asks for page no, with its neighbours in [lo, hi). false: all requests are taken. */
static bool ask(u64 no, u64 lo, u64 hi) {
    if (no >= npg && !where(no)) { *at_(no) = (u32)(pallocz() / PG); img_cached++; return true; }
    if (own_hw) return false; int k = 0; while (k < nreq && rq[k].busy) k++; if (k == nreq) return false;
    u64 a = MAX(lo, DOWN(no, AHEAD)), e = MIN(hi, DOWN(no, AHEAD) + AHEAD), s = no, t = no + 1; while (s > a && !*at_(s - 1) && next_to(s - 1, s)) s--; while (t < e && !*at_(t) && next_to(t - 1, t)) t++;
    u64 at = 0; if (nrun && no < npg) { Run *r = run_of(s); at = r->sec + (s - r->pg) * 8; } else if (ndrun && no >= npg) { Run *r = drun(where(s) - part_lo); at = r->sec + (where(s) - part_lo - r->pg) * 8; }
    Req *q = &rq[k]; *q = (Req){ .busy = true, .sec = at, .no = s, .n = (u32)(t - s), .lba = no < npg ? img_lba + (u32)(s * 2) : where(s) * 2 }; if (cur && cur->p) cur->p->dbytes += q->n * PG; for (u32 i = 0; i < q->n; i++) { q->pg[i] = palloc(); *at_(s + i) = COMING; } go(k); return true;
}
/* Brings a page in and lets others run meanwhile. The caller holds what it goes on with. */
void img_fetch(u64 no, u64 lo, u64 hi) {
    while (!img_has(no)) { if (!*at_(no)) ask(no, lo, hi); if (img_has(no)) return; wq_sleep(&dq, now_ns() + (irq < 0 ? 1000000 : 50000000), false); if (irq < 0 || !img_has(no)) reap(); }
}
/* The frame of a page. When it is not here, the disc is waited for on the spot. */
u64 img_page(u64 no, u64 lo, u64 hi) {
    if (ram) return ram_page(no);
    for (u64 e = now_ns() + 30 * SEC; !img_has(no); rest()) { if (!*at_(no)) ask(no, lo, hi); reap(); if (own_hw) e = now_ns() + 30 * SEC; /* something is being written first */ if (now_ns() > e) { extern void usb_stuck(void); usb_stuck(); panic("The KroxOS disc stopped answering (page %lu). Is it still there?", no); } }
    return (u64)*at_(no) * PG;
}
/* Drops up to n pages that no program has mapped. */
void img_drop(u64 n) { for (u64 i = 0, all = npg + nslot; i < all && n; i++) { hand = hand + 1 < all ? hand + 1 : 0; u32 *c = at_(hand), f = *c; if (f && f != COMING && pcount((u64)f * PG) == 1) { *c = 0; img_cached--; pput((u64)f * PG); n--; } } }
/* Straight to the disc, for store.c: op 0 read, 1 write, 4 what was written before lasts from now on. The caller sleeps until it is
   done. Half of the requests always stay free for reading, which may have to wait on the spot. */
static int stick_raw(int op, u64 page, const u64 *pg, u32 n) {
    static bool taken, nolast; if (!part_n || n > AHEAD || (op != 4 && (page < part_lo || page + n > part_lo + part_n)) || (op && !disk_ours)) return -EIO; if (op == 4 && nolast) return 0; int e = 0;
    while (taken) wq_sleep(&dq, now_ns() + 20000000, false);
    taken = true; for (u32 i = 0; (i < n || op == 4) && !e;) {
        u64 sec = 0; u32 k = n - i; if (op != 4) { u64 p = page - part_lo + i; Run *r = drun(p); u64 in = p - r->pg; if (in >= r->n) { e = -EIO; break; } k = (u32)MIN((u64)k, r->n - in); sec = r->sec + in * 8; }
        while (own_hw || rq[0].busy) { wq_sleep(&dq, now_ns() + 20000000, false); reap(); }
        own_q = (Req){ .busy = true, .op = (u8)op, .sec = sec, .n = k }; for (u32 j = 0; j < k && op != 4; j++) own_q.pg[j] = pg[i + j]; own_bad = 0; own_hw = true; us_send(&own_q);
        while (!own_q.st) { wq_sleep(&dq, now_ns() + 50000000, false); if (!own_q.st) reap(); }
        int r = own_q.st; own_q.busy = false; own_q.st = 0; if (op == 4) { if (r < 0) nolast = true; /* it does not know this order: it writes at once */ break; } if (r < 0) e = -EIO; i += k;
    }
    taken = false; wq_wake(&dq); return e;
}
int disk_raw(int op, u64 page, const u64 *pg, u32 n) {
    if (go == us_go) return stick_raw(op, page, pg, n);
    static int out; if (!part_n || go != vb_go || n > AHEAD || (op != 4 && (page < part_lo || page + n > part_lo + part_n)) || (op && !disk_ours)) return -EIO; if (op == 4 && !vb.keep) return 0;
    int k; for (;;) { for (k = 0; k < nreq && rq[k].busy; k++) {} if (k < nreq && out < nreq / 2) break; wq_sleep(&dq, now_ns() + 20000000, false); reap(); }
    Req *q = &rq[k]; *q = (Req){ .busy = true, .raw = true, .op = (u8)op, .lba = op == 4 ? 0 : (u32)(page * 2), .n = n }; for (u32 i = 0; i < n; i++) q->pg[i] = pg[i]; out++; go(k);
    while (!q->st) { wq_sleep(&dq, now_ns() + (irq < 0 ? 200000 : 50000000), false); if (!q->st) reap(); }
    int r = q->st; q->busy = false; q->st = 0; out--; wq_wake(&dq); return r > 0 ? 0 : -EIO;
}
