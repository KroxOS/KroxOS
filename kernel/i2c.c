/* The touchpad of a laptop: HID spoken over I2C, behind the small I2C controllers of Intel's chips (DesignWare).
   Where the pad is and which pin it pulls is written in the firmware's programs (AML), which we do not run. So the usual places are asked,
   and the pad is asked again and again whether it has something to say: often while a finger moves, seldom while nobody touches it.
   It stays in the way of working it has after a start: that of a mouse. */
#include "k.h"
extern void map_regs(u64, u64); void *hid_new(const u8 *desc, u32 len); bool hid_feed(void *h, const u8 *b, u32 len); void kbd_irq(void), mouse_irq(void); bool ram_has(u64 at, u64 len);
static u32 pr(u32 at, u32 o) { outl(0xcf8, at | o); return inl(0xcfc); } static void pw(u32 at, u32 o, u32 v) { outl(0xcf8, at | o); outl(0xcfc, v); }
static void nap(u32 us) { u64 e = rdtsc() + tsc_khz * us / 1000; while (rdtsc() < e) __asm__ volatile("pause"); }
static volatile u8 *rg; static void *pad; static u16 in_max, pvid, ppid; static u8 paddr; static u64 next_at = ~0ul, busy_till; static bool asked; static u32 quiet, nseen;
#define R(o) (*(volatile u32 *)(rg + (o)))
enum { CON = 0, TAR = 4, DATA = 0x10, HCNT = 0x1c, LCNT = 0x20, MASK = 0x30, RAW = 0x34, CLR = 0x40, ABRT = 0x54, EN = 0x6c, STAT = 0x70, TXN = 0x74, RXN = 0x78, HOLD = 0x7c, ENST = 0x9c, TYPE = 0xfc, STOP = 1 << 9, AGAIN = 1 << 10, READ = 1 << 8 };
static bool enable(bool on) { R(EN) = on; for (int i = 0; i < 200; i++) { if ((R(ENST) & 1) == on) return true; nap(25); } return false; }
static bool to(u8 addr) { if (!enable(false)) return false; R(CON) = 1 | 2 << 1 | 1 << 5 | 1 << 6; R(TAR) = addr; R(HCNT) = 120; R(LCNT) = 220; R(HOLD) = 40; R(MASK) = 0; (void)R(CLR); return enable(true); }
/* Sends n bytes, then reads m: 0, or -1 when nobody answered. */
static int talk(const u8 *w, u32 n, u8 *b, u32 m) {
    (void)R(CLR); while (R(RXN)) (void)R(DATA); u32 all = n + m, out = 0, in = 0; u64 e = rdtsc() + tsc_khz * (50 + all / 8);
    while (out < all || in < m) {
        if (R(RAW) & 1 << 6) { (void)R(ABRT); nap(50); while (R(RXN)) (void)R(DATA); return -1; } if (rdtsc() > e) { enable(false); enable(true); return -1; }
        if (out < all && out - MIN(out, n) - in < 32 && R(STAT) & 2) { u32 c = out < n ? w[out] : READ; if (out == n && n) c |= AGAIN; if (out + 1 == all) c |= STOP; R(DATA) = c; out++; } while (in < m && R(RXN)) b[in++] = (u8)R(DATA);
    }
    while (!(R(RAW) & (1 << 9 | 1 << 6)) && rdtsc() < e) __asm__ volatile("pause"); if (R(RAW) & 1 << 6) { (void)R(ABRT); return -1; } return 0;
}
static u32 w2(const u8 *p) { return p[0] | (u32)p[1] << 8; }
static bool meet(u8 addr, u16 reg) {
    u8 d[30], c[4] = { (u8)reg, (u8)(reg >> 8) }; if (talk(c, 2, d, 30) || w2(d) != 30 || w2(d + 2) != 0x100) return false; u32 rl = w2(d + 4), cr = w2(d + 16); if (!rl || rl > 4096 || w2(d + 10) < 3) return false; in_max = (u16)w2(d + 10); pvid = (u16)w2(d + 20); ppid = (u16)w2(d + 22);
    c[0] = (u8)cr; c[1] = (u8)(cr >> 8); c[2] = 0; c[3] = 8; talk(c, 4, NULL, 0); nap(60000); c[3] = 1; talk(c, 4, NULL, 0); nap(120000); u8 z[2]; talk(NULL, 0, z, 2);      /* wake up, start anew, and take the two zeros that say it has */
    u8 *r = P2V(pallocz()); u8 a[2] = { d[6], d[7] }; bool ok = !talk(a, 2, r, rl); if (ok) pad = hid_new(r, rl); pput(V2P(r)); if (!ok || !pad) { kprintf("Touchpad: %x:%x at %x is no mouse to us\n", pvid, ppid, addr); return false; }
    c[3] = 8; talk(c, 4, NULL, 0); paddr = addr; return true;
}
/* Firmware may leave these controllers without an address, as it has no use for them itself. Then we give one: above all that has an address already.
   How long a neighbour reaches is not asked (it would have to stop for that): never further than its address is even, and nothing in a laptop is longer than 64 GB. */
