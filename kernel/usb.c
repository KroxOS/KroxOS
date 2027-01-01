/* USB: one kind of controller, xHCI (every computer since about 2012), with keyboards, mice, tablets and hubs behind it.
   The controller works through rings of 16-byte records: we write orders, it writes events. Its interrupt (MSI) says that there are events.
   Finding out what was plugged in is done on the spot with short waits; the kernel is not interrupted meanwhile (k.h), so there is one path only. */
#include "k.h"
extern void map_regs(u64, u64); extern void pic_open(int); bool msi_to(u32 *dest);
typedef struct { u64 p; u32 s, c; } Trb; typedef struct { Trb *t; u32 i, cy; } Ring; enum { RN = 256, NDEV = 32, NEPS = 4, NFLD = 48, RBUF = 1024 };
typedef struct { u16 off; u8 size, rid, kind; u16 n, use; bool sgn; i32 lo, hi; } Fld; enum { F_KEYS, F_KEYLIST, F_BTN, F_X, F_Y, F_WHEEL, F_AX, F_AY, F_MEDIA };
typedef struct { u8 id; bool on, hub, ids; Ring r; u8 *buf; u32 mps; Fld f[NFLD]; int nf; u8 down[32]; u16 media; } Ep;
typedef struct Dev { bool used, gone; u8 slot, speed, rootport, depth, port, hubports; u32 route; struct Dev *up; u8 ttslot, ttport; Ring e0; u64 ctx, in; Ep ep[NEPS]; int nep; u16 vid, pid; u8 cls; u32 kids; } Dev;
u32 usb_pci; static Dev dev[NDEV + 1]; static u8 *cap; static volatile u32 *op, *db; static volatile u32 *ir; static u64 *dcbaa; static Ring cr; static Trb *er; static u32 ei, ecy = 1, csz, nports; static int irq = -1; static bool live, busy;
static volatile u32 cmd_code, cmd_slot, ctl_code, ctl_left; static u8 ctl_slot; static u64 portmask[4]; static u8 *cb; static u32 hubwork;
static void pr_w(u32 at, u32 o, u32 v) { outl(0xcf8, at | o); outl(0xcfc, v); } static u32 pr(u32 at, u32 o) { outl(0xcf8, at | o); return inl(0xcfc); }
static void nap(u32 ms) { u64 e = rdtsc() + tsc_khz * ms; while (rdtsc() < e) __asm__ volatile("pause"); }
static void ring_new(Ring *r) { if (!r->t) r->t = P2V(pallocz()); else memset(r->t, 0, PG); r->i = 0; r->cy = 1; }
static void ring_free(Ring *r) { if (r->t) pput(V2P(r->t)); r->t = NULL; }
static void push(Ring *r, u64 p, u32 s, u32 c) {
    Trb *t = &r->t[r->i]; t->p = p; t->s = s; __asm__ volatile("" ::: "memory"); *(volatile u32 *)&t->c = c | r->cy;
    if (++r->i == RN - 1) { t = &r->t[r->i]; t->p = V2P(r->t); t->s = 0; __asm__ volatile("" ::: "memory"); *(volatile u32 *)&t->c = 6u << 10 | 2 | (c & 16) /* in the middle of an order the chain goes on */ | r->cy; r->i = 0; r->cy ^= 1; }
}
static void ding(u32 slot, u32 ep) { __asm__ volatile("mfence"); db[slot] = ep; (void)db[slot]; }

