/* Hammers what goes wrong when several processors work at once. gcc -O2 -static -pthread. ./smp_stress SECONDS */
#define _GNU_SOURCE
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include <errno.h>
#include <sys/eventfd.h>
#include <sys/epoll.h>
#include <semaphore.h>
static int secs = 5; static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static double end; static atomic_int bad; static atomic_long work;
#define FAIL(...) do { printf("FAIL " __VA_ARGS__); puts(""); fflush(stdout); atomic_fetch_add(&bad, 1); } while (0)
/* 1: a mutex with a condition, a plain counter inside */
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER, pi; static pthread_cond_t cv = PTHREAD_COND_INITIALIZER; static long cnt, picnt, turn; static atomic_long each;
static void *t_mutex(void *a) { (void)a; while (now() < end) for (int i = 0; i < 200; i++) { pthread_mutex_lock(&mu); cnt++; pthread_mutex_unlock(&mu); pthread_mutex_lock(&pi); picnt++; pthread_mutex_unlock(&pi); atomic_fetch_add(&each, 1); } return 0; }
static void *t_turn(void *a) { long me = (long)a; while (1) { pthread_mutex_lock(&mu); while (turn % 4 != me && now() < end) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); t.tv_nsec += 200000000; if (t.tv_nsec > 999999999) t.tv_sec++, t.tv_nsec -= 1000000000; pthread_cond_timedwait(&cv, &mu, &t); } if (now() >= end) { pthread_cond_broadcast(&cv); pthread_mutex_unlock(&mu); return 0; } turn++; pthread_cond_broadcast(&cv); pthread_mutex_unlock(&mu); } }
/* 2: memory comes and goes under threads that use the same address space */
static void *t_map(void *a) { unsigned s = (unsigned)(long)a; while (now() < end) { size_t n = 4096 * (1 + rand_r(&s) % 90); unsigned char *p = mmap(0, n, 3, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); if (p == MAP_FAILED) { FAIL("mmap %d", errno); return 0; } for (size_t i = 0; i < n; i += 4096) if (p[i + 7] || *(long *)(p + i + 2048)) { FAIL("new page not empty at %zu", i); return 0; } long tag = (long)p ^ rand_r(&s); for (size_t i = 0; i < n; i += 64) *(long *)(p + i) = tag; if (rand_r(&s) % 3 == 0) sched_yield(); for (size_t i = 0; i < n; i += 64) if (*(long *)(p + i) != tag) { FAIL("page changed by someone else"); return 0; } if (rand_r(&s) % 4 == 0) { madvise(p, n, MADV_DONTNEED); for (size_t i = 0; i < n; i += 4096) if (*(long *)(p + i)) { FAIL("page kept after DONTNEED"); return 0; } } munmap(p, n); atomic_fetch_add(&work, 1); } return 0; }
/* 3: a page is taken away from a thread that writes to it all the time: it must fault, never write into somebody else's memory */
static long *volatile hot; static atomic_long hits;
#include <setjmp.h>
static __thread sigjmp_buf jbuf; static void onsegv(int s, siginfo_t *i, void *c) { (void)s; (void)i; (void)c; siglongjmp(jbuf, 1); }
static void *t_hot(void *a) { (void)a; while (now() < end) { if (sigsetjmp(jbuf, 1) == 0) for (int i = 0; i < 100000; i++) { long *h = hot; if (h) *h = 0x5555aaaa5555aaaa; } else atomic_fetch_add(&hits, 1); } return 0; }
static void *t_take(void *a) { (void)a; while (now() < end) { long *p = mmap((void *)0x10000000000, 4096, 3, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0); *p = 1; hot = p; for (volatile int i = 0; i < 3000; i++) {} if (rand() & 1) { mprotect(p, 4096, PROT_READ); long v = *(volatile long *)p; for (volatile int i = 0; i < 2000; i++) {} long w = *(volatile long *)p; if (v != w) { FAIL("written after it became read only"); return 0; } } if (rand() & 1) munmap(p, 4096); else mmap(p, 4096, 0, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0); } hot = 0; return 0; }
/* 4: processes: fork while other threads write, copies must stay apart */
static long shared_[4096]; static void *t_write(void *a) { long k = (long)a; while (now() < end) for (int i = 0; i < 4096; i += 8) shared_[i + k]++; return 0; }
static void *t_fork(void *a) { long k = (long)a; while (now() < end) { int q[2]; if (pipe(q)) { FAIL("pipe %d", errno); return 0; } pid_t p = fork(); if (p < 0) { FAIL("fork %d", errno); return 0; } if (!p) { long c[64]; for (int i = 0; i < 64; i++) { c[i] = shared_[i * 64 + 7 + k * 0]; shared_[i * 64 + 7] = -77; } for (volatile int i = 0; i < 20000; i++) {} for (int i = 0; i < 64; i++) if (shared_[i * 64 + 7] != -77) _exit(3); long s = getpid(); if (write(q[1], &s, 8) != 8) _exit(4); _exit(c[0] == -77 ? 5 : 0); } close(q[1]); long s = 0; if (read(q[0], &s, 8) != 8 || s != p) FAIL("pipe from child: %ld", s); close(q[0]); int st; if (waitpid(p, &st, 0) != p || st) { FAIL("child ended with %x", st); return 0; } atomic_fetch_add(&work, 1); } return 0; }
/* 5: signals between threads and processes */
static atomic_long got; static void onusr(int s) { (void)s; atomic_fetch_add(&got, 1); }
static void *t_spin(void *a) { (void)a; double x = 1; while (now() < end) for (int i = 0; i < 20000; i++) x = x * 1.0000001 + 1e-9; if (x < 0) puts("?"); return 0; }
/* 6: wake-ups through eventfd and epoll, none may get lost */
static int ef, gf; static void *t_ping(void *a) { (void)a; long n = 0; int ep = epoll_create1(0); struct epoll_event e = { .events = EPOLLIN }; epoll_ctl(ep, EPOLL_CTL_ADD, gf, &e); while (now() < end) { eventfd_write(ef, 1); int r = epoll_wait(ep, &e, 1, 3000); if (r != 1) { FAIL("wake-up lost after %ld", n); return 0; } eventfd_t v; eventfd_read(gf, &v); n++; } eventfd_write(ef, 1000000); return (void *)n; }
static void *t_pong(void *a) { (void)a; for (;;) { eventfd_t v; eventfd_read(ef, &v); eventfd_write(gf, 1); if (v >= 1000000) return 0; } }
/* 7: floating point state survives moves */
static void *t_fpu(void *a) { double b = (double)(long)a; while (now() < end) { double v[16]; for (int i = 0; i < 16; i++) v[i] = b * 1000 + i; __asm__ volatile("movupd (%0),%%xmm0; movupd 16(%0),%%xmm5; movupd 32(%0),%%xmm15" : : "r"(v) : "xmm0", "xmm5", "xmm15"); long r; for (int i = 0; i < 200; i++) __asm__ volatile("syscall" : "=a"(r) : "a"(24) : "rcx", "r11", "memory"); double w[6]; __asm__ volatile("movupd %%xmm0,(%0); movupd %%xmm5,16(%0); movupd %%xmm15,32(%0)" : : "r"(w) : "memory"); for (int i = 0; i < 6; i++) if (w[i] != v[i]) { FAIL("floating point registers mixed up"); return 0; } } return 0; }
static void run(const char *name, int n, void *(*f[])(void *)) { pthread_t t[32]; int b = atomic_load(&bad); work = 0; end = now() + secs; double a = now(); for (long i = 0; i < n; i++) if (pthread_create(&t[i], 0, f[i], (void *)i)) FAIL("thread"); void *r, *s = 0; for (int i = 0; i < n; i++) { pthread_join(t[i], &r); if (r) s = r; } double d = now() - a; printf("%-10s %s  %.1f s  rounds %ld %ld\n", name, atomic_load(&bad) == b && d < secs + 3 ? "ok" : "BAD", d, (long)work, (long)s); if (d >= secs + 3) atomic_fetch_add(&bad, 1); fflush(stdout); }
#define R(name, ...) do { void *(*f[])(void *) = { __VA_ARGS__ }; run(name, sizeof f / sizeof *f, f); } while (0)
int main(int c, char **v) {
    if (c > 1) secs = atoi(v[1]); pthread_mutexattr_t ma; pthread_mutexattr_init(&ma); pthread_mutexattr_setprotocol(&ma, PTHREAD_PRIO_INHERIT); pthread_mutex_init(&pi, &ma); printf("processors: %ld\n", sysconf(_SC_NPROCESSORS_ONLN));
    struct sigaction sa = { .sa_sigaction = onsegv, .sa_flags = SA_SIGINFO | SA_NODEFER }; sigaction(SIGSEGV, &sa, 0); signal(SIGUSR1, onusr); ef = eventfd(0, 0); gf = eventfd(0, 0);
    if (c > 2) goto kills;
    R("mutex", t_mutex, t_mutex, t_mutex, t_mutex, t_mutex, t_mutex); if (cnt != each || picnt != each) FAIL("counted %ld and %ld, not %ld", cnt, picnt, (long)each); printf("  %ld locks\n", cnt);
    R("turns", t_turn, t_turn, t_turn, t_turn); printf("  %ld turns\n", turn);
    R("memory", t_map, t_map, t_map, t_map, t_map); R("taken", t_hot, t_take, t_hot, t_map, t_map); printf("  %ld faults caught\n", (long)hits);
    R("fork", t_fork, t_write, t_fork, t_write, t_map, t_fork); R("wake", t_ping, t_pong, t_spin, t_spin); R("fpu", t_fpu, t_fpu, t_fpu, t_fpu, t_fpu, t_spin);
    { end = now() + secs; pthread_t t[4]; for (long i = 0; i < 4; i++) pthread_create(&t[i], 0, t_spin, 0); long n = 0; while (now() < end - .5) { long g = got; pthread_kill(t[n++ & 3], SIGUSR1); double w = now() + 2; while (got == g && now() < w) sched_yield(); if (got == g) { FAIL("signal did not arrive"); break; } } for (int i = 0; i < 4; i++) pthread_join(t[i], 0); printf("signals    %ld sent, %ld arrived\n", n, (long)got); }
kills:;
    { int k = 0; double e = now() + secs; while (now() < e) { pid_t p = fork(); if (!p) { end = now() + 30; pthread_t t[3]; for (long i = 0; i < 3; i++) pthread_create(&t[i], 0, i ? t_map : t_spin, (void *)i); if (k & 1) { usleep(3000); _exit(7); } pause(); } usleep(2000 + k % 5 * 1000); if (!(k & 1)) kill(p, SIGKILL); int st; double w = now() + 5; while (waitpid(p, &st, WNOHANG) != p && now() < w) usleep(500); if (now() >= w) { FAIL("a killed program stays, round %d", k); char q[200]; for (int z = 0; z < 3; z++) { snprintf(q, sizeof q, "cat /proc/%d/task/*/stat /proc/%d/stat; head -5 /proc/stat", p, p); system(q); sleep(1); } break; } if (k & 1 ? st != 7 << 8 : st != SIGKILL) { FAIL("end was %x", st); break; } k++; } printf("kills      %d programs with 4 threads\n", k); }
    printf(atomic_load(&bad) ? "SMP STRESS: %d FAILED\n" : "SMP STRESS: ALL OK\n", (int)bad); return bad != 0;
}
