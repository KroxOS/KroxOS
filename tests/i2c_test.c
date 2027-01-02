/* The touchpad driver (kernel/i2c.c) against a made-up laptop: PCI settings, Intel's I2C controller and a pad that speaks HID over it.
   The registers are memory nobody may touch: each touch traps, the model answers, the driver goes on. tests/i2c_test.sh builds and runs it. */
#define _GNU_SOURCE
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <ucontext.h>
#include "k.h"
u64 clk; u32 tsc_khz = 2500000; static u32 cf; enum { NF = 8 }; static struct { u32 at, r[64], mask[6]; bool d3, forgets; } fn[NF]; static int nfn;
static bool dead_low, deaf, slowwake, firm; static int wakes; int kprintf(const char *f, ...) { va_list a; va_start(a, f); printf("   "); vprintf(f, a); va_end(a); return 0; }
static int find(void) { for (int i = 0; i < nfn; i++) if (fn[i].at == (cf & ~255u)) return i; return -1; }
void outl(u16 p, u32 v) { if (p == 0xcf8) { cf = v; return; } int i = find(); if (i < 0) return; u32 o = cf & 252; if (o >= 0x10 && o < 0x28) { v = (v & fn[i].mask[(o - 16) / 4]) | (fn[i].r[o / 4] & 15 & ~fn[i].mask[(o - 16) / 4]); } if (o == 4) v = (fn[i].r[1] & 0xffff0000u) | (v & 0xffff); if (o == 0x84) { if (fn[i].r[33] & 3 && !(v & 3) && fn[i].forgets) for (int b = 4; b < 10; b++) fn[i].r[b] &= 15; } fn[i].r[o / 4] = v; }
u32 inl(u16 p) { (void)p; int i = find(); return i < 0 ? ~0u : fn[i].r[(cf & 252) / 4]; }
static int add(u32 d, u32 f, u32 id, u32 cls, bool multi) { int i = nfn++; memset(&fn[i], 0, sizeof fn[i]); fn[i].at = 1u << 31 | d << 11 | f << 8; fn[i].r[0] = id; fn[i].r[2] = cls << 16; fn[i].r[3] = multi ? 0x800000 : 0; return i; }
static void bar64(int i, int o, u64 b, u64 len, u32 fl) { fn[i].r[4 + o] = (u32)b | fl; fn[i].r[5 + o] = (u32)(b >> 32); fn[i].mask[o] = (u32)~(len - 1) & ~15u; fn[i].mask[o + 1] = (u32)(~(len - 1) >> 32); }
/* ---- the controller and the pad ---- */
static u8 rdesc[] = { 5, 1, 9, 2, 0xa1, 1, 0x85, 2, 9, 1, 0xa1, 0, 5, 9, 0x19, 1, 0x29, 2, 0x15, 0, 0x25, 1, 0x75, 1, 0x95, 2, 0x81, 2, 0x95, 6, 0x81, 3, 5, 1, 9, 0x30, 9, 0x31, 9, 0x38, 0x15, 0x81, 0x25, 0x7f, 0x75, 8, 0x95, 3, 0x81, 6, 0xc0, 0xc0,
    5, 13, 9, 5, 0xa1, 1, 0x85, 4, 9, 0x22, 0xa1, 2, 5, 1, 9, 0x30, 9, 0x31, 0x15, 0, 0x26, 0xff, 0x0f, 0x75, 16, 0x95, 2, 0x81, 2, 0xc0, 0xc0 };