/* ---- what a device says about its reports ---- */
static i32 sext(u32 v, u32 n) { return n < 32 ? (i32)(v << (32 - n)) >> (32 - n) : (i32)v; }
static u32 bits(const u8 *b, u32 len, u32 at, u32 n) { u32 v = 0; for (u32 i = 0; i < n; i++) if ((at + i) / 8 < len && b[(at + i) / 8] >> (at + i) % 8 & 1) v |= 1u << i; return v; }
static void fld(Ep *e, u32 off, u32 size, u32 n, u32 rid, int kind, u32 use, i32 lo, i32 hi) { if (e->nf < NFLD && size <= 32) e->f[e->nf++] = (Fld){ (u16)off, (u8)size, (u8)rid, (u8)kind, (u16)n, (u16)use, lo < 0, lo, hi }; }
static void hid_read(Ep *e, const u8 *d, u32 len) {
    struct { u32 page, size, n, rid; i32 lo, hi; } g = { 0 }, st[4]; int sp = 0; u32 us[32], nu = 0, umin = 0, umax = 0; bool range = false; u32 off[256]; memset(off, 0, sizeof off);
    for (u32 i = 0; i < len;) {
        u8 h = d[i++]; if (h == 0xfe) { if (i >= len) break; i += 2u + d[i]; continue; } u32 n = (u32[]){ 0, 1, 2, 4 }[h & 3], v = 0; if (i + n > len) break; for (u32 k = 0; k < n; k++) v |= (u32)d[i + k] << 8 * k; i += n;
        u32 pg = n == 4 ? 0 : g.page << 16; switch (h & 0xfc) {
        case 0x04: g.page = v; break; case 0x14: g.lo = n ? sext(v, n * 8) : 0; break; case 0x24: g.hi = g.lo < 0 && n ? sext(v, n * 8) : (i32)v; break; case 0x74: g.size = v; break; case 0x94: g.n = v; break; case 0x84: g.rid = v & 255; e->ids = true; break;
        case 0xa4: if (sp < 4) st[sp++] = g; break; case 0xb4: if (sp) g = st[--sp]; break;
        case 0x08: if (nu < 32) us[nu++] = pg | v; break; case 0x18: umin = pg | v; range = true; break; case 0x28: umax = pg | v; range = true; break;
        case 0x80: { u32 at = off[g.rid]; if (!g.size || g.size > 4096 || g.n > 4096) break; off[g.rid] += g.size * g.n; if (v & 1) goto local; bool var = v & 2, rel = v & 4; u32 f0 = range ? umin : nu ? us[0] : 0;
            if (f0 >> 16 == 7) fld(e, at, g.size, g.n, g.rid, var ? F_KEYS : F_KEYLIST, f0 & 0xffff, var ? 0 : g.lo, g.hi);
            else if (f0 >> 16 == 9 && var) fld(e, at, g.size, MIN(g.n, 8u), g.rid, F_BTN, f0 & 0xffff, 0, 1);
            else if (f0 >> 16 == 12 && !var && g.size <= 16) fld(e, at, g.size, g.n, g.rid, F_MEDIA, 0, 0, 0);
            else if (var) for (u32 k = 0; k < g.n; k++) { u32 u = range ? MIN(umin + k, umax) : nu ? us[MIN(k, nu - 1)] : 0; int q = u == 0x10030 ? rel ? F_X : F_AX : u == 0x10031 ? rel ? F_Y : F_AY : u == 0x10038 ? F_WHEEL : -1; if (q >= 0) fld(e, at + k * g.size, g.size, 1, g.rid, q, u & 0xffff, g.lo, g.hi); }
        } /* fall through */
        case 0xa0: case 0xc0: case 0x90: case 0xb0: local: nu = 0; range = false; umin = umax = 0; break;
        default: break; }
    }
}
/* USB's numbers for keys -> ours */
static const u8 kc[256] = { [4] = 30, 48, 46, 32, 18, 33, 34, 35, 23, 36, 37, 38, 50, 49, 24, 25, 16, 19, 31, 20, 22, 47, 17, 45, 21, 44, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 28, 1, 14, 15, 57, 12, 13, 26, 27, 43, 43, 39, 40, 41, 51, 52, 53, 58,
    59, 60, 61, 62, 63, 64, 65, 66, 67, 68, 87, 88, 99, 70, 119, 110, 102, 104, 111, 107, 109, 106, 105, 108, 103, 69, 98, 55, 74, 78, 96, 79, 80, 81, 75, 76, 77, 71, 72, 73, 82, 83, 86, 127, 116, 117, [0x7f] = 113, [0x80] = 115, [0x81] = 114, [0xe0] = 29, 42, 56, 125, 97, 54, 100, 126 };
