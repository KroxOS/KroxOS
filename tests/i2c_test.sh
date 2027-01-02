#!/bin/bash
# The touchpad driver against a made-up laptop: nothing is needed but gcc.
cd "$(dirname "$0")/.." || exit 1; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT; cp kernel/i2c.c tests/i2c_test.c "$T"; cat > "$T/k.h" <<'H'
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef unsigned long u64; typedef int32_t i32; typedef long i64; typedef struct { int x; } Node; extern u64 clk; extern u32 tsc_khz;
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define UP(x, a) (((x) + (a) - 1) & ~((u64)(a) - 1))
#define NEL(a) (sizeof(a) / sizeof *(a))
#define P2V(p) ((void *)((u64)(p) + 0x100000000000ul))
#define V2P(p) ((u64)(p) - 0x100000000000ul)
static inline u64 rdtsc(void) { clk += 250; return clk; } static inline u64 pallocz(void) { return V2P(calloc(1, 4096)); } static inline void pput(u64 p) { free(P2V(p)); } static inline void *kzalloc(size_t n) { return calloc(1, n); } static inline void kfree(void *p) { free(p); }
static inline void cpuid(u32 l, u32 s, u32 *a, u32 *b, u32 *c, u32 *d) { (void)s; *a = l == 0x80000000 ? 0x80000008 : 0x3027; *b = *c = *d = 0; } void outl(u16, u32); u32 inl(u16); int kprintf(const char *, ...); u64 now_ns(void); void mkgen(const char *, i64 (*)(Node *, char *, size_t));
H
{ echo '#include "k.h"'; echo 'typedef struct { int x; } Ring; enum { NFLD = 48 };'; grep -E '^typedef struct \{ u16 off; |^typedef struct \{ u8 id; ' kernel/usb.c; sed -n '/---- what a device says about its reports/,/^bool hid_feed/p' kernel/usb.c; } > "$T/hid.c"
gcc -O1 -g -w -o "$T/t" "$T/i2c.c" "$T/i2c_test.c" "$T/hid.c" || exit 1; bad=0; for s in none given forgets second sleepy deaf; do echo "$s"; "$T/t" $s && echo "   passed" || { echo "   FAILED"; bad=1; }; done; exit $bad