static u32 reg[0x400]; static struct { u8 b; u64 at; } rx[256]; static int rh, rt, wn, rn; static u8 wb[64]; static u64 wire; static bool on, zero, ready; static u8 rep[64]; static int nrep;
static u8 dv[30] = { 30, 0, 0, 1, sizeof rdesc, 0, 2, 0, 3, 0, 40, 0, 4, 0, 0, 0, 5, 0, 6, 0, 0x3a, 9, 0x0a, 0x20, 0, 1 };
static u8 padbyte(int i) { if (wn >= 2) { u32 r = wb[0] | wb[1] << 8; if (r == 1) return i < 30 ? dv[i] : 0; if (r == 2) return i < (int)sizeof rdesc ? rdesc[i] : 0; return 0; } if (zero) return 0; return i < nrep ? rep[i] : 0; }
static u32 rd(u32 o, int f) {
    if (o == 0xfc) return reg[0x81] & 3 ? 0x44570140 : 0; switch (o) {
    case 0x10: { u32 v = rh < rt && rx[rh].at <= clk ? rx[rh++].b : 0; return v; } case 0x78: { u32 n = 0; for (int i = rh; i < rt; i++) n += rx[i].at <= clk; return n; } case 0x74: return 0;
    case 0x70: return 6 | (wire > clk ? 32u : 0); case 0x34: { u32 v = reg[0x34 / 4]; if (wire > clk) v &= ~(1u << 9); return v; } case 0x40: reg[0x34 / 4] = 0; return 0; case 0x54: reg[0x34 / 4] &= ~(1u << 6); return 1; case 0x9c: return on; } (void)f; return reg[o / 4];
}
static void wr(u32 o, u32 v) {
    reg[o / 4] = v; if (o == 0x6c) { on = v; rh = rt = wn = rn = 0; reg[0x34 / 4] = 0; } if (o != 0x10) return; if (!on) { printf("   data while it is off\n"); exit(1); }
    if (reg[1] != 0x15 || deaf || (slowwake && wakes++ < 1)) { reg[0x34 / 4] |= 1 << 6 | 1 << 9; rh = rt = wn = rn = 0; return; } if (wire < clk) wire = clk; wire += tsc_khz / 1000 * 23;      /* nine bits at 400 kHz */
    if (v & 0x100) { if (rh == rt) rh = rt = 0; rx[rt].b = padbyte(rn++); rx[rt++].at = wire; if (rt - rh > 64) { printf("   more asked than it can keep\n"); exit(1); } } else if (wn < 64) wb[wn++] = (u8)v;
    if (v & 0x200) { if (wn == 4 && wb[0] == 5 && wb[3] == 1) zero = true; else if (!wn && rn) { zero = false; if (ready) nrep = 0; } if (wn == 4 && wb[3] == 8) ready = true; wn = rn = 0; reg[0x34 / 4] |= 1 << 9; }
}
static u8 *base; static u64 physbar; static volatile int stepping; static u32 lasto; static bool wasw;
static bool lives(u64 ph) { for (int i = 0; i < nfn; i++) if (fn[i].at == (1u << 31 | 21 << 11 | 1 << 8)) { u64 b = (fn[i].r[4] & ~15u) | (u64)fn[i].r[5] << 32; return b == ph && fn[i].r[1] & 2 && !(fn[i].r[33] & 3) && !(dead_low && b > 0x6000000000); } return false; }
static void segv(int s, siginfo_t *si, void *c) { (void)s; ucontext_t *u = c; u8 *a = si->si_addr; if (a < base || a >= base + 4096) { printf("   a wild touch at %p\n", (void *)a); _exit(1); } lasto = (u32)(a - base); wasw = u->uc_mcontext.gregs[REG_ERR] & 2; mprotect(base, 4096, PROT_READ | PROT_WRITE); if (!wasw) *(u32 *)(base + lasto) = lives(physbar) ? rd(lasto, 0) : ~0u; u->uc_mcontext.gregs[REG_EFL] |= 0x100; clk += 500; }
static void trap(int s, siginfo_t *si, void *c) { (void)s; (void)si; ucontext_t *u = c; if (wasw && lives(physbar)) wr(lasto, *(u32 *)(base + lasto)); mprotect(base, 4096, PROT_NONE); u->uc_mcontext.gregs[REG_EFL] &= ~0x100; }
void map_regs(u64 p, u64 n) { (void)n; if (base) munmap(base, 4096); base = mmap(P2V(p), 4096, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0); physbar = p; } u64 now_ns(void) { return clk * 2 / 5; }
bool ram_has(u64 a, u64 n) { return a < 0x47fc00000 && a + n > 0x100000000; } void kbd_irq(void) {} void mouse_irq(void) {} static i64 (*gen)(Node *, char *, size_t); void mkgen(const char *p, i64 (*g)(Node *, char *, size_t)) { (void)p; gen = g; }
static i32 mx, my; static u32 mb; static int said; void key(u16 c, bool d) { (void)c; (void)d; } void pointer_say(bool abs, i32 x, i32 y, i32 w, u32 b) { (void)w; if (abs) { printf("   it speaks as a screen\n"); exit(1); } mx += x; my += y; mb = b; said++; }
void i2c_init(void), i2c_tick(u64); u64 i2c_next(void);
int main(int c, char **v) {
    const char *t = c > 1 ? v[1] : "none"; struct sigaction s = { .sa_sigaction = segv, .sa_flags = SA_SIGINFO }; sigaction(SIGSEGV, &s, NULL); s.sa_sigaction = trap; sigaction(SIGTRAP, &s, NULL); bool ok = true; firm = !strcmp(t, "given") || !strcmp(t, "forgets");
    int g = add(2, 0, 0xa7a08086, 0x300, false); bar64(g, 0, 0x6000000000, 16 << 20, 4); bar64(g, 2, 0x4000000000, 256 << 20, 12); int br = add(28, 0, 0x51b88086, 0x604, false); fn[br].r[3] = 0x10000; fn[br].r[9] = 0x1fff1; fn[br].r[6] = 0x10100; int h = add(31, 3, 0x51ca8086, 0x403, false); add(31, 0, 0x519d8086, 0x601, true); bar64(h, 0, 0x6001118000, 16384, 4); bar64(h, 4, 0x6001000000, 1 << 20, 4);
    for (u32 i = 0; i < 2; i++) { int p = add(21, i, i ? 0x51e98086 : 0x51e88086, 0xc80, true); bar64(p, 0, firm ? 0x600111c000 + i * 4096 : 0, 4096, 4); fn[p].r[1] = 0x100000; fn[p].r[13] = 0x80; fn[p].r[32] = 1; fn[p].r[33] = 3; fn[p].forgets = !strcmp(t, "forgets"); }
    dead_low = !strcmp(t, "second"); deaf = !strcmp(t, "deaf"); slowwake = !strcmp(t, "sleepy"); i2c_init(); char b[200]; gen(NULL, b, 200); printf("   %s", b); if (deaf) return strncmp(b, "none: ", 6) || i2c_next() != ~0ul;
    for (int i = 0; i < nfn; i++) if (fn[i].at == (1u << 31 | 21 << 11 | 1 << 8)) { u64 x = fn[i].r[5]; printf("   at %lx%08x\n", x, fn[i].r[4]); for (int k = 0; k < nfn; k++) for (int o = 0; o < 6; o += 2) { u64 z = (fn[k].r[4 + o] & ~15u) | (u64)fn[k].r[5 + o] << 32, n = ~(((u64)fn[k].mask[o + 1] << 32) | fn[k].mask[o]) + 1, me = (x << 32) | (fn[i].r[4] & ~15u); if (z && fn[k].mask[o] && !(k == i && !o) && me < z + n && me + 4096 > z) { printf("   it lies on another card\n"); ok = false; } } }
    int sx = 0; for (int i = 0; i < 400; i++) { if (ready && !nrep && i % 3 == 0 && i < 300) { static const u8 r[] = { 7, 0, 2, 1, 5, 0xfd, 0, 0 }; memcpy(rep, r, 8); nrep = 8; sx++; } u64 n = i2c_next(); if (n == ~0ul) break; while (now_ns() < n) clk += 2500; i2c_tick(now_ns()); }
    printf("   %d reports, %d heard, moved %d %d, button %u\n", sx, said, mx, my, mb); return !(ok && sx > 50 && said == sx && mx == 5 * sx && my == -3 * sx && mb == 1);
}