void key(u16 code, bool down); void pointer_say(bool abs, i32 x, i32 y, i32 wheel, u32 buttons);
static u16 media(u32 u) { return u == 0xe9 ? 115 : u == 0xea ? 114 : u == 0xe2 ? 113 : 0; }
static void hid_report(Ep *e, const u8 *b, u32 len) {
    u32 rid = 0; if (e->ids) { if (!len) return; rid = b[0]; b++; len--; } u8 now[32]; memset(now, 0, 32); bool keys = false, ptr = false, abs = false, med = false; i32 x = 0, y = 0, w = 0; u32 btn = 0; u16 m = 0;
    for (int i = 0; i < e->nf; i++) { Fld *f = &e->f[i]; if (f->rid != rid || (u32)(f->off + f->size) > len * 8) continue; u32 v = bits(b, len, f->off, f->size); i32 s = f->sgn ? sext(v, f->size) : (i32)v; i64 span = (i64)f->hi - f->lo; switch (f->kind) {
        case F_KEYS: keys = true; for (u32 k = 0; k < f->n && f->use + k < 256; k++) if (bits(b, len, f->off + k * f->size, f->size)) now[(f->use + k) / 8] |= (u8)(1 << (f->use + k) % 8); break;
        case F_KEYLIST: keys = true; for (u32 k = 0; k < f->n; k++) { i32 r = (i32)bits(b, len, f->off + k * f->size, f->size); if (r < f->lo) continue; u32 u = (u32)(r - f->lo) + f->use; if (u == 1) return; /* too many at once: it does not know */ if (u > 3 && u < 256) now[u / 8] |= (u8)(1 << u % 8); } break;
        case F_BTN: ptr = true; for (u32 k = 0; k < f->n; k++) if (bits(b, len, f->off + k * f->size, f->size)) btn |= 1u << (f->use - 1 + k); break;
        case F_X: ptr = true; x += s; break; case F_Y: ptr = true; y += s; break; case F_WHEEL: ptr = true; w += s; break;
        case F_AX: if (span > 0) { ptr = abs = true; x = (i32)(((i64)s - f->lo) * 65535 / span); } break; case F_AY: if (span > 0) { ptr = abs = true; y = (i32)(((i64)s - f->lo) * 65535 / span); } break;
        case F_MEDIA: med = true; if (!m) m = media(v); break; } }
    if (keys) for (u32 u = 4; u < 256; u++) { bool a = now[u / 8] >> u % 8 & 1, o = e->down[u / 8] >> u % 8 & 1; if (a != o && kc[u]) { e->down[u / 8] ^= (u8)(1 << u % 8); key(kc[u], a); } }
    if (med && m != e->media) { if (e->media) key(e->media, false); if (m) key(m, true); e->media = m; }
    if (ptr) pointer_say(abs, x, y, w, btn);
}
static void let_go(Ep *e) { for (u32 u = 4; u < 256; u++) if (e->down[u / 8] >> u % 8 & 1 && kc[u]) key(kc[u], false); memset(e->down, 0, 32); if (e->media) key(e->media, false); e->media = 0; if (e->nf) pointer_say(false, 0, 0, 0, 0); }

