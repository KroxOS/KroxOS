/* krox-bench: what this machine really does. Every number is measured here and now; the middle of several runs is shown. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1000 + (double)t.tv_nsec / 1e6; }
static int up(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }
static double mid(double (*f)(void), int n) { double v[25]; for (int i = 0; i < n; i++) v[i] = f(); qsort(v, (size_t)n, sizeof *v, up); return v[n / 2]; }
static volatile uint64_t sink;
/* A mix of whole numbers, branches and small jumps in memory, as programs do. Millions of steps a second. */
static double work(double ms) { static __thread uint32_t t[4096]; uint64_t x = 88172645463325252u, s = 0, n = 0; double e = now() + ms, t0 = now(); while (now() < e) for (int i = 0; i < 20000; i++, n++) { x ^= x << 13; x ^= x >> 7; x ^= x << 17; uint32_t *p = &t[x & 4095]; if (*p & 1) s += *p * 31; else s ^= x; *p += (uint32_t)s; } sink = s; return (double)n / (now() - t0) / 1000; }
static double one(void) { return work(60); }
static void *thr(void *u) { *(double *)u = work(250); return NULL; }
static double all(void) { long n = sysconf(_SC_NPROCESSORS_ONLN); if (n > 64) n = 64; pthread_t t[64]; double v[64], s = 0; for (long i = 0; i < n; i++) pthread_create(&t[i], NULL, thr, &v[i]); for (long i = 0; i < n; i++) { pthread_join(t[i], NULL); s += v[i]; } return s; }
static double mem(void) { enum { M = 64 << 20 }; static char *a, *b; if (!a) { a = malloc(M); b = malloc(M); memset(a, 1, M); memset(b, 2, M); } double t = now(); for (int i = 0; i < 3; i++) memcpy(i & 1 ? a : b, i & 1 ? b : a, M); return 3 * 64 / 1024. / ((now() - t) / 1000); }
static double sysc(void) { double t = now(); for (int i = 0; i < 100000; i++) syscall(SYS_getppid); return (now() - t) * 1e6 / 100000; }
static double page(void) { enum { P = 4000 }; double t = now(); char *p = mmap(NULL, P * 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); for (int i = 0; i < P; i++) p[i * 4096] = 1; double r = (now() - t) * 1000 / P; munmap(p, P * 4096); return r; }
static double start(void) { double t = now(); for (volatile int i = 0; i < 20; i++) { pid_t p = vfork(); if (!p) { execl("/usr/bin/true", "true", (char *)NULL); _exit(1); } waitpid(p, NULL, 0); } return (now() - t) / 20; }
static double turn(void) { int a[2], b[2]; char c = 0; if (pipe(a) || pipe(b)) return 0; pid_t p = fork(); if (!p) { while (read(a[0], &c, 1) == 1 && c != 9) if (write(b[1], &c, 1) != 1) break; _exit(0); } double t = now(); for (int i = 0; i < 5000; i++) if (write(a[1], &c, 1) != 1 || read(b[0], &c, 1) != 1) break; double r = (now() - t) * 1000 / 5000 / 2; c = 9; if (write(a[1], &c, 1) < 0) {} waitpid(p, NULL, 0); close(a[0]); close(a[1]); close(b[0]); close(b[1]); return r; }
static double wake(void) { double w = 0; for (int i = 0; i < 40; i++) { double t = now() + 1; struct timespec z = { 0, 1000000 }; nanosleep(&z, NULL); double l = now() - t; if (l > w) w = l; } return w * 1000; }
static double file(void) { char p[64]; snprintf(p, sizeof p, "/tmp/krox-bench.%d", (int)getpid()); double t = now(); for (int i = 0; i < 500; i++) { int f = open(p, O_CREAT | O_WRONLY | O_TRUNC, 0600); if (f < 0 || write(f, p, sizeof p) < 0) return 0; close(f); unlink(p); } return (now() - t) * 1000 / 500; }
int main(void) {
    struct utsname u; uname(&u); printf("\033[1m%s %s\033[0m, %ld işlemci\n", u.sysname, u.release, sysconf(_SC_NPROCESSORS_ONLN)); fflush(stdout);
    struct { const char *n, *u; double (*f)(void); int k; const char *w; } t[] = { { "Tek çekirdek", "M adım/sn", one, 5, "yüksek iyi" }, { "Bütün çekirdekler", "M adım/sn", all, 1, "yüksek iyi" }, { "RAM kopyalama", "GB/sn", mem, 5, "yüksek iyi" }, { "Çekirdeğe sorma", "ns", sysc, 7, "düşük iyi" }, { "Yeni bellek sayfası", "µs", page, 7, "düşük iyi" }, { "İşlem değiştirme", "µs", turn, 5, "düşük iyi" }, { "Program başlatma", "ms", start, 5, "düşük iyi" }, { "Dosya aç, yaz, sil", "µs", file, 5, "düşük iyi" }, { "En geç uyanma (40 denemede)", "µs", wake, 5, "düşük iyi" } };
    for (size_t i = 0; i < sizeof t / sizeof *t; i++) { printf("  %s", t[i].n); fflush(stdout); double v = mid(t[i].f, t[i].k); printf("\033[34G\033[1m%9.*f\033[0m %-10s \033[90m%s\033[0m\n", v < 10 ? 2 : v < 100 ? 1 : 0, v, t[i].u, t[i].w); }
    return 0;
}