static u64 bar_of(u32 at, u32 o, bool *wide) { u32 l = pr(at, o); *wide = false; if (l & 1 || l == ~0u) return 0; *wide = (l & 6) == 4; return (l & ~15u) | (*wide ? (u64)pr(at, o + 4) << 32 : 0); }
static u64 top, low; static void around(u32 bus, int deep) {
    for (u32 d = 0; d < 32; d++) for (u32 fn = 0; fn < 8; fn++) {
        u32 at = 1u << 31 | bus << 16 | d << 11 | fn << 8; if (pr(at, 0) == ~0u) { if (!fn) break; continue; } u32 hdr = pr(at, 12) >> 16 & 255; bool br = (hdr & 127) == 1, w;
        for (u32 o = 0x10; o < (br ? 0x18u : 0x28u); o += 4) { u64 b = bar_of(at, o, &w); if (b >> 32) { top = MAX(top, b + MIN(b & -b, 64ul << 30)); low = MIN(low, b); } if (w) o += 4; }
        if (br) { u32 m = pr(at, 0x24); u64 f = (u64)pr(at, 0x28) << 32 | (m & 0xfff0) << 16, t = (u64)pr(at, 0x2c) << 32 | (m & 0xfff00000u) | 0xfffff; if ((m & 15) == 1 && t > f && t >> 32) { top = MAX(top, t + 1); low = MIN(low, f); } u32 sub = pr(at, 0x18) >> 8 & 255; if (sub > bus && deep < 8) around(sub, deep + 1); }
        if (!fn && !(hdr & 0x80)) break;
    }
}
static char why[160]; static void tell(const char *m, u32 at, u32 v) { snprintf(why, sizeof why, "%x.%x %s %x", at >> 11 & 31, at >> 8 & 7, m, v); kprintf("Touchpad: %s\n", why); }
static bool wake(u32 at, u64 bar) { map_regs(bar, 0x1000); rg = P2V(bar); pw(at, 4, (pr(at, 4) & 0xffff) | 6); R(0x204) = 0; nap(10); R(0x204) = 3; nap(100); return R(TYPE) == 0x44570140; }
static bool try(u32 at) {
    bool w; u64 bar = bar_of(at, 0x10, &w);
    if (pr(at, 4) >> 16 & 16) for (u32 p = pr(at, 0x34) & 0xfc, k = 0; p && k < 48; k++) { u32 c = pr(at, p); if ((c & 255) == 1) { if (pr(at, p + 4) & 3) { pw(at, p + 4, pr(at, p + 4) & ~3u); nap(12000); } break; } p = c >> 8 & 0xfc; }      /* it may be asleep, and forget its address in waking */
    if (bar && bar_of(at, 0x10, &w) != bar) { pw(at, 0x10, (u32)bar); if (w) pw(at, 0x14, (u32)(bar >> 32)); }
    if (bar) { if (!wake(at, bar)) { tell("is no controller we know:", at, R(TYPE)); return false; } }
    else {
        if (!w) { tell("has no address", at, pr(at, 0x10)); return false; } u32 a, b, c, d; cpuid(0x80000000, 0, &a, &b, &c, &d); u32 wide = 36; if (a >= 0x80000008) { cpuid(0x80000008, 0, &a, &b, &c, &d); wide = a & 255; }
        top = 0; low = ~0ul; around(0, 0); u64 end = 1ul << MIN(wide, 46u), try_[2] = { UP(top, 1ul << 20), low - (1ul << 20) }; bool ok = false; if (!top) { try_[0] = end / 2; try_[1] = 0; }
        for (int i = 0; i < 2 && !ok; i++) { bar = try_[i]; if (bar < 1ul << 32 || bar + (1ul << 20) > end || ram_has(bar, 1ul << 20)) continue; pw(at, 4, pr(at, 4) & 0xffff & ~6u); pw(at, 0x10, (u32)bar); pw(at, 0x14, (u32)(bar >> 32)); ok = wake(at, bar); if (!ok) { pw(at, 4, pr(at, 4) & 0xffff & ~6u); pw(at, 0x10, 0); pw(at, 0x14, 0); } }
        if (!ok) { tell("got no address that works, last", at, (u32)(bar >> 20)); return false; }
    }
    R(0x240) = (u32)bar; R(0x244) = (u32)(bar >> 32);
    static const struct { u8 a; u8 reg; } at_[] = { { 0x15, 1 }, { 0x15, 1 }, { 0x2c, 0x20 }, { 0x2c, 1 }, { 0x15, 0x20 }, { 0x2a, 1 }, { 0x38, 1 }, { 0x20, 0x20 }, { 0x4a, 1 }, { 0x5d, 1 } }; u8 was = 0; why[0] = 0;
    for (u32 i = 0; i < NEL(at_); i++) { if (at_[i].a != was && !to(at_[i].a)) { tell("does not start", at, R(ENST)); return false; } was = at_[i].a; if (meet(was, at_[i].reg)) return true; if (!i) nap(2000); } enable(false); if (!why[0]) tell("works, no pad answers, address", at, (u32)(bar >> 20)); return false;
}
static i64 g_pad(Node *n, char *b, size_t m) { (void)n; if (!pad) return snprintf(b, m, "none: %s\n", why[0] ? why : "no controller"); return snprintf(b, m, "%04x:%04x at %x, longest %u, heard %u\n", pvid, ppid, paddr, in_max, nseen); }
void i2c_init(void); void i2c_init(void) {
    mkgen("/proc/krox-touchpad", g_pad); for (u32 d = 0; d < 32 && !pad; d++) for (u32 fn = 0; fn < 8 && !pad; fn++) { u32 at = 1u << 31 | d << 11 | fn << 8, id = pr(at, 0); if (id == ~0u) { if (!fn) break; continue; } if ((id & 0xffff) == 0x8086 && pr(at, 8) >> 16 == 0x0c80 && try(at)) { kprintf("Touchpad: %x:%x\n", pvid, ppid); next_at = now_ns(); } if (!fn && !(pr(at, 12) >> 16 & 0x80)) break; }
}
u64 i2c_next(void); u64 i2c_next(void) { return next_at; }
/* One question costs about a millisecond on the wires, and nobody waits for it: asked at one time, read at the next. */
void i2c_tick(u64 now); void i2c_tick(u64 now) {
    if (now < next_at) return; kbd_irq(); mouse_irq(); u32 n = MIN((u32)in_max, 60u);
    if (asked) { asked = false; u8 b[64]; u32 got = 0; if (R(RAW) & 1 << 6) (void)R(ABRT); while (got < n && R(RXN)) b[got++] = (u8)R(DATA); while (R(RXN)) (void)R(DATA); u32 l = got >= 2 ? w2(b) : 0; if (l > 2 && l <= got) { nseen++; quiet = 0; hid_feed(pad, b + 2, l - 2); } else if (quiet < 1000) quiet++; }
    (void)R(CLR); if (!R(TXN) && !(R(STAT) & 1 << 5)) { for (u32 i = 0; i < n; i++) R(DATA) = READ | (i + 1 == n ? STOP : 0); asked = true; } else if (now > busy_till + 500000000) { enable(false); enable(true); } if (asked) busy_till = now;
    next_at = now + (quiet < 250 ? 8000000 : 24000000);
}