/* ---- events ---- */
static void ask(Dev *d, Ep *e) { push(&e->r, V2P(e->buf), MIN(e->mps, (u32)RBUF), 1u << 10 | 1 << 5 | 1 << 2); ding(d->slot, e->id); }
static void events(void) {
    bool any = false; while ((*(volatile u32 *)&er[ei].c & 1) == ecy) {
        __asm__ volatile("" ::: "memory"); Trb t = er[ei]; if (++ei == RN) { ei = 0; ecy ^= 1; } any = true; u32 ty = t.c >> 10 & 63, slot = t.c >> 24, code = t.s >> 24;
        if (ty == 33) { cmd_slot = slot; cmd_code = code; }
        else if (ty == 34) { u32 p = (u32)t.p >> 24; portmask[p / 64] |= 1ul << p % 64; }
        else if (ty == 32 && slot && slot <= NDEV) { u32 id = t.c >> 16 & 31; if (id == 1) { if (slot == ctl_slot) { ctl_left = t.s & 0xffffff; ctl_code = code; } continue; }
            Dev *d = &dev[slot]; for (int i = 0; i < d->nep; i++) { Ep *e = &d->ep[i]; if (e->id != id || !e->on) continue; u32 max = MIN(e->mps, (u32)RBUF), left = t.s & 0xffffff;
                if (code == 1 || code == 13) { if (e->hub) hubwork |= 1u << slot % 32; else hid_report(e, e->buf, max - MIN(left, max)); ask(d, e); } else e->on = false; } }      /* unplugged, or broken: the port says the rest */
    }
    if (any) { *(volatile u64 *)(ir + 6) = V2P(&er[ei]) | 8; }
}
static u32 cmd(u64 p, u32 s, u32 c) { cmd_code = 0; push(&cr, p, s, c); ding(0, 0); u64 e = rdtsc() + tsc_khz * 1000; while (!cmd_code && rdtsc() < e) { events(); __asm__ volatile("pause"); } return cmd_code; }
static int ctl(Dev *d, u32 type, u32 req, u32 val, u32 idx, u32 len) {          /* the answer, or what is sent, is in cb; -1, or how much came */
    ctl_slot = d->slot; ctl_code = 0; push(&d->e0, type | req << 8 | val << 16 | (u64)(idx | len << 16) << 32, 8, 2u << 10 | 1 << 6 | (len ? type & 0x80 ? 3u : 2u : 0u) << 16);
    if (len) push(&d->e0, V2P(cb), len, 3u << 10 | 1 << 2 | (type & 0x80 ? 1u : 0u) << 16 | (type & 0x80 ? 1 << 5 : 0)); push(&d->e0, 0, 0, 4u << 10 | 1 << 5 | (len && type & 0x80 ? 0u : 1u) << 16); ding(d->slot, 1);
    u32 got = len; u64 e = rdtsc() + tsc_khz * 500; for (;;) { events(); if (ctl_code == 13 && len) { got = len - MIN(ctl_left, len); len = 0; ctl_code = 0; } else if (ctl_code) break; if (rdtsc() > e) return -1; __asm__ volatile("pause"); }
    if (ctl_code == 1) return (int)got;
    if (ctl_code == 6) { cmd(0, 0, 14u << 10 | 1 << 16 | (u32)d->slot << 24); ring_new(&d->e0); cmd(V2P(d->e0.t) | 1, 0, 16u << 10 | 1 << 16 | (u32)d->slot << 24); }       /* it said no; that is an answer */
    return -1;
}

