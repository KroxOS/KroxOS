/* Holes that were found by reading the kernel, each tried again by a program. Started as root: what is tried runs as a normal user.
   hole_test        all of them
   hole_test 3 7    only numbers 3 to 7                                                          build: gcc -O1 -pthread */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/ioctl.h>
#include <sys/ipc.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/shm.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>
#define RF "/tmp/ht-root"
static pid_t rootp; static int shmr; static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static int is(int e) { return errno == e; }
static int whole(void) { char b[16] = ""; int f = open(RF, O_RDONLY); ssize_t n = read(f, b, 15); close(f); return n == 7 && !memcmp(b, "secret\n", 7); }

static int opath(void) { int f = open(RF, O_PATH | O_RDWR); int r = ftruncate(f, 0); return r == -1 && whole(); }
static int mprot(void) { int f = open(RF, O_RDONLY); char *p = mmap(NULL, 4096, PROT_READ, MAP_SHARED, f, 0); if (p == MAP_FAILED) return 0; int r = mprotect(p, 4096, PROT_READ | PROT_WRITE); if (!r) p[0] = 'X'; return r == -1 && is(EACCES) && whole(); }
static int falloc(void) { int f = open(RF, O_RDONLY); int r = fallocate(f, FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE, 0, 4096); return r == -1 && whole(); }
static int sigs(void) { siginfo_t si; memset(&si, 0, sizeof si); si.si_code = SI_QUEUE; int a = (int)syscall(SYS_rt_sigqueueinfo, rootp, SIGURG, &si), ea = errno, b = (int)syscall(SYS_tkill, rootp, SIGURG), eb = errno, c = (int)syscall(SYS_tgkill, rootp, rootp, SIGURG), ec = errno; return a == -1 && ea == EPERM && b == -1 && eb == EPERM && c == -1 && ec == EPERM; }
static int clocks(void) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); t.tv_sec += 1; return clock_settime(CLOCK_REALTIME, &t) == -1 && is(EPERM); }
static int limits(void) { struct rlimit l = { 100, 100 }, h; int a = prlimit(rootp, RLIMIT_NOFILE, &l, NULL), ea = errno; getrlimit(RLIMIT_NOFILE, &h); h.rlim_max += 1; int b = setrlimit(RLIMIT_NOFILE, &h); return a == -1 && ea == EPERM && b == -1 && is(EPERM); }
static int times(void) { struct timespec t[2] = { { 1, 0 }, { 1, 0 } }; int a = utimensat(AT_FDCWD, RF, t, 0), ea = errno, b = utimensat(AT_FDCWD, RF, NULL, 0), eb = errno; struct stat s; stat(RF, &s); return a == -1 && ea == EPERM && b == -1 && eb == EACCES && s.st_mtime > 1; }
static int ren(void) { int a = rename(RF, "/tmp/ht-mine"); if (!a) rename("/tmp/ht-mine", RF); int f = open("/tmp/ht-own", O_CREAT | O_RDWR, 0600); close(f); int b = rename("/tmp/ht-own", RF), c = renameat2(AT_FDCWD, "/tmp/ht-own", AT_FDCWD, "/tmp/ht-own2", RENAME_EXCHANGE); int ec = errno; unlink("/tmp/ht-own"); return a == -1 && b == -1 && c == -1 && ec != 0 && whole(); }
static int epl(void) { int a = epoll_create1(0), b = epoll_create1(0); struct epoll_event e = { .events = EPOLLIN }; epoll_ctl(a, EPOLL_CTL_ADD, b, &e); int r = epoll_ctl(b, EPOLL_CTL_ADD, a, &e); int ok = r == -1 && is(ELOOP), q = epoll_create1(0), n = 0; for (; n < 100; n++) { int w = epoll_create1(0); if (epoll_ctl(w, EPOLL_CTL_ADD, q, &e)) break; q = w; } return ok && n < 10; }
static int binds(void) { struct sockaddr_un u = { .sun_family = AF_UNIX, .sun_path = "/etc/ht-sock" }; int s = socket(AF_UNIX, SOCK_STREAM, 0); int a = bind(s, (void *)&u, sizeof u), ea = errno; strcpy(u.sun_path, "/tmp/ht-rsock"); int c = socket(AF_UNIX, SOCK_STREAM, 0), b = connect(c, (void *)&u, sizeof u); return a == -1 && ea == EACCES && b == -1 && is(EACCES); }
static int pgrp(void) { int m = posix_openpt(O_RDWR | O_NOCTTY); int g = getpgid(rootp); return m >= 0 && ioctl(m, TIOCSPGRP, &g) == -1; }
static int minc(void) { double t = now(); static unsigned char v[1]; void *p = mmap(NULL, 4096, PROT_READ, MAP_PRIVATE | MAP_ANON, -1, 0); int a = mincore(p, 1ul << 46, v), ea = errno, b = madvise((void *)0x10000, 1ul << 46, MADV_DONTNEED); (void)b; void *big = mmap(NULL, 1ul << 44, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0); if (big != MAP_FAILED) { mprotect(big, 1ul << 44, PROT_READ); madvise(big, 1ul << 44, MADV_DONTNEED); char s[4096]; int f = open("/proc/self/smaps_rollup", O_RDONLY); if (read(f, s, 4096) < 0) return 0; void *q = mremap(big, 1ul << 44, (1ul << 44) + 4096, MREMAP_MAYMOVE); if (q != MAP_FAILED) big = q; if (!fork()) _exit(0); wait(NULL); munmap(big, (1ul << 44) + 4096); } t = now() - t; printf("(%.2f s) ", t); return a == -1 && ea == ENOMEM && t < 5; }
static int nod(void) { return mknod("/tmp/ht-dev", S_IFBLK | 0666, 0x800) == -1 && is(EPERM) && mknod("/tmp/ht-dev", S_IFLNK | 0666, 0) == -1; }
static int seal(void) { int f = open(RF, O_RDONLY); return fcntl(f, 1033, 15) == -1; }
static int shms(void) { void *p = shmat(shmr, NULL, 0); int a = p == (void *)-1, b = shmctl(shmr, IPC_RMID, NULL); return a && b == -1 && is(EPERM); }
static int exe(void) { char *v[] = { "x", NULL }; execv("/tmp/ht-exe", v); return is(EACCES); }
static int procs(void) { char p[64]; static const char *n[] = { "maps", "environ", "fd/0" }; for (int i = 0; i < 3; i++) { snprintf(p, 64, "/proc/%d/%s", rootp, n[i]); if (open(p, O_RDONLY) >= 0) return 0; } snprintf(p, 64, "/proc/%d/krox", rootp); int f = open(p, O_WRONLY); return f < 0 || write(f, "frozen 1\n", 9) < 0; }
static int prio(void) { cpu_set_t c; CPU_ZERO(&c); CPU_SET(0, &c); int a = sched_setaffinity(rootp, sizeof c, &c), b = setpriority(PRIO_PROCESS, (id_t)rootp, 19); return a == -1 && b == -1; }
static int grp(void) { if (!fork()) { setpgid(0, 0); _exit(!(setpgid(0, getpgid(rootp)) == -1)); } int s; wait(&s); return s == 0; }
static int empties(void) { int s[2]; if (socketpair(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK, 0, s)) return 0; int n = 0; while (n < 20000 && send(s[0], "", 0, 0) == 0) n++; printf("(%d) ", n); return n < 20000; }
static int iovs(void) { int s[2]; if (socketpair(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK, 0, s)) return 0; static char b[4096]; struct iovec v[2] = { { b, 3000 }, { b, (size_t)0 - 2900 } }; struct msghdr h = { .msg_iov = v, .msg_iovlen = 2 }; ssize_t a = sendmsg(s[0], &h, 0); int u = socket(AF_INET, SOCK_DGRAM, 0); struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htobe16(9), .sin_addr = { htobe32(0x0a000202) } }; h.msg_name = &to; h.msg_namelen = sizeof to; ssize_t c = sendmsg(u, &h, 0); return a == -1 && c == -1; }
static int cloex(void) { int f = open("/dev/null", O_RDONLY); return syscall(SYS_ioctl, (1ul << 32) | (unsigned)f, FIOCLEX, 0) == 0 && fcntl(f, F_GETFD) == 1; }
static int nest(void) { struct rlimit l; getrlimit(RLIMIT_NOFILE, &l); l.rlim_cur = 20000; setrlimit(RLIMIT_NOFILE, &l); int last = open("/dev/null", O_RDONLY); for (int i = 0; i < 5000; i++) { int s[2]; if (socketpair(AF_UNIX, SOCK_DGRAM, 0, s)) return 0; union { struct cmsghdr h; char b[CMSG_SPACE(4)]; } c; memset(&c, 0, sizeof c); struct iovec v = { "x", 1 }; struct msghdr m = { .msg_iov = &v, .msg_iovlen = 1, .msg_control = &c, .msg_controllen = sizeof c }; c.h.cmsg_len = CMSG_LEN(4); c.h.cmsg_level = SOL_SOCKET; c.h.cmsg_type = SCM_RIGHTS; memcpy(CMSG_DATA(&c.h), &last, 4); if (sendmsg(s[0], &m, 0) != 1) return 0; close(last); close(s[0]); last = s[1]; } close(last); return 1; }
static int sparse(void) { int f = memfd_create("s", 0); errno = 0; ssize_t a = pwrite(f, "x", 1, (1l << 38) - 2); close(f); printf("(%zd, %d) ", a, errno); f = memfd_create("s", 0); a = pwrite(f, "x", 1, (1l << 62)); return a == -1; }
static volatile int got; static void onusr(int s, siginfo_t *i, void *u) { (void)s; (void)i; ucontext_t *c = u; uint8_t *f = (uint8_t *)c->uc_mcontext.fpregs; uint32_t m; memcpy(&m, f + 464, 4); if (m == 0x46505853) { uint64_t all = ~0ull; memcpy(f + 512, &all, 8); } memset(f + 24, 0xff, 8); got = 1; }
static int fpu(void) { struct sigaction a = { .sa_sigaction = onusr, .sa_flags = SA_SIGINFO }; sigaction(SIGUSR1, &a, NULL); raise(SIGUSR1); double x = 1.5; __asm__ volatile("" : "+x"(x)); return got; }
static void *ex(void *a) { (void)a; char *v[] = { "true", NULL }; execv("/bin/true", v); return NULL; }
static int execs(void) { for (int i = 0; i < 20; i++) { pid_t p = fork(); if (!p) { pthread_t t[4]; for (int k = 0; k < 4; k++) pthread_create(&t[k], NULL, ex, NULL); pause(); _exit(1); } int s, ok = 0; for (int k = 0; k < 500 && !ok; k++) { if (waitpid(p, &s, WNOHANG) == p) ok = 1; else usleep(10000); } if (!ok) { kill(p, SIGKILL); return 0; } } return 1; }
static int cfd; static void *rd(void *a) { (void)a; char b[8]; (void)!recv(cfd, b, 8, 0); struct sockaddr_un u; socklen_t l = sizeof u; (void)!recvfrom(cfd, b, 8, 0, (void *)&u, &l); return NULL; }
static void none(int s) { (void)s; }
static int closes(void) { struct sigaction a = { .sa_handler = none }; sigaction(SIGUSR2, &a, NULL); for (int i = 0; i < 200; i++) { int s[2]; if (socketpair(AF_UNIX, i & 1 ? SOCK_DGRAM : SOCK_STREAM, 0, s)) return 0; cfd = s[0]; pthread_t t; pthread_create(&t, NULL, rd, NULL); if (i % 3) usleep(500); close(s[0]); for (int k = 0; k < 20; k++) close(open("/dev/null", O_RDONLY)); pthread_kill(t, SIGUSR2); close(s[1]); usleep(200); pthread_kill(t, SIGUSR2); pthread_join(t, NULL); } return 1; }
static int manyv(void) { size_t n = 200000; char *p = mmap(NULL, n * 4096, PROT_READ, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0); size_t i = 0; for (; i < n; i += 2) if (mprotect(p + i * 4096, 4096, PROT_NONE)) break; printf("(%zu) ", i); int ok = i < n && is(ENOMEM); return munmap(p, n * 4096) == 0 && ok; }
static int ctid(void) { char *p = mmap(NULL, 8192, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0); munmap(p + 4096, 4096); long r = syscall(SYS_clone, CLONE_CHILD_SETTID | SIGCHLD, 0, 0, p + 4094, 0); if (!r) _exit(p[4094] || p[4095]); int s; return r < 0 || (wait(&s), 1); }
static int links(void) { int f = open("/tmp/ht-link/x", O_RDONLY); (void)f; int g = open("/tmp/ht-sl", O_RDONLY); return g == -1 && is(EACCES); }
static int fbmap(void) { int f = open("/dev/fb0", O_RDWR); if (f < 0) { printf("(no screen) "); return 1; } void *p = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, f, 0); if (p == MAP_FAILED) return 0; void *q = mremap(p, 4096, 256 << 20, MREMAP_MAYMOVE); void *z = mmap(NULL, 8192, PROT_READ, MAP_SHARED, f, -4096); return q == MAP_FAILED && z == MAP_FAILED; }
static int stacks(void) { int f = open("/proc/self/environ", O_RDONLY); return f >= 0; }
static const struct { const char *n; int (*f)(void); int root; } T[] = {
    { "a read-only file through O_PATH", opath, 0 }, { "a read-only file through mprotect", mprot, 0 }, { "a read-only file through fallocate", falloc, 0 }, { "signals to programs of others", sigs, 0 }, { "setting the clock", clocks, 0 }, { "limits of others, and above the own", limits, 0 }, { "times of files of others", times, 0 },
    { "moving files of others in /tmp", ren, 0 }, { "epolls that watch each other", epl, 0 }, { "sockets in folders of others", binds, 0 }, { "a terminal that signals others", pgrp, 0 }, { "huge ranges of memory", minc, 0 }, { "devices of one's own", nod, 0 }, { "sealing files of others", seal, 0 }, { "shared memory of others", shms, 0 },
    { "running what may not be run", exe, 0 }, { "looking into programs of others", procs, 0 }, { "slowing programs of others down", prio, 0 }, { "joining the group of others", grp, 0 }, { "a symlink laid out in /tmp", links, 2 }, { "the screen's memory and what is behind it", fbmap, 1 }, { "own environment stays readable", stacks, 0 },
    /* these stopped the system or wrote over its memory */
    { "messages of no length without end", empties, 0 }, { "pieces whose lengths wrap around", iovs, 0 }, { "a file number above 2^32", cloex, 0 }, { "sockets inside sockets, 5000 deep", nest, 0 }, { "one byte far out in a file", sparse, 0 }, { "registers the processor does not have", fpu, 0 }, { "four threads start a program at once", execs, 0 }, { "closing a socket somebody waits on", closes, 0 }, { "ranges of memory without end", manyv, 0 }, { "a number across the end of a page", ctid, 0 } };
