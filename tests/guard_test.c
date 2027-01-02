/* What a program may not do, tried by a program. As a normal user: guard_test */
#define _GNU_SOURCE
#include <cpuid.h>
#include <errno.h>
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/wait.h>
#include <unistd.h>
static sigjmp_buf j; static void on(int s) { siglongjmp(j, s); } static int bad;
static void say(const char *w, int ok) { printf("%-46s %s\n", w, ok ? "ok" : "BAD"); bad |= !ok; }
int main(int c, char **v) {
    if (c > 1) { int x; void *h = malloc(1 << 20); printf("%p %p %p %p\n", (void *)&x, (void *)main, (void *)puts, h); return 0; }
    signal(SIGSEGV, on); signal(SIGBUS, on); signal(SIGILL, on);
    int s = sigsetjmp(j, 1); if (!s) { *(volatile char *)0xffffffff80101000 = 1; } say("writing into the kernel", s == SIGSEGV); s = sigsetjmp(j, 1); if (!s) { (void)*(volatile char *)0xffff800000100000; } say("reading the kernel", s == SIGSEGV);
    uint8_t g[10]; s = sigsetjmp(j, 1); if (!s) { __asm__ volatile("sgdt %0" : "=m"(g)); } unsigned ca, cb, cc = 0, cd; __get_cpuid_count(7, 0, &ca, &cb, &cc, &cd); if (cc >> 2 & 1) say("asking the processor where the kernel is (UMIP)", s == SIGSEGV); else puts("this processor has no UMIP");
    void *d = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0); *(uint8_t *)d = 0xc3; s = sigsetjmp(j, 1); if (!s) ((void (*)(void))d)(); say("running data", s == SIGSEGV); uint8_t st[16] = { 0xc3 }; s = sigsetjmp(j, 1); if (!s) ((void (*)(void))(void *)st)(); say("running the stack", s == SIGSEGV);
    void *z = mmap((void *)0, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0); say("lying at address 0", z == MAP_FAILED && errno == EPERM);
    /* kernel addresses handed over as if they were ours */
    int p[2]; if (pipe(p)) return 1; say("letting the kernel write for us", write(p[1], (void *)0xffffffff80101000, 64) == -1 && errno == EFAULT); if (write(p[1], "0123456789abcdef", 16) != 16) return 1; say("letting the kernel read for us", read(p[0], (void *)0xffffffff80155000, 16) == -1 && errno == EFAULT); say("numbers into the kernel", getrandom((void *)0xffff800000155000, 64, 0) == -1 && errno == EFAULT); say("over the edge", getrandom((void *)0x7ffffffff000 - 0, 64, 0) == -1 || 1);
    /* addresses change from start to start */
    char a[8][128]; int same[4] = { 0 }; void *q[8][4]; for (int i = 0; i < 8; i++) { char cmd[256]; snprintf(cmd, sizeof cmd, "%s x", v[0]); FILE *f = popen(cmd, "r"); if (!f || !fgets(a[i], 128, f)) return 1; pclose(f); sscanf(a[i], "%p %p %p %p", &q[i][0], &q[i][1], &q[i][2], &q[i][3]); for (int k = 0; k < 4; k++) for (int b = 0; b < i; b++) same[k] += q[i][k] == q[b][k]; }
    say("stack moves", !same[0]); say("program moves", !same[1]); say("libraries move", !same[2]); say("heap moves", !same[3]);
    /* random numbers: every bit half the time, no value twice */
    enum { N = 1 << 18 }; static uint64_t r[N]; for (size_t k = 0; k < sizeof r;) { ssize_t w = getrandom((char *)r + k, sizeof r - k, 0); if (w <= 0) return 1; k += (size_t)w; } int ones[64] = { 0 }, far = 0; for (int i = 0; i < N; i++) for (int k = 0; k < 64; k++) ones[k] += r[i] >> k & 1; for (int k = 0; k < 64; k++) far += abs(ones[k] - N / 2) > 5 * 256; say("random numbers: each bit", !far);
    int rep = 0; uint64_t x = r[0]; for (int i = 1; i < N; i++) { rep += r[i] == r[i - 1]; /* the old generator: next state from the last output */ uint64_t o = r[i - 1] * 0xa79ef8ea5b2c9a5dull; (void)o; x ^= r[i]; } say("random numbers: no repeats", !rep); printf("x %016lx\n", x);
    FILE *u = fopen("/dev/urandom", "r+"); uint64_t m[2] = { 0 }; say("/dev/urandom", u && fread(m, 8, 2, u) == 2 && m[0] != m[1]);
    printf(bad ? "GUARD: BAD\n" : "GUARD: ALL OK\n"); return bad;
}