/* ---- a device comes, a device goes ---- */
static u32 *ictx(Dev *d, u32 i) { return P2V(d->in + i * csz); }
static void detach(Dev *d) {
    if (!d->used) return; d->used = false; for (int i = 1; i <= NDEV; i++) if (dev[i].used && dev[i].up == d) detach(&dev[i]); for (int i = 0; i < d->nep; i++) { d->ep[i].on = false; if (!d->ep[i].hub) let_go(&d->ep[i]); }
    cmd(0, 0, 10u << 10 | (u32)d->slot << 24); dcbaa[d->slot] = 0; for (int i = 0; i < d->nep; i++) { ring_free(&d->ep[i].r); if (d->ep[i].buf) pput(V2P(d->ep[i].buf)); } ring_free(&d->e0); pput(d->ctx); pput(d->in); kprintf("USB: %x:%x was taken out\n", d->vid, d->pid); memset(d, 0, sizeof *d);
}
static void hub_look(Dev *h);
static void attach(Dev *up, u32 port, u32 speed) {
    if (cmd(0, 0, 9u << 10) != 1) return; u32 slot = cmd_slot; if (!slot || slot > NDEV) { if (slot) cmd(0, 0, 10u << 10 | slot << 24); return; }
    Dev *d = &dev[slot]; memset(d, 0, sizeof *d); d->used = true; d->slot = (u8)slot; d->speed = (u8)speed; d->port = (u8)port; d->up = up; d->ctx = pallocz(); d->in = pallocz(); ring_new(&d->e0); dcbaa[slot] = d->ctx;
    d->rootport = up ? up->rootport : (u8)port; d->depth = up ? (u8)(up->depth + 1) : 0; d->route = up ? up->route | MIN(port, 15u) << 4 * up->depth : 0;
    if (up && speed < 3) { if (up->speed == 3) { d->ttslot = up->slot; d->ttport = (u8)port; } else { d->ttslot = up->ttslot; d->ttport = up->ttport; } }
    u32 mps = speed >= 4 ? 512 : speed == 3 ? 64 : 8; ictx(d, 0)[1] = 3; u32 *s = ictx(d, 1), *e = ictx(d, 2); s[0] = d->route | speed << 20 | 1u << 27; s[1] = (u32)d->rootport << 16; s[2] = d->ttslot | (u32)d->ttport << 8;
    e[1] = 3 << 1 | 4 << 3 | mps << 16; *(u64 *)(e + 2) = V2P(d->e0.t) | 1; e[4] = 8;
    int i = 0; while (cmd(d->in, 0, 11u << 10 | slot << 24) != 1) { if (++i == 2) goto bad; nap(50); } nap(5);
    if (ctl(d, 0x80, 6, 0x100, 0, 8) < 8) goto bad; u32 m = speed >= 4 ? 1u << cb[7] : cb[7]; if (m != mps && m >= 8 && m <= 512) { memset(ictx(d, 0), 0, csz); ictx(d, 0)[1] = 2; e[1] = 3 << 1 | 4 << 3 | m << 16; cmd(d->in, 0, 13u << 10 | slot << 24); }
    if (ctl(d, 0x80, 6, 0x100, 0, 18) < 18) goto bad; d->cls = cb[4]; d->vid = (u16)(cb[8] | cb[9] << 8); d->pid = (u16)(cb[10] | cb[11] << 8);
    if (ctl(d, 0x80, 6, 0x200, 0, 9) < 9) goto bad; u32 tot = MIN((u32)(cb[2] | cb[3] << 8), 1024u); int got = ctl(d, 0x80, 6, 0x200, 0, tot); if (got < 9) goto bad; static u8 c[1024]; memcpy(c, cb, (size_t)got); if (ctl(d, 0, 9, c[5], 0, 0) < 0) goto bad;
    struct { u8 no, ep, ival, sub, proto; u16 mps, rl; bool hid; } f[NEPS]; int nf = 0; bool hid = false, hub = false; u8 no = 0, sub = 0, proto = 0; u16 rl = 0;
    for (u32 o = 0; o + 2 <= (u32)got && c[o] >= 2 && o + c[o] <= (u32)got; o += c[o]) {
        if (c[o + 1] == 4 && c[o] >= 9) { no = c[o + 2]; hid = c[o + 5] == 3 && !c[o + 3]; hub = c[o + 5] == 9 && !c[o + 3]; sub = c[o + 6]; proto = c[o + 7]; rl = 0; if (!d->cls) d->cls = c[o + 5]; }
        if (c[o + 1] == 0x21 && hid && c[o] >= 9) rl = (u16)(c[o + 7] | c[o + 8] << 8);
        if (c[o + 1] == 5 && c[o] >= 7 && (hid || hub) && c[o + 2] & 0x80 && (c[o + 3] & 3) == 3 && nf < NEPS) { f[nf].no = no; f[nf].ep = c[o + 2] & 15; f[nf].mps = (u16)((c[o + 4] | c[o + 5] << 8) & 0x7ff); f[nf].ival = c[o + 6]; f[nf].sub = sub; f[nf].proto = proto; f[nf].rl = rl; f[nf].hid = hid; nf++; hid = hub = false; }
    }
    u32 add = 1, top = 1; memset(ictx(d, 0), 0, csz);
    for (i = 0; i < nf; i++) { Ep *p = &d->ep[d->nep]; if (f[i].hid) { if (f[i].sub == 1) ctl(d, 0x21, 11, 1, f[i].no, 0); ctl(d, 0x21, 10, 0, f[i].no, 0); int n = ctl(d, 0x81, 6, 0x2200, f[i].no, MIN(f[i].rl, 4096u)); if (n <= 0) continue; hid_read(p, cb, (u32)n); if (!p->nf) { memset(p, 0, sizeof *p); continue; } } else p->hub = true;
        p->id = (u8)(f[i].ep * 2 + 1); p->mps = f[i].mps; ring_new(&p->r); p->buf = P2V(pallocz()); d->nep++; add |= 1u << p->id; top = MAX(top, (u32)p->id); u32 iv = MAX(f[i].ival, 1); if (speed >= 3) iv = MIN(iv, 16u) - 1; else { u32 k = 3; while (k < 10 && 1u << (k + 1) <= iv * 8) k++; iv = k; }
        e = ictx(d, 1u + p->id); memset(e, 0, 32); e[0] = iv << 16; e[1] = 3 << 1 | 7 << 3 | p->mps << 16; *(u64 *)(e + 2) = V2P(p->r.t) | 1; e[4] = p->mps | p->mps << 16; }
    if (d->nep) {
        Dev *h = NULL; for (i = 0; i < d->nep; i++) if (d->ep[i].hub) h = d; if (h) { int n = ctl(d, 0xa0, 6, speed >= 4 ? 0x2a00 : 0x2900, 0, speed >= 4 ? 12 : 9); if (n < 7) goto bad; d->hubports = MIN(cb[2], 15); }
        ictx(d, 0)[1] = add; s[0] = d->route | speed << 20 | (h ? 1u << 26 : 0) | top << 27; if (h) s[1] |= (u32)d->hubports << 24; if (cmd(d->in, 0, 12u << 10 | slot << 24) != 1) goto bad;
        for (i = 0; i < d->nep; i++) { d->ep[i].on = true; ask(d, &d->ep[i]); }
        if (h) { if (speed >= 4) ctl(d, 0x20, 12, d->depth, 0, 0); for (u32 p = 1; p <= d->hubports; p++) ctl(d, 0x23, 3, 8, p, 0); nap(100); hubwork |= 1u << slot % 32; }
    }
    { extern void pointer_abs(void); bool k = false, pt = false; for (i = 0; i < d->nep; i++) for (int j = 0; j < d->ep[i].nf; j++) { u8 q = d->ep[i].f[j].kind; if (q == F_AX) pointer_abs(); k |= q == F_KEYS || q == F_KEYLIST; pt |= q >= F_X && q <= F_AY && q != F_WHEEL; } kprintf("USB: %x:%x, %s%s%s\n", d->vid, d->pid, d->hubports ? "hub" : k ? "keyboard" : pt ? "" : "no driver for it", k && pt ? " and " : "", pt ? "pointer" : ""); }
    return;
bad: d->used = true; kprintf("USB: port %u did not answer well\n", port); detach(d);
}
static void hub_look(Dev *h) {
    for (u32 p = 1; p <= h->hubports; p++) {
        if (ctl(h, 0xa3, 0, 0, p, 4) < 4) return; u32 st = cb[0] | cb[1] << 8, ch = cb[2] | cb[3] << 8; static const u8 cl[] = { 16, 17, 18, 19, 20 }; for (u32 i = 0; i < 5; i++) if (ch >> i & 1) ctl(h, 0x23, 1, cl[i], p, 0); bool had = h->kids >> p & 1;
        if (had && (!(st & 1) || ch & 1)) { for (int i = 1; i <= NDEV; i++) if (dev[i].used && dev[i].up == h && dev[i].port == p) detach(&dev[i]); h->kids &= ~(1u << p); had = false; }
        if (had || !(st & 1) || h->depth >= 4) continue; nap(100); ctl(h, 0x23, 3, 4, p, 0); u32 k; for (k = 0; k < 20; k++) { nap(10); if (ctl(h, 0xa3, 0, 0, p, 4) < 4) return; if (!(cb[0] & 16) && cb[0] & 2) break; } ctl(h, 0x23, 1, 20, p, 0); if (k == 20) continue;
        st = cb[0] | cb[1] << 8; nap(10); h->kids |= 1u << p; attach(h, p, h->speed >= 4 ? 4 : st & 1 << 9 ? 2 : st & 1 << 10 ? 3 : 1); if (!h->used) return;
    }
}
#define PORT(n) op[0x100 + ((n) - 1) * 4]
enum { KEEP = 1 << 9 | 3 << 14 | 7 << 25, CHG = 0x7f << 17 };
static void port_look(u32 n) {
    u32 v = PORT(n); PORT(n) = (v & KEEP) | (v & CHG); Dev *d = NULL; for (int i = 1; i <= NDEV; i++) if (dev[i].used && !dev[i].up && dev[i].rootport == n) d = &dev[i];
    if (d && (!(v & 1) || v & 1 << 17)) { detach(d); d = NULL; } if (d || !(v & 1)) return;
    nap(100); v = PORT(n); if (!(v & 1)) return; if (!(v & 2)) { PORT(n) = (v & KEEP) | 16; u64 e = rdtsc() + tsc_khz * 300; while (!((v = PORT(n)) & 1 << 21) && rdtsc() < e) __asm__ volatile("pause"); nap(10); v = PORT(n); PORT(n) = (v & KEEP) | (v & CHG); if (!(v & 2)) return; }
    attach(NULL, n, v >> 10 & 15);
}
static void work(void) {
    if (busy) return; busy = true; op[1] = 8 | 16; ir[0] |= 1; events();
    for (int round = 0; round < 64; round++) { bool any = false; for (u32 n = 1; n <= nports; n++) if (portmask[n / 64] >> n % 64 & 1) { portmask[n / 64] &= ~(1ul << n % 64); any = true; port_look(n); }
        for (int i = 1; i <= NDEV; i++) if (hubwork >> i % 32 & 1 && dev[i].used && dev[i].hubports) { hubwork &= ~(1u << i % 32); any = true; hub_look(&dev[i]); } if (!any) break; }
    hubwork = 0; busy = false;
}
void usb_irq(int n) { if (live && (n < 0 || n == irq)) work(); }

