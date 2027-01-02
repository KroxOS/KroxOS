/* What keeps a mistake from becoming a way in: random numbers nobody can guess, memory that is either written or run, and a processor
   that refuses to touch the memory of programs by accident. */
#include "k.h"
/* ---- random numbers: ChaCha20, whose key is replaced with every use, so that nothing given out before can be worked out later ---- */
static u32 key[8]; static u64 pool[8]; static u32 pooln; static bool hw_seed, hw_rand;
#define ROL(x, n) ((x) << (n) | (x) >> (32 - (n)))
#define QR(a, b, c, d) a += b, d = ROL(d ^ a, 16), c += d, b = ROL(b ^ c, 12), a += b, d = ROL(d ^ a, 8), c += d, b = ROL(b ^ c, 7)
static void block(const u32 *k, u64 n, const u32 *nonce, u32 *o) {
    u32 s[16] = { 0x61707865, 0x3320646e, 0x79622d32, 0x6b206574 }, x[16]; memcpy(s + 4, k, 32); s[12] = (u32)n; s[13] = nonce ? nonce[0] : (u32)(n >> 32); s[14] = nonce ? nonce[1] : 0; s[15] = nonce ? nonce[2] : 0; memcpy(x, s, 64);
    for (int i = 0; i < 10; i++) { QR(x[0], x[4], x[8], x[12]); QR(x[1], x[5], x[9], x[13]); QR(x[2], x[6], x[10], x[14]); QR(x[3], x[7], x[11], x[15]); QR(x[0], x[5], x[10], x[15]); QR(x[1], x[6], x[11], x[12]); QR(x[2], x[7], x[8], x[13]); QR(x[3], x[4], x[9], x[14]); }
    for (int i = 0; i < 16; i++) o[i] = x[i] + s[i];
}
/* New entropy is mixed into the key; whoever knows one of the two still knows nothing. */
static void mix(const void *d, size_t n) { const u8 *p = d; u32 o[16]; while (n) { size_t k = MIN(n, 32ul); u32 w[8] = { 0 }; memcpy(w, p, k); for (int i = 0; i < 8; i++) key[i] ^= w[i]; block(key, k, NULL, o); memcpy(key, o, 32); p += k; n -= k; } memset(o, 0, sizeof o); __asm__ volatile("" : : "r"(o) : "memory"); }
static bool hw(u64 *v) { u8 ok = 0; if (hw_seed) for (int i = 0; i < 64 && !ok; i++) __asm__ volatile("rdseed %0; setc %1" : "=r"(*v), "=qm"(ok) : : "cc"); if (!ok && hw_rand) for (int i = 0; i < 16 && !ok; i++) __asm__ volatile("rdrand %0; setc %1" : "=r"(*v), "=qm"(ok) : : "cc"); return ok; }
/* The moments at which the outside world does something: keys, packets, the disk. */
void rng_event(u32 what) { u64 t = rdtsc(); pool[pooln & 7] = (pool[pooln & 7] << 7 | pool[pooln & 7] >> 57) ^ t ^ (u64)what << 56; pooln++; }
void rng_add(const void *d, size_t n) { mix(d, n); }
void rng_get(void *out, size_t n) {
    static u64 last; static u32 seen; u64 t = rdtsc(); if (pooln - seen >= 64 || t - last > tsc_khz * 1000) { u64 h[4] = { t, 0, 0, 0 }; for (int i = 1; i < 4; i++) hw(&h[i]); mix(pool, sizeof pool); mix(h, sizeof h); seen = pooln; last = t; }
    u32 o[16]; u8 *p = out; u64 c = 0; u32 k[8]; block(key, c++, NULL, o); memcpy(key, o, 32); memcpy(k, o + 8, 32);      /* this request has a key of its own */
    while (n) { block(k, c++, NULL, o); size_t m = MIN(n, 64ul); memcpy(p, o, m); p += m; n -= m; } memset(o, 0, sizeof o); memset(k, 0, sizeof k); __asm__ volatile("" : : "r"(o), "r"(k) : "memory");
}
u64 rnd(void) { static u64 b[32]; static u32 left; if (!left) { rng_get(b, sizeof b); left = NEL(b); } u64 v = b[--left]; b[left] = 0; return v; }
/* The example of RFC 8439, 2.3.2: if the processor or the compiler disagrees with it, nothing that is secret would be. */
static void rng_check(void) { u32 k[8], o[16]; for (u32 i = 0; i < 8; i++) k[i] = (i * 4) | (i * 4 + 1) << 8 | (i * 4 + 2) << 16 | (i * 4 + 3) << 24; static const u32 nn[3] = { 0x09000000, 0x4a000000, 0 }; block(k, 1, nn, o); if (o[0] != 0xe4e7f110 || o[1] != 0x15593bd1 || o[15] != 0x4e3c50a2) panic("The random number generator is broken"); }
u64 __stack_chk_guard = 0x5bd1e995a7c300ff;
void __stack_chk_fail(void); void __stack_chk_fail(void) { panic("The stack of the kernel was written over"); }
__attribute__((optimize("no-stack-protector"))) void rng_init(void) {
    rng_check(); u32 a, b, c, d; cpuid(1, 0, &a, &b, &c, &d); hw_rand = c >> 30 & 1; cpuid(0, 0, &a, &b, &c, &d); if (a >= 7) { cpuid(7, 0, &a, &b, &c, &d); hw_seed = b >> 18 & 1; }
    u64 h[16]; for (int i = 0; i < 16; i++) { h[i] = rdtsc(); u64 v = 0; if (hw(&v)) h[i] ^= v; } mix(h, sizeof h);
    /* and how long the processor takes for the same thing again and again, which is never quite the same: for machines without the above */
    for (int r = 0; r < 64; r++) { u64 j[8]; for (int i = 0; i < 8; i++) { u64 x = 0; for (int q = 0; q < 8; q++) { u64 t = rdtsc(); cpuid(0, 0, &a, &b, &c, &d); x = (x << 8 | x >> 56) ^ (rdtsc() - t) ^ t; } j[i] = x; } mix(j, sizeof j); }
    __stack_chk_guard = rnd() & ~0xfful;      /* a zero byte in front stops strings */
}
/* ---- what the processor can forbid ---- */
bool has_smap, has_smep; extern const u64 smap_at[], smap_end[];
/* In the code there are empty places where the door to the memory of programs is opened and shut; on a processor that has the door they are filled in. */
void guard_early(void) {
    u32 a, b, c, d; cpuid(0, 0, &a, &b, &c, &d); if (a < 7) return; cpuid(7, 0, &a, &b, &c, &d); has_smep = b >> 7 & 1; has_smap = b >> 20 & 1; if (!has_smap) return;
    for (const u64 *p = smap_at; p < smap_end; p += 2) { u8 *at = (u8 *)p[0]; at[0] = 0x0f; at[1] = 0x01; at[2] = p[1] ? 0xcb : 0xca; } __asm__ volatile("mfence; cpuid" : "=a"(a) : "a"(0) : "rbx", "rcx", "rdx");
}
/* On every processor. */
void guard_cpu(void) {
    u32 a, b, c, d; cpuid(0, 0, &a, &b, &c, &d); u32 top = a; bool intel = b == 0x756e6547; u64 cr; __asm__ volatile("mov %%cr4,%0" : "=r"(cr)); if (has_smep) cr |= 1 << 20; if (has_smap) cr |= 1 << 21;
    if (top >= 7) { cpuid(7, 0, &a, &b, &c, &d); if (c >> 2 & 1) cr |= 1 << 11; if (intel && d >> 29 & 1 && d >> 26 & 1 && rdmsr(0x10a) >> 1 & 1) wrmsr(0x48, 1); }      /* UMIP; and the guesses of a program do not steer the kernel */
    cpuid(0x80000000, 0, &a, &b, &c, &d); if (a >= 0x80000021) { cpuid(0x80000021, 0, &a, &b, &c, &d); if (a >> 8 & 1) wrmsr(0xc0000080, rdmsr(0xc0000080) | 1 << 21); }
    __asm__ volatile("mov %0,%%cr4; clc" : : "r"(cr) : "cc", "memory"); if (has_smap) __asm__ volatile(".byte 0x0f,0x01,0xca");
}
/* ---- the kernel's own memory: what runs cannot be written, what can be written does not run ---- */
extern u8 _text[], _etext[], _erodata[], _end[]; extern u64 pml4[], pdptk[], pdpt[];
static u64 bits(u64 v) { return v < (u64)_etext ? 1 : v < (u64)_erodata ? 1 | PTE_NX : 3 | PTE_NX; }
void guard_map(void) {
    u64 lo = (u64)_text, hi = UP((u64)_end, PG); u64 *t2 = P2V(pallocz());                                   /* the place where the kernel runs: only it, page by page */
    for (u64 v = lo; v < hi; v += PG) { u64 i = v >> 21 & 511; if (!t2[i]) t2[i] = pallocz() | 3; ((u64 *)P2V(t2[i] & 0xffffffffff000ul))[v >> 12 & 511] = (v - KBASE) | bits(v); }
    /* everybody runs from the new tables before anything in the old ones, which the kernel ran from until now, says that it must not run */
    pdptk[510] = V2P(t2) | 3; pdptk[511] = 0; u64 x; __asm__ volatile("mov %%cr3,%0; mov %0,%%cr3" : "=r"(x) : : "memory"); shoot(NULL);
    /* all RAM, as the kernel sees it: never run; and the kernel's code not to be written there either */
    for (int i = 256; i < 511; i++) if (pml4[i] & 1) { u64 *c = P2V(pml4[i] & 0xffffffffff000ul); for (int j = 0; j < 512; j++) if (c[j] & 1) { u64 *e = P2V(c[j] & 0xffffffffff000ul); for (int k = 0; k < 512; k++) if (e[k] & 1) {
        u64 v = PHYS + ((u64)(i - 256) << 39 | (u64)j << 30 | (u64)k << 21), p = v - PHYS; if (p + (2ul << 20) <= lo - KBASE || p >= hi - KBASE) { e[k] |= PTE_NX; continue; }
        u64 n = palloc(), *t = P2V(n); for (u64 q = 0; q < 512; q++) { u64 y = p + q * PG, kv = y + KBASE; t[q] = y | (kv >= lo && kv < hi ? bits(kv) | PTE_NX : 3 | PTE_NX); } e[k] = n | 3; } } }
    __asm__ volatile("mov %%cr3,%0; mov %0,%%cr3" : "=r"(x) : : "memory"); shoot(NULL);
}
/* "guardtest=N" at the start breaks one rule on purpose; the only right answer is a stop (tests/guard.sh). */
__attribute__((noinline)) static void overrun(volatile u8 *p, int n) { for (int i = 0; i < n; i++) p[i] = 0x41; }
__attribute__((noinline)) static void victim(void) { u8 b[16]; overrun(b, 64); }
static u8 code[16] = { 0xc3 };
void guard_test(int n) {
    if (!n) return; kprintf("guard test %d: SMEP %d, SMAP %d\n", n, has_smep, has_smap);
    Mm *m = mm_new(); mm_map(m, 0x10000, PG, PROT_R | PROT_W | PROT_X, MAP_PRIVATE | MAP_FIXED | MAP_ANON, NULL, 0, 0); mm_fault(m, 0x10000, true, false, false); *(u8 *)P2V(mm_phys(m, 0x10000)) = 0xc3; mm_use(m);
    if (n == 1) *(volatile u8 *)_text = 0; if (n == 2) ((void (*)(void))(void *)code)(); if (n == 3) { u8 v = *(volatile u8 *)0x10000; kprintf("read %x\n", v); } if (n == 4) ((void (*)(void))0x10000)(); if (n == 5) victim();
    if (n == 6) *(volatile u8 *)P2V((u64)_text - KBASE) = 0; if (n == 7) ((void (*)(void))P2V((u64)code - KBASE))(); if (n == 8) *(volatile u8 *)0 = 1;
    kprintf("guard test %d: NOT STOPPED\n", n);
}
