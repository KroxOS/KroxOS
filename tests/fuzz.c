/* fuzz SECONDS [SEED] : a normal user calls the kernel with rubbish, many at a time. The kernel may refuse, and may end the caller; nothing else. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <sched.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
static uint64_t st; static uint64_t r(void) { st ^= st << 13; st ^= st >> 7; st ^= st << 17; return st * 0x2545f4914f6cdd1dull; } static uint32_t rn(uint32_t n) { return (uint32_t)(r() >> 33) % n; }
static char *buf; static pid_t top;
typedef struct { uint64_t n, a[6]; } Call; typedef struct { volatile uint32_t at; Call c[64]; volatile uint64_t done, ok; } Log; static Log *lg;
static uint64_t ptr(void) {
    switch (rn(14)) { case 0: return 0; case 1: return r(); case 2: return 0xffff800000000000ull + (r() & 0x3fffffff); case 3: return 0xffffffff80100000ull + (r() & 0xfffff); case 4: return 0x7ffffffff000ull - rn(64); case 5: return (uint64_t)buf + (1 << 20) - rn(64); case 6: return (uint64_t)buf + (3 << 20) + rn(4096); case 7: return 1ull << rn(64); default: return (uint64_t)buf + (rn(256) << 12 >> rn(12)) ; }
}
static uint64_t num(void) { static const uint64_t k[] = { 0, 1, 2, 3, 4, 7, 8, 16, 24, 32, 64, 127, 128, 255, 256, 512, 1023, 1024, 4095, 4096, 4097, 65535, 65536, 1 << 20, 0x7fffffff, 0x80000000, 0xffffffff, 0x100000000, 0x7fffffffffffffff, 0x8000000000000000, ~0ull, ~0ull - 1, -4096ull, 0x7ffffffff000 }; switch (rn(5)) { case 0: return r(); case 1: return r() >> rn(64); case 2: return 1ull << rn(64) | 1ull << rn(64); default: return k[rn(sizeof k / 8)]; } }
static uint64_t any(void) { switch (rn(10)) { case 0: case 1: case 2: case 3: return ptr(); case 4: case 5: case 6: return rn(48); /* often a file */ case 7: return (uint64_t)(rn(2) ? getpid() : rn(40)); default: return num(); } }
/* now and then something that looks right */
static void fill(void) {
    for (int i = 0; i < 24; i++) { char *p = buf + (rn(256) << 12 >> rn(12)); if (p > buf + (1 << 20) - 128) continue; switch (rn(6)) { case 0: ((uint64_t *)p)[0] = ptr(); ((uint64_t *)p)[1] = num(); break; case 1: for (int k = 0; k < 8; k++) ((uint64_t *)p)[k] = any(); break; case 2: { static const char *w[] = { "/tmp/fz/a", "/tmp/fz/b", "/tmp/fz", "/tmp/fz/c/d", "/proc/self/maps", "/proc/self/fd/3", "/dev/null", "/dev/zero", "/dev/urandom", "/proc/1/status", ".", "..", "", "/", "/tmp/fz/../fz/a", "/dev/ptmx", "/dev/tty", "/dev/fb0", "/dev/shm/q", "/proc/self/exe", "/dev/input/event0", "/dev/snd/pcmC0D0p", "/dev/dri/card0", "/proc/krox-box", "/sys/class" }; strcpy(p, w[rn(sizeof w / sizeof *w)]); break; } case 3: { uint16_t f[] = { 1, 2, 10, 16 }; *(uint16_t *)p = f[rn(4)]; if (rn(2)) strcpy(p + 2, "/tmp/fz/s"); else { *(uint16_t *)(p + 2) = (uint16_t)r(); *(uint32_t *)(p + 4) = rn(2) ? 0x0100007f : (uint32_t)r(); } break; } case 4: for (int k = 0; k < 16; k++) ((uint32_t *)p)[k] = (uint32_t)num(); break; default: for (int k = 0; k < 64; k++) p[k] = (char)r(); } }
}
static int skip(uint64_t n) { switch (n) { case 15: case 34: case 35: case 60: case 230: case 231: case 62: case 200: case 234: case 129: case 297: case 169: case 247: case 61: case 424: case 112: case 109: case 101: return 1; } return 0; }
static void sock(void) { int d[] = { 1, 2, 10, 16 }, t[] = { 1, 2, 3, 5 }; int a = rn(3) ? socket(d[rn(4)], t[rn(4)] | (rn(2) ? SOCK_NONBLOCK : 0), (int)(rn(2) ? 0 : rn(20))) : -1, p[2]; (void)a; switch (rn(7)) { case 0: if (pipe2(p, O_NONBLOCK)) {} break; case 1: if (socketpair(1, t[rn(4)] | SOCK_NONBLOCK, 0, p)) {} break; case 2: epoll_create1(0); break; case 3: syscall(SYS_eventfd2, rn(3), O_NONBLOCK); break; case 4: syscall(SYS_timerfd_create, rn(2), O_NONBLOCK); break; case 5: syscall(SYS_memfd_create, "m", rn(4)); break; default: open(rn(2) ? "/tmp/fz/a" : "/dev/ptmx", O_RDWR | O_CREAT | O_NONBLOCK, 0600); } }
static void wake(int s) { (void)s; }
static void child(uint64_t seed, int secs) {
    st = seed | 1; prctl(PR_SET_PDEATHSIG, SIGKILL); struct rlimit l = { 64, 64 }; setrlimit(RLIMIT_NOFILE, &l); l.rlim_cur = l.rlim_max = 0; setrlimit(RLIMIT_CORE, &l); time_t e = time(NULL) + secs; for (int s = 1; s < 32; s++) if (s != SIGKILL && s != SIGSTOP && s != SIGSEGV && s != SIGALRM) signal(s, SIG_IGN);
    for (uint64_t i = 0;; i++) { if (!(i & 63)) { if (time(NULL) > e) _exit(0); struct sigaction sa = { .sa_handler = wake }; sigaction(SIGALRM, &sa, NULL); sigset_t no; sigemptyset(&no); sigprocmask(SIG_SETMASK, &no, NULL); struct itimerval it = { { 0, 20000 }, { 0, 20000 } }; setitimer(ITIMER_REAL, &it, NULL); fill(); sock(); }
        uint64_t n = rn(12) ? rn(335) : rn(8) ? 424 + rn(40) : r(); if (skip(n)) continue; if (n == 57 || n == 58 || n == 56 || n == 435) { if (rn(40)) continue; if (n == 56 || n == 435) n = 57; if (n == 58) n = 57; }
        Call *c = &lg->c[lg->at & 63]; c->n = n; for (int k = 0; k < 6; k++) c->a[k] = any(); if (n == 9 || n == 11 || n == 10 || n == 25 || n == 28) if (c->a[0] < (uint64_t)buf + (4 << 20) && c->a[0] >= (uint64_t)buf && n != 28) c->a[0] += 8 << 20; if (n == 9) c->a[3] &= ~16ull; if (n == 11 || n == 10 || n == 25) { if (c->a[0] < (uint64_t)buf + (8 << 20) || c->a[0] > (uint64_t)buf + (64 << 20)) c->a[0] = (uint64_t)buf + (8 << 20) + (rn(4096) << 12); c->a[1] &= 0x3ffffff; if (n == 25) c->a[3] &= ~2ull; } if (n == 12) c->a[0] = 0;
        __atomic_thread_fence(__ATOMIC_SEQ_CST); lg->at++; long v = syscall((long)n, c->a[0], c->a[1], c->a[2], c->a[3], c->a[4], c->a[5]); if (n == 57 && !v) _exit(0); lg->done++; if (v >= 0 || errno == 0) lg->ok++; if (n == 57) while (waitpid(-1, NULL, WNOHANG) > 0) {} }
}
int main(int c, char **v) {
    int secs = c > 1 ? atoi(v[1]) : 10, N = c > 3 ? atoi(v[3]) : 6; uint64_t seed = c > 2 ? strtoull(v[2], NULL, 0) : (uint64_t)time(NULL) * 7919; if (!getuid()) { if (setgid(1000) || setuid(1000)) return 1; } top = getpid(); mkdir("/tmp/fz", 0777); if (chdir("/tmp/fz")) return 1; printf("seed %lu, uid %d\n", seed, getuid()); fflush(stdout);
    Log *all = mmap(NULL, sizeof(Log) * (size_t)N, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANON, -1, 0); time_t e = time(NULL) + secs; pid_t p[32] = { 0 }; uint64_t born = 0; int how[64] = { 0 };
    while (time(NULL) < e) { for (int i = 0; i < N; i++) if (!p[i]) { uint64_t s = seed * 1000003 + born++; p[i] = fork(); if (!p[i]) { int nul = open("/dev/null", O_RDWR); for (int k = 0; k < 3; k++) dup2(nul, k); setsid(); lg = &all[i]; buf = mmap(NULL, 96 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0); munmap(buf + (1 << 20), 1 << 20); child(s * 0x9e3779b97f4a7c15ull, (int)(e - time(NULL))); } } int w; pid_t g = waitpid(-1, &w, WNOHANG); if (!g) { static uint64_t was[32]; usleep(150000); for (int i = 0; i < N; i++) { if (p[i] && all[i].done == was[i]) { kill(-p[i], SIGKILL); kill(p[i], SIGKILL); } was[i] = all[i].done; } continue; } for (int i = 0; i < N; i++) if (p[i] == g) { p[i] = 0; if (WIFSIGNALED(w)) how[WTERMSIG(w) & 63]++; kill(-g, SIGKILL); } }
    for (int i = 0; i < N; i++) if (p[i]) { kill(-p[i], SIGKILL); kill(p[i], SIGKILL); } while (waitpid(-1, NULL, 0) > 0) {} uint64_t d = 0, o = 0; for (int i = 0; i < N; i++) d += all[i].done, o += all[i].ok; printf("%lu calls, %lu accepted, %lu programs", d, o, born); for (int i = 0; i < 64; i++) if (how[i]) printf(", signal %d: %d", i, how[i]); puts("\nFUZZ: THE KERNEL STANDS"); return 0;
}