/* ---- the controller ---- */
static bool start(u32 at) {
    u64 bar = pr(at, 0x10) & ~15u; if ((pr(at, 0x10) & 6) == 4) bar |= (u64)pr(at, 0x14) << 32; if (!bar) return false; pr_w(at, 4, (pr(at, 4) & 0xffff & ~(1u << 10)) | 6); map_regs(bar, 0x10000); cap = P2V(bar);
    volatile u32 *c = (void *)cap; u32 h1 = c[1], h2 = c[2], hc = c[4]; if (h1 == ~0u || !h1) return false; op = (void *)(cap + (c[0] & 255)); db = (void *)(cap + (c[5] & ~3u)); ir = (void *)(cap + (c[6] & ~31u) + 0x20); nports = h1 >> 24; csz = hc & 4 ? 64 : 32;
    for (u32 x = hc >> 16 << 2; x && x < 0xffff;) { volatile u32 *e = (void *)(cap + x); if ((*e & 255) == 1) { *e |= 1u << 24; u64 t = rdtsc() + tsc_khz * 1000; while (*e & 1 << 16 && rdtsc() < t) __asm__ volatile("pause"); e[1] = (e[1] & 0x1f1fee) | 7u << 29; } u32 n = *e >> 8 & 255; if (!n) break; x += n << 2; }      /* the BIOS lets go of it */
    op[0] &= ~1u; u64 t = rdtsc() + tsc_khz * 100; while (!(op[1] & 1) && rdtsc() < t) {} op[0] = 2; nap(2); t = rdtsc() + tsc_khz * 1000; while ((op[0] & 2 || op[1] & 1 << 11) && rdtsc() < t) {} if (op[0] & 2 || op[1] & 1 << 11) return false;
    if (!(hc & 1) && mem_total > 0x100000) return false;            /* it cannot reach memory above 4 GB */
    op[14] = MIN(h1 & 255, (u32)NDEV); u64 dp = pallocz(); dcbaa = P2V(dp); u32 sp = h2 >> 27 | (h2 >> 21 & 31) << 5; if (sp) { u64 a = pcontig((u32)(UP(sp * 8, PG) / PG)); u64 *l = P2V(a); for (u32 i = 0; i < sp; i++) l[i] = pallocz(); dcbaa[0] = a; }
    *(volatile u64 *)(op + 12) = dp; ring_new(&cr); *(volatile u64 *)(op + 6) = V2P(cr.t) | 1; er = P2V(pallocz()); ei = 0; ecy = 1; u64 seg = pallocz(); u64 *sg = P2V(seg); sg[0] = V2P(er); sg[1] = RN; if (!cb) cb = P2V(pallocz());
    ir[2] = 1; *(volatile u64 *)(ir + 6) = V2P(er); *(volatile u64 *)(ir + 4) = seg; ir[1] = 1000; /* at most 4000 times a second */ ir[0] = 3;
    u32 dest; bool msi = false; if (pr(at, 4) >> 16 & 16 && msi_to(&dest)) for (u32 p = pr(at, 0x34) & 0xfc, k = 0; p && k < 48; k++) { u32 w = pr(at, p); if ((w & 255) == 5) { bool b = w & 1 << 23; pr_w(at, p + 4, 0xfee00000u | dest << 12); if (b) pr_w(at, p + 8, 0); pr_w(at, p + (b ? 12 : 8), 0x41); pr_w(at, p, (w & ~(7u << 20)) | 1u << 16); msi = true; break; }
        if ((w & 255) == 17) { u32 tb = pr(at, p + 4); u32 bo = 0x10 + (tb & 7) * 4; u64 ba = pr(at, bo) & ~15u; if ((pr(at, bo) & 6) == 4) ba |= (u64)pr(at, bo + 4) << 32; ba += tb & ~7u; map_regs(ba, 64); volatile u32 *e = P2V(ba); pr_w(at, p, w | 1u << 31 | 1u << 30); e[0] = 0xfee00000u | dest << 12; e[1] = 0; e[2] = 0x41; e[3] = 0; pr_w(at, p, (w | 1u << 31) & ~(1u << 30)); msi = true; break; } p = w >> 8 & 0xfc; }
    if (msi) pr_w(at, 4, (pr(at, 4) & 0xffff) | 1u << 10); else { irq = (int)(pr(at, 0x3c) & 255); if (irq > 0 && irq < 16) pic_open(irq); else irq = -1; }
    op[0] |= 1 | 4; t = rdtsc() + tsc_khz * 100; while (op[1] & 1 && rdtsc() < t) {} live = !(op[1] & 1); return live;
}
static u32 find(u32 bus, int depth) {
    for (u32 d = 0; d < 32; d++) for (u32 fn = 0; fn < 8; fn++) { u32 at = 1u << 31 | bus << 16 | d << 11 | fn << 8, id = pr(at, 0); if (id == ~0u) { if (!fn) break; continue; } u32 cls = pr(at, 8) >> 8, hdr = pr(at, 12) >> 16 & 255;
        if (cls >> 8 == 0x604 && depth < 8) { u32 sub = pr(at, 0x18) >> 8 & 255; u32 r = sub > bus ? find(sub, depth + 1) : 0; if (r) return r; } if (cls == 0x0c0330 && start(at)) return usb_pci = at; if (!fn && !(hdr & 0x80)) break; } return 0;
}
static i64 g_usb(Node *n, char *b, size_t m) { (void)n; size_t o = 0; for (int i = 1; i <= NDEV && o < m; i++) if (dev[i].used) { int f = 0; for (int k = 0; k < dev[i].nep; k++) f += dev[i].ep[k].nf; o += (size_t)snprintf(b + o, m - o, "%d port %u%s speed %u %04x:%04x class %u %s\n", i, dev[i].port, dev[i].up ? " of a hub" : "", dev[i].speed, dev[i].vid, dev[i].pid, dev[i].cls, dev[i].hubports ? "hub" : f ? "input" : "-"); } return (i64)MIN(o, m); }
void usb_init(void) { mkgen("/proc/krox-usb", g_usb); if (!find(0, 0)) return; nap(20); for (u32 n = 1; n <= nports; n++) { u32 v = PORT(n); if (!(v & 1 << 9)) PORT(n) = (v & KEEP) | 1 << 9; } nap(100); for (u32 n = 1; n <= nports; n++) if (PORT(n) & 1) portmask[n / 64] |= 1ul << n % 64; work(); }