int main(int c, char **v) {
    int a = c > 1 ? atoi(v[1]) : 1, e = c > 2 ? atoi(v[2]) : c > 1 ? a : (int)(sizeof T / sizeof *T), bad = 0; setvbuf(stdout, NULL, _IONBF, 0); if (geteuid()) { puts("start it as root"); return 1; } umask(022);
    int f = open(RF, O_CREAT | O_RDWR | O_TRUNC, 0644); if (write(f, "secret\n", 7) != 7) return 1; close(f); f = open("/tmp/ht-exe", O_CREAT | O_RDWR | O_TRUNC, 0710); close(f); mkdir("/tmp/ht-link", 0755); unlink("/tmp/ht-sl"); if (!fork()) { if (setuid(1001)) _exit(1); (void)!symlink(RF, "/tmp/ht-sl"); _exit(0); } wait(NULL);
    unlink("/tmp/ht-rsock"); struct sockaddr_un u = { .sun_family = AF_UNIX, .sun_path = "/tmp/ht-rsock" }; int s = socket(AF_UNIX, SOCK_STREAM, 0); bind(s, (void *)&u, sizeof u); chmod("/tmp/ht-rsock", 0600); listen(s, 5); shmr = shmget(IPC_PRIVATE, 4096, IPC_CREAT | 0600);
    if (!(rootp = fork())) { setpgid(0, 0); for (;;) pause(); } usleep(20000);
    for (int i = a; i <= e && i <= (int)(sizeof T / sizeof *T); i++) { printf("%2d %-44s ", i, T[i - 1].n); pid_t p = fork(); if (!p) { setsid(); if (T[i - 1].root != 1 && (setgid(1000) || setuid(1000))) _exit(3); errno = 0; int ok = T[i - 1].f(); puts(ok ? "ok" : "BAD"); _exit(!ok); } int st; waitpid(p, &st, 0); if (st) { bad++; if (WIFSIGNALED(st)) printf("BAD, signal %d\n", WTERMSIG(st)); } }
    kill(rootp, SIGKILL); wait(NULL); shmctl(shmr, IPC_RMID, NULL); printf(bad ? "HOLES: %d BAD\n" : "HOLES: ALL CLOSED\n", bad); return bad;
}
