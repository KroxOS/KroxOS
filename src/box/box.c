/* krox-box: freezes an app or limits what it may take. The work is done by the kernel; this only tells it.
     krox-box PID... [freeze|thaw] [mem=MB|off] [cpu=PERCENT|off] [net=on|off]
     krox-box show PID
     krox-box run [mem=..] [cpu=..] [net=off] PROGRAM [ARGS]
     krox-box ghost PROGRAM [ARGS]   it reads everything, and all it writes is gone when it ends
     krox-box prove           measures whether each limit really holds
   PID stands for the process and everything it started. cpu is a share of the whole processor. */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <ctype.h>
#include <dlfcn.h>
#include <errno.h>
#include <linux/bpf.h>
#include <grp.h>
#include <poll.h>
#include <pwd.h>
#include <sched.h>
#include <signal.h>
#include <stdarg.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <sys/xattr.h>
#include <time.h>
#include "../common/box.h"
#include "../common/tr.h"
#define N 4096
static int pids[N], np; static bool quiet_;
typedef struct { int frozen, cpu, net; long long mem; } Want;      /* -1: leave it; mem and cpu 0: no limit */
static const char *err_ = "";
static int fail(const char *w) { if (!*err_) err_ = w; return 1; }
static const char *vital[] = { "Xorg", "krox-wm", "krox-bar", "krox-comp", "krox-guard", "krox-gate", "krox-session", "krox-desk", "krox-x", "xinit", "startx", "init", "systemd" };
static bool stat_of(int pid, char *comm, int *ppid) { char p[64], b[512]; snprintf(p, sizeof p, "/proc/%d/stat", pid); if (box_get(p, b, sizeof b) <= 0) return false; char *o = strchr(b, '('), *c = strrchr(b, ')'); if (!o || !c) return false; *c = 0; if (comm) snprintf(comm, 32, "%s", o + 1); if (ppid) sscanf(c + 2, "%*c %d", ppid); return true; }
static bool is_vital(int pid) { char c[32]; if (pid <= 1 || !stat_of(pid, c, NULL)) return pid <= 1; for (size_t i = 0; i < sizeof vital / sizeof *vital; i++) if (!strncmp(c, vital[i], 15)) return true; return false; }
static bool in(int pid) { for (int i = 0; i < np; i++) if (pids[i] == pid) return true; return false; }
/* adds what the chosen ones started */
static void grow(void) {
    for (bool more = true; more;) { more = false; DIR *d = opendir("/proc"); struct dirent *e; while (d && (e = readdir(d))) { int pid = atoi(e->d_name), pp = 0; if (pid <= 1 || in(pid) || np >= N || !stat_of(pid, NULL, &pp) || !in(pp) || is_vital(pid) || pid == getpid()) continue; pids[np++] = pid; more = true; } if (d) closedir(d); }
}
static long long mem_used(int pid) { char p[64], b[4096]; snprintf(p, sizeof p, "/proc/%d/smaps_rollup", pid); if (box_get(p, b, sizeof b) <= 0) return 0; long long v = 0; char *s = strstr(b, "\nPrivate_Dirty:"); if (s) v = atoll(s + 15); return v * 1024; }
static void ms(int n) { struct timespec t = { n / 1000, n % 1000 * 1000000l }; nanosleep(&t, NULL); }
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static long long value(const char *text, const char *k) { size_t n = strlen(k); for (const char *l = text; l && *l; l = strchr(l, '\n'), l = l ? l + 1 : l) if (!strncmp(l, k, n) && l[n] == ' ') return atoll(l + n + 1); return -1; }
/* The windows show who is frozen: the window manager looks again when this changes. */
static void tell(void) {
    if (!getenv("DISPLAY")) return; void *h = dlopen("libX11.so.6", RTLD_NOW); if (!h) return;
    void *(*od)(const char *) = (void *(*)(const char *))dlsym(h, "XOpenDisplay"); unsigned long (*rw)(void *) = (unsigned long (*)(void *))dlsym(h, "XDefaultRootWindow"), (*ia)(void *, const char *, int) = (unsigned long (*)(void *, const char *, int))dlsym(h, "XInternAtom");
    int (*cp)(void *, unsigned long, unsigned long, unsigned long, int, int, const unsigned char *, int) = (int (*)(void *, unsigned long, unsigned long, unsigned long, int, int, const unsigned char *, int))dlsym(h, "XChangeProperty"), (*cl)(void *) = (int (*)(void *))dlsym(h, "XCloseDisplay");
    if (!od || !rw || !ia || !cp || !cl) return; void *d = od(NULL); if (!d) return; long v = (long)getpid(); cp(d, rw(d), ia(d, "_KROX_BOX", 0), 6 /* CARDINAL */, 32, 0, (unsigned char *)&v, 1); cl(d);
}

/* Ends all of it at once, frozen or not, also what it starts meanwhile. The guard is told first, so that nothing is brought back. */
static int end_all(void) {
    int f = guard_dial(); for (int i = 0; i < np && f >= 0; i++) { char m[40]; snprintf(m, sizeof m, "reap %d\n", pids[i]); if (send(f, m, strlen(m), MSG_NOSIGNAL) < 0) break; } if (f >= 0) { char z[8]; struct pollfd q = { f, POLLIN, 0 }; if (send(f, "heard?\n", 7, MSG_NOSIGNAL) == 7 && poll(&q, 1, 200) > 0 && recv(f, z, sizeof z, 0) < 0) {} close(f); } double t = now();
    if (!box_krox()) { char d[1100], p[1200], b[65536]; if (box_dir(pids[0], d, sizeof d) && box_is_app(d)) { snprintf(p, sizeof p, "%s/cgroup.procs", d); bool alone = true; box_get(p, b, sizeof b); for (char *l = strtok(b, "\n"); l; l = strtok(NULL, "\n")) alone &= in(atoi(l)); snprintf(p, sizeof p, "%s/cgroup.kill", d); if (alone) box_put(p, "1"); } }
    for (int round = 0; round < 60; round++) { int left = 0; for (int i = 0; i < np; i++) { char st[600], q[64]; snprintf(q, sizeof q, "/proc/%d/stat", pids[i]); if (!kill(pids[i], SIGKILL) && box_get(q, st, sizeof st) > 0 && !strstr(st, ") Z")) left++; } if (!left) { printf(T("ended %d processes in %.0f ms\n"), np, (now() - t) * 1000); tell(); return 0; } ms(5); grow(); }
    fprintf(stderr, "krox-box: %s\n", T("the kernel did not end all of it")); return 1;
}

/* ================= our kernel ================= */
static int krox_apply(Want *w) {
    char p[64], b[512], t[256]; int lead = 0; for (int i = 0; i < np && !lead; i++) { snprintf(p, sizeof p, "/proc/%d/krox", pids[i]); if (box_get(p, b, sizeof b) > 0 && value(b, "box") > 0) lead = pids[i]; } if (!lead) lead = pids[0];
    int k = 0; t[0] = 0; if (w->cpu >= 0) k += snprintf(t + k, sizeof t - (size_t)k, "cpu_quota_percent %d\n", w->cpu); if (w->net >= 0) k += snprintf(t + k, sizeof t - (size_t)k, "network_allowed %d\n", w->net); if (w->frozen >= 0) k += snprintf(t + k, sizeof t - (size_t)k, "frozen %d\n", w->frozen);
    /* first all of them into one box, then the limits, the memory first: it can be refused */
    snprintf(p, sizeof p, "/proc/%d/krox", lead); if (box_get(p, b, sizeof b) > 0 && value(b, "box") == 0 && box_put(p, "network_allowed 1\n")) return fail(errno == EPERM || errno == EACCES ? "this app is not yours, or you are in a box yourself" : errno == ENOMEM ? "no memory for the table" : "the kernel refused");
    char j[32]; snprintf(j, sizeof j, "join %d\n", lead); for (int i = 0; i < np; i++) if (pids[i] != lead) { snprintf(p, sizeof p, "/proc/%d/krox", pids[i]); if (box_put(p, j) && errno != ENOENT && errno != ESRCH && errno != EINVAL) return fail("one part of the app is not yours"); }
    snprintf(p, sizeof p, "/proc/%d/krox", lead); if (w->mem >= 0) { char m[64]; snprintf(m, sizeof m, "max_memory_bytes %lld\n", w->mem); if (box_put(p, m)) return fail(errno == EBUSY ? "it already uses more memory than that" : "that memory limit is too small"); }
    if (k && box_put(p, t)) return fail(errno == EDEADLK ? "it cannot freeze itself" : "the kernel refused"); return 0;
}

/* ================= Linux ================= */
static int put_in(const char *d, const char *f, const char *s) { char p[1300]; snprintf(p, sizeof p, "%s/%s", d, f); return box_put(p, s); }
static ssize_t get_in(const char *d, const char *f, char *b, size_t n) { char p[1300]; snprintf(p, sizeof p, "%s/%s", d, f); return box_get(p, b, n); }
/* root, once at the start of the session: the session gets a part for itself, which goes first, and room for one part for each app */
static int session(int pid, uid_t uid) {
    char d[1100], b[65536]; if (!box_dir(pid, d, sizeof d)) return 1; if (!strcmp(strrchr(d, '/'), "/main")) return 0; if (!strstr(d, "/session-")) return 1;
    for (char *s = d + strlen(CG); (s = strchr(s, '/')); s++) { *s = 0; put_in(d, "cgroup.subtree_control", "+cpu +memory"); *s = '/'; }
    char m[1200]; snprintf(m, sizeof m, "%s/main", d); if (mkdir(m, 0755) && errno != EEXIST) return 1;
    for (int k = 0; k < 20; k++) { if (get_in(d, "cgroup.procs", b, sizeof b) <= 0) break; for (char *l = strtok(b, "\n"); l; l = strtok(NULL, "\n")) put_in(m, "cgroup.procs", l); }
    if (put_in(d, "cgroup.subtree_control", "+cpu +memory")) return 1; put_in(m, "cpu.weight", "10000");
    const char *own[] = { d, m }; for (int i = 0; i < 2; i++) { if (chown(own[i], uid, (gid_t)-1)) {} static const char *f[] = { "cgroup.procs", "cgroup.threads", "cgroup.subtree_control" }; for (int k = 0; k < 3; k++) { char p[1300]; snprintf(p, sizeof p, "%s/%s", own[i], f[k]); if (chown(p, uid, (gid_t)-1)) {} } }
    return 0;
}
static long bpf_(int c, union bpf_attr *a) { return syscall(SYS_bpf, c, a, sizeof *a); }
#define I(c, d, s, o, i) ((struct bpf_insn){ .code = (c), .dst_reg = (d), .src_reg = (s), .off = (o), .imm = (i) })
#define LOAD(d, s, o) I(BPF_LDX | BPF_W | BPF_MEM, d, s, o, 0)
#define SET(d, v) I(BPF_ALU64 | BPF_MOV | BPF_K, d, 0, 0, v)
#define OUT I(BPF_JMP | BPF_EXIT, 0, 0, 0, 0)
/* root: filters on the cgroup. Only what stays inside this machine passes. */
static int net_filter(const char *d, bool on) {
    static const struct bpf_insn pkt[] = { LOAD(2, 1, 40 /* ifindex */), SET(0, 1), I(BPF_JMP | BPF_JEQ | BPF_K, 2, 0, 1, 1), SET(0, 0), OUT },
        v4[] = { LOAD(2, 1, 4 /* user_ip4 */), I(BPF_ALU64 | BPF_AND | BPF_K, 2, 0, 0, 255), SET(0, 1), I(BPF_JMP | BPF_JEQ | BPF_K, 2, 0, 1, 127), SET(0, 0), OUT },
        v6[] = { LOAD(2, 1, 8), LOAD(3, 1, 12), LOAD(4, 1, 16), I(BPF_ALU64 | BPF_OR | BPF_X, 2, 3, 0, 0), I(BPF_ALU64 | BPF_OR | BPF_X, 2, 4, 0, 0), SET(0, 1), I(BPF_JMP | BPF_JEQ | BPF_K, 2, 0, 1, 0), SET(0, 0), OUT };
    static const struct { const struct bpf_insn *i; unsigned n; int type, at; } p[] = {
        { v4, sizeof v4 / 8, BPF_PROG_TYPE_CGROUP_SOCK_ADDR, BPF_CGROUP_INET4_CONNECT }, { v6, sizeof v6 / 8, BPF_PROG_TYPE_CGROUP_SOCK_ADDR, BPF_CGROUP_INET6_CONNECT }, { v4, sizeof v4 / 8, BPF_PROG_TYPE_CGROUP_SOCK_ADDR, BPF_CGROUP_UDP4_SENDMSG }, { v6, sizeof v6 / 8, BPF_PROG_TYPE_CGROUP_SOCK_ADDR, BPF_CGROUP_UDP6_SENDMSG },
        { pkt, sizeof pkt / 8, BPF_PROG_TYPE_CGROUP_SKB, BPF_CGROUP_INET_EGRESS }, { pkt, sizeof pkt / 8, BPF_PROG_TYPE_CGROUP_SKB, BPF_CGROUP_INET_INGRESS } };
    int g = open(d, O_RDONLY | O_DIRECTORY | O_CLOEXEC); if (g < 0) return 1;
    for (size_t k = 0; k < sizeof p / sizeof *p; k++) {
        union bpf_attr a; memset(&a, 0, sizeof a); if (!on) { a.target_fd = (unsigned)g; a.attach_type = (unsigned)p[k].at; bpf_(BPF_PROG_DETACH, &a); continue; }
        a.prog_type = (unsigned)p[k].type; a.insns = (unsigned long)p[k].i; a.insn_cnt = p[k].n; a.license = (unsigned long)"GPL"; a.expected_attach_type = (unsigned)p[k].at; int f = (int)bpf_(BPF_PROG_LOAD, &a); if (f < 0) { perror("krox-box: filter"); return 1; }
        memset(&a, 0, sizeof a); a.target_fd = (unsigned)g; a.attach_bpf_fd = (unsigned)f; a.attach_type = (unsigned)p[k].at; if (bpf_(BPF_PROG_ATTACH, &a)) { perror("krox-box: filter"); return 1; } close(f);
    }
    if (on) setxattr(d, "user.krox.net", "0", 1, 0); else removexattr(d, "user.krox.net"); close(g); return 0;
}
static int as_root(const char *a, const char *b, const char *c) { pid_t p = fork(); if (!p) { char me[512]; ssize_t n = readlink("/proc/self/exe", me, sizeof me - 1); me[n > 0 ? n : 0] = 0; execlp("sudo", "sudo", "-n", me, a, b, c, (char *)NULL); _exit(127); } int st = 1; waitpid(p, &st, 0); return st; }
/* The cgroup of the chosen processes; one is made if they share theirs with others. */
static bool linux_home(char *d, size_t n) {
    char b[65536]; if (!box_dir(pids[0], d, n)) { fail("that process is gone"); return false; }
    if (box_is_app(d)) { bool alone = true; get_in(d, "cgroup.procs", b, sizeof b); for (char *l = strtok(b, "\n"); l; l = strtok(NULL, "\n")) alone &= in(atoi(l)); if (alone) return true; } else if (strcmp(strrchr(d, '/'), "/main")) { fail("this session has no app groups"); return false; }
    *strrchr(d, '/') = 0; size_t k = strlen(d); snprintf(d + k, n - k, "/app-%d-%d", pids[0], (int)getpid()); if (mkdir(d, 0755)) { fail("no group could be made"); return false; }
    /* memory that was taken before stays with the old group: it is remembered and counted with the limit */
    long long base = 0; for (int i = 0; i < np; i++) base += mem_used(pids[i]); char t[32]; snprintf(t, sizeof t, "%lld", base); setxattr(d, "user.krox.base", t, strlen(t), 0); return true;
}
static long long base_of(const char *d) { char t[32] = ""; ssize_t n = getxattr(d, "user.krox.base", t, sizeof t - 1); if (n <= 0) return 0; t[n] = 0; return atoll(t); }
static int linux_apply(Want *w) {
    char d[1200], b[4096], t[64]; if (!linux_home(d, sizeof d)) return 1; for (int i = 0; i < np; i++) { snprintf(t, sizeof t, "%d", pids[i]); if (put_in(d, "cgroup.procs", t) && errno != ESRCH) return fail("one part of the app is not yours"); }
    if (w->mem >= 0) { long long used = get_in(d, "memory.current", b, sizeof b) > 0 ? atoll(b) : 0, base = base_of(d), file = 0; if (get_in(d, "memory.stat", b, sizeof b) > 0) file = value(b, "file") - value(b, "shmem"); if (w->mem && w->mem < used - file + base) return fail("it already uses more memory than that"); if (w->mem && w->mem < 1 << 20) return fail("that memory limit is too small");
        if (w->mem) snprintf(t, sizeof t, "%lld", w->mem - base); else strcpy(t, "max"); put_in(d, "memory.swap.max", w->mem ? "0" : "max"); if (put_in(d, "memory.max", t)) return fail("the kernel refused"); }
    if (w->cpu >= 0) { if (w->cpu && w->cpu < 100) snprintf(t, sizeof t, "%ld 100000", w->cpu * 1000 * sysconf(_SC_NPROCESSORS_ONLN)); else strcpy(t, "max 100000"); if (put_in(d, "cpu.max", t)) return fail("the kernel refused"); }
    if (w->net >= 0 && as_root("filter", d, w->net ? "off" : "on")) return fail("the network filter did not load");
    if (w->frozen >= 0) { if (put_in(d, "cgroup.freeze", w->frozen ? "1" : "0")) return fail("the kernel refused"); for (int i = 0; i < 200; i++) { if (get_in(d, "cgroup.events", b, sizeof b) > 0 && value(b, "frozen") == w->frozen) return 0; ms(5); } return fail("the kernel did not get all of it to stop"); }
    return 0;
}
static int linux_show(int pid, char *o, size_t m) {
    char d[1100], b[8192], net[4]; if (!box_dir(pid, d, sizeof d)) return 1; bool app = box_is_app(d); long long v[9] = { 0 }; int n = 0;
    if (app) { get_in(d, "cgroup.procs", b, sizeof b); for (char *s = b; (s = strchr(s, '\n')); s++) n++; get_in(d, "cgroup.freeze", b, sizeof b); v[0] = atoi(b); long long base = base_of(d); if (get_in(d, "memory.max", b, sizeof b) > 0 && isdigit((unsigned char)*b)) v[1] = atoll(b) + base; get_in(d, "memory.current", b, sizeof b); v[2] = atoll(b) + base; get_in(d, "memory.peak", b, sizeof b); v[3] = atoll(b) + base; get_in(d, "memory.events", b, sizeof b); v[4] = value(b, "oom_kill"); long q = 0, per = 100000; if (get_in(d, "cpu.max", b, sizeof b) > 0 && sscanf(b, "%ld %ld", &q, &per) == 2 && per) v[5] = q * 100 / per / sysconf(_SC_NPROCESSORS_ONLN); get_in(d, "cpu.stat", b, sizeof b); v[6] = value(b, "usage_usec") / 1000; v[7] = value(b, "nr_throttled"); v[8] = getxattr(d, "user.krox.net", net, sizeof net) > 0; }
    snprintf(o, m, "box %s\nprocesses %d\nfrozen %lld\nmax_memory_bytes %lld\nmemory_bytes %lld\nmemory_peak_bytes %lld\nmemory_kills %lld\ncpu_quota_percent %lld\ncpu_ms %lld\ncpu_waits %lld\nnetwork_allowed %d\nghost %d\n", app ? strrchr(d, '/') + 5 : "0", n, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], !v[8], app && getxattr(d, "user.krox.ghost", net, sizeof net) > 0); return 0;
}

static int show(int pid, char *o, size_t m) { char p[64]; snprintf(p, sizeof p, "/proc/%d/krox", pid); return box_krox() ? box_get(p, o, m) <= 0 : linux_show(pid, o, m); }
static int apply(Want *w) { err_ = ""; int r = box_krox() ? krox_apply(w) : linux_apply(w); if (r && !quiet_) fprintf(stderr, "krox-box: %s\n", T(err_)); tell(); return r; }
static int apply1(int pid, Want w) { np = 0; pids[np++] = pid; grow(); return apply(&w); }

/* ================= ghost ================= */
/* Linux, root: a private view of the whole system with a layer in memory on top. It belongs to this process and its children
   alone, so it disappears with the last of them; there is nothing to clean up. */
static int over(const char *low, const char *tmp, const char *name, const char *to) { char u[300], w[300], o[1000]; snprintf(u, sizeof u, "%s/%s.up", tmp, name); snprintf(w, sizeof w, "%s/%s.work", tmp, name); struct stat s; if (stat(low, &s) || mkdir(u, s.st_mode & 07777) || mkdir(w, 0700) || chown(u, s.st_uid, s.st_gid)) return -1; snprintf(o, sizeof o, "lowerdir=%s,upperdir=%s,workdir=%s", low, u, w); return mount("krox-ghost", to, "overlay", 0, o); }
static bool own_mount(const char *p) { struct stat a, b; char u[300]; snprintf(u, sizeof u, "%s/..", p); return !stat(p, &a) && !stat(u, &b) && a.st_dev != b.st_dev; }
static int ghost_root(uid_t uid, const char *cwd, char **cmd) {
    static const char T_[] = "/run/krox-ghost"; mkdir(T_, 0700); if (unshare(CLONE_NEWNS) || mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL) || mount("krox-ghost", T_, "tmpfs", MS_NOSUID, "size=60%,mode=755")) { perror("krox-box: ghost"); return 1; } char r[300], a[400]; snprintf(r, sizeof r, "%s/root", T_); mkdir(r, 0755);
    if (over("/", T_, "sys", r)) { perror("krox-box: ghost layer"); return 1; } if (own_mount("/home")) { snprintf(a, sizeof a, "%s/home", r); if (over("/home", T_, "home", a)) { perror("krox-box: ghost layer of /home"); return 1; } } if (own_mount("/tmp")) { snprintf(a, sizeof a, "%s/tmp", r); if (over("/tmp", T_, "tmp", a)) { perror("krox-box: ghost layer of /tmp"); return 1; } }
    static const char *real[] = { "/proc", "/sys", "/dev", "/run", "/tmp/.X11-unix" }; for (int i = 0; i < 5; i++) { snprintf(a, sizeof a, "%s%s", r, real[i]); if (mount(real[i], a, NULL, MS_BIND | MS_REC, NULL)) { perror(real[i]); return 1; } } snprintf(a, sizeof a, "%s/dev/shm", r); mount("krox-ghost", a, "tmpfs", MS_NOSUID | MS_NODEV, "mode=1777");
    if (chdir(r) || syscall(SYS_pivot_root, ".", ".") || umount2(".", MNT_DETACH)) { perror("krox-box: ghost root"); return 1; } struct passwd *p = getpwuid(uid); if (!p || initgroups(p->pw_name, p->pw_gid) || setresgid(p->pw_gid, p->pw_gid, p->pw_gid) || setresuid(uid, uid, uid)) { perror("krox-box: ghost user"); return 1; } setenv("HOME", p->pw_dir, 1); setenv("USER", p->pw_name, 1); setenv("LOGNAME", p->pw_name, 1); if (chdir(cwd) && chdir(p->pw_dir)) {} guard_later(); execvp(cmd[0], cmd); perror(cmd[0]); return 127;
}
/* A browser that runs already would open the page in its own, real window: in the layer it is not running. */
static void ghost_env(void) { setenv("KROX_GHOST", "1", 1); setenv("GSETTINGS_BACKEND", "memory", 1); setenv("DBUS_SESSION_BUS_ADDRESS", "disabled:", 1); }
static void ghost_locks(void) { const char *h = getenv("HOME"); static const char *l[] = { "Lock", "Socket", "Cookie" }; for (int i = 0; h && i < 3; i++) { char p[600]; snprintf(p, sizeof p, "%s/.config/BraveSoftware/Brave-Browser/Singleton%s", h, l[i]); unlink(p); } }
static int ghost(char **cmd) {
    char cwd[1000]; if (!getcwd(cwd, sizeof cwd)) strcpy(cwd, "/"); ghost_env();
    if (box_krox()) { int p[2]; if (pipe(p)) return 1; pid_t c = fork(); if (!c) { char z; close(p[1]); if (read(p[0], &z, 1) != 1) _exit(1); close(p[0]); ghost_locks(); execvp(cmd[0], cmd); perror(cmd[0]); _exit(127); } close(p[0]); char f[64]; snprintf(f, sizeof f, "/proc/%d/krox", (int)c); if (box_put(f, "ghost 1\n")) { perror("krox-box: ghost"); close(p[1]); waitpid(c, NULL, 0); return 1; } if (write(p[1], "x", 1) != 1) return 1; close(p[1]); signal(SIGINT, SIG_IGN); int st; while (waitpid(c, &st, 0) < 0 && errno == EINTR) {} return WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st); }
    unsetenv("KROX_LOCK"); char nm[40]; guard_name(cmd[0], nm, sizeof nm); if (!box_helper(nm)) { box_group(); guard_app_(cmd[0], false, true); } char d[1100]; if (box_dir(getpid(), d, sizeof d) && box_is_app(d)) setxattr(d, "user.krox.ghost", "1", 1, 0); char me[512], u[20], *a[300]; ssize_t n = readlink("/proc/self/exe", me, sizeof me - 1); me[n > 0 ? n : 0] = 0; snprintf(u, sizeof u, "%d", (int)getuid()); int k = 0; a[k++] = "sudo"; a[k++] = "-n"; a[k++] = "-E"; a[k++] = me; a[k++] = "ghost-root"; a[k++] = u; a[k++] = cwd; for (int i = 0; cmd[i] && k < 299; i++) a[k++] = cmd[i]; a[k] = NULL; execvp("sudo", a); perror("krox-box: sudo"); return 1;
}

/* ================= does it hold? ================= */
static int bad; static void line(bool ok, const char *w, const char *f, ...) __attribute__((format(printf, 3, 4)));
static void line(bool ok, const char *w, const char *f, ...) { char t[256]; va_list a; va_start(a, f); vsnprintf(t, sizeof t, f, a); va_end(a); const char *x = T(w); int n = 0; for (const char *c = x; *c; c++) n += (*c & 0xc0) != 0x80; printf("  %s  %s%*s %s\n", ok ? "\033[1;32mOK\033[0m" : "\033[1;31mNO\033[0m", x, n < 30 ? 30 - n : 0, "", t); fflush(stdout); bad += !ok; }
static double cpu_of(int pid) { char p[64], b[512]; snprintf(p, sizeof p, "/proc/%d/stat", pid); if (box_get(p, b, sizeof b) <= 0) return 0; char *c = strrchr(b, ')'); unsigned long u = 0, s = 0; if (c) sscanf(c + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lu %lu", &u, &s); return (double)(u + s) / (double)sysconf(_SC_CLK_TCK); }
static pid_t child(void (*f)(volatile long *), volatile long *m) { pid_t p = fork(); if (!p) { if (!box_krox()) { box_group(); guard_app("krox-term", false); } f(m); _exit(0); } ms(200); return p; }
static void spin(volatile long *m) { for (;;) ++*m; }
static void spin2(volatile long *m) { if (!fork()) for (;;) ++m[1]; for (;;) ++*m; }
static void eat(volatile long *m) { while (!m[1]) ms(20); for (;;) { char *b = mmap(NULL, 1 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); if (b == MAP_FAILED) { m[2] = errno; for (;;) pause(); } memset(b, 1, 1 << 20); ++*m; if (*m > 300) for (;;) pause(); } }
static int ask(void) { /* a question to the name server: 0 there was an answer, else errno */
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(53) }; char b[1024], *n; box_get("/etc/resolv.conf", b, sizeof b); n = strstr(b, "nameserver "); if (n && strstr(n, "127.0.0.53")) { box_get("/run/systemd/resolve/resolv.conf", b, sizeof b); n = strstr(b, "nameserver "); } if (n) { n += 11; n[strcspn(n, "\n ")] = 0; } if (!n || !inet_aton(n, &a.sin_addr)) return EDESTADDRREQ;
    static const unsigned char q[] = { 0, 7, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 7, 'e', 'x', 'a', 'm', 'p', 'l', 'e', 3, 'c', 'o', 'm', 0, 0, 1, 0, 1 }; int s = socket(AF_INET, SOCK_DGRAM, 0), r = ETIMEDOUT; for (int i = 0; i < 3 && r == ETIMEDOUT; i++) { if (sendto(s, q, sizeof q, 0, (struct sockaddr *)&a, sizeof a) < 0) { r = errno; break; } struct pollfd f = { s, POLLIN, 0 }; if (poll(&f, 1, 2000) == 1) r = recv(s, b, sizeof b, 0) > 0 ? 0 : errno; } close(s); return r;
}
static int inside(void) { struct sockaddr_in a = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) }; socklen_t l = sizeof a; int s = socket(AF_INET, SOCK_STREAM, 0), c = socket(AF_INET, SOCK_STREAM, 0); int r = bind(s, (struct sockaddr *)&a, l) || listen(s, 1) || getsockname(s, (struct sockaddr *)&a, &l) || connect(c, (struct sockaddr *)&a, l) ? errno : 0; close(s); close(c); return r; }
static void net(volatile long *m) { m[0] = ask() + 1; while (!m[1]) ms(20); m[2] = ask() + 1; m[3] = inside() + 1; for (;;) pause(); }
/* Reads, changes, deletes and makes files, and says how it went from inside. */
static char gdir[600]; static int gcheck(void) { char p[800], b[100]; int bad_ = 0; snprintf(p, sizeof p, "%s/old", gdir); if (box_get(p, b, sizeof b) <= 0 || strcmp(b, "before")) bad_ |= 1; if (box_put(p, "AFTER!")) bad_ |= 2; box_get(p, b, sizeof b); if (strcmp(b, "AFTER!")) bad_ |= 4; snprintf(p, sizeof p, "%s/gone", gdir); if (unlink(p) || !access(p, F_OK)) bad_ |= 8; snprintf(p, sizeof p, "%s/new", gdir); int f = open(p, O_CREAT | O_WRONLY, 0600); if (f < 0 || write(f, "x", 1) != 1) bad_ |= 16; close(f); snprintf(p, sizeof p, "%s/dir", gdir); if (rmdir(p)) bad_ |= 32; int n = 0; DIR *q = opendir(gdir); struct dirent *e; while (q && (e = readdir(q))) n += e->d_name[0] != '.'; if (n != 2) bad_ |= 64; return bad_; }
static void until(volatile long *v, double t) { double e = now() + t; while (!*v && now() < e) ms(20); }
static int prove(void) {
    volatile long *m = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0); Want no = { -1, -1, -1, -1 }, w; long c = sysconf(_SC_NPROCESSORS_ONLN); char b[4096]; struct utsname u; uname(&u); quiet_ = false; printf("%s %s\n", u.sysname, u.release);
    printf("%s\n", T("Freezing")); pid_t p = child(spin, m); long a = *m; ms(1000); long r1 = *m - a; w = no; w.frozen = 1; int e = apply1(p, w); ms(50); a = *m; double t = cpu_of(p); ms(2000); long r2 = *m - a; t = cpu_of(p) - t; line(!e && r1 > 1000 && !r2, "counts while frozen", T("%ld in one second before, %ld in two seconds frozen"), r1, r2); line(t < .011, "processor time while frozen", "%.2f s", t);
    w.frozen = 0; e = apply1(p, w); a = *m; ms(1000); line(!e && *m - a > r1 / 10, "goes on after thawing", "+%ld", *m - a); w.frozen = 1; apply1(p, w); kill(p, SIGKILL); int st = 0; double k = now(); while (waitpid(p, &st, WNOHANG) == 0 && now() - k < 3) ms(10); line(WIFSIGNALED(st), "can be ended while frozen", "%.0f ms", (now() - k) * 1000);
    printf("%s\n", T("Processor share")); static const int q[] = { 10, 25, 50 }; for (int i = 0; i < 3; i++) { p = child(spin2, m); w = no; w.cpu = q[i]; e = apply1(p, w); ms(300); np = 0; pids[np++] = p; grow(); double x = 0, z = now(); for (int j = 0; j < np; j++) x -= cpu_of(pids[j]); ms(4000); for (int j = 0; j < np; j++) x += cpu_of(pids[j]); x = x * 100 / (now() - z) / (double)c; char n[64]; snprintf(n, sizeof n, T("limit %d%%, two processes"), q[i]); double top = q[i] * (double)c > 200 ? 200. / (double)c : q[i]; line(!e && x <= q[i] * 1.15 + 1 && x >= top * .6, n, T("took %.1f%%"), x); for (int j = 0; j < np; j++) kill(pids[j], SIGKILL); waitpid(p, NULL, 0); ms(100); }
    printf("%s\n", T("Memory")); m[0] = m[1] = m[2] = 0; p = child(eat, m); w = no; w.mem = 64ll << 20; e = apply1(p, w); show(p, b, sizeof b); m[1] = 1; st = 0; k = now(); while (now() - k < 20 && !m[2] && *m <= 300 && waitpid(p, &st, WNOHANG) == 0) ms(20); long got = *m; line(!e && got >= 40 && got <= 64, "limit 64 MB", st ? T("got %ld MB, then the kernel ended it") : T("got %ld MB, then the kernel said: %s"), got, strerror((int)m[2])); if (!st) { kill(p, SIGKILL); waitpid(p, NULL, 0); } ms(300);
    m[0] = m[1] = m[2] = 0; p = child(eat, m); m[1] = 1; k = now(); while (now() - k < 20 && !m[2] && *m <= 300 && waitpid(p, &st, WNOHANG) == 0) ms(20); line(*m > 300, "the same without a limit", T("got %ld MB"), *m); kill(p, SIGKILL); waitpid(p, NULL, 0);
    printf("%s\n", T("Network")); m[0] = m[1] = m[2] = m[3] = 0; p = child(net, m); until(&m[0], 8); if (m[0] != 1) printf("  --  %s\n", T("no internet here, so only the refusal can be shown")); else line(true, "before: the name server", "%s", T("answered")); w = no; w.net = 0; e = apply1(p, w); m[1] = 1; until(&m[3], 12); line(!e && m[2] > 1 && m[2] - 1 != ETIMEDOUT, "with the network off", "%s", strerror((int)m[2] - 1)); line(m[3] == 1, "inside this machine", "%s", T(m[3] == 1 ? "still works" : "does not work")); kill(p, SIGKILL); waitpid(p, NULL, 0); line(!ask() || m[0] != 1, "other apps", "%s", T("still online"));
    printf("%s\n", T("Ghost")); const char *h = getenv("HOME"); snprintf(gdir, sizeof gdir, "%s/.krox-prove-%d", h ? h : "/tmp", (int)getpid()); char f[4][800], z[100]; mkdir(gdir, 0700); static const char *nm[] = { "old", "gone", "new", "dir" }; for (int i = 0; i < 4; i++) snprintf(f[i], sizeof f[i], "%s/%s", gdir, nm[i]); for (int i = 0; i < 2; i++) { int q_ = open(f[i], O_CREAT | O_WRONLY | O_TRUNC, 0600); if (write(q_, "before", 6) < 0) {} close(q_); } mkdir(f[3], 0700);
    pid_t gp = fork(); if (!gp) { char me[512]; ssize_t n = readlink("/proc/self/exe", me, sizeof me - 1); me[n > 0 ? n : 0] = 0; char *a_[] = { me, "ghost-check", gdir, NULL }; _exit(ghost(a_)); } waitpid(gp, &st, 0); line(WIFEXITED(st) && !WEXITSTATUS(st), "inside: reads, changes, deletes", "%s (%d)", T(WEXITSTATUS(st) ? "does not work" : "all of it worked"), WEXITSTATUS(st));
    box_get(f[0], z, sizeof z); line(!strcmp(z, "before") && !access(f[1], F_OK) && access(f[2], F_OK) && !access(f[3], F_OK), "outside, after it closed", "%s", T("nothing changed, nothing was left")); for (int i = 0; i < 3; i++) unlink(f[i]); rmdir(f[3]); rmdir(gdir);
    printf(bad ? T("%d of the checks failed.\n") : T("All of it holds.\n"), bad); return bad != 0;
}

static bool word(const char *a, Want *w) {
    char *e; if (!strcmp(a, "freeze")) w->frozen = 1; else if (!strcmp(a, "thaw")) w->frozen = 0; else if (!strcmp(a, "net=off")) w->net = 0; else if (!strcmp(a, "net=on")) w->net = 1; else if (!strcmp(a, "mem=off")) w->mem = 0; else if (!strcmp(a, "cpu=off")) w->cpu = 0;
    else if (!strncmp(a, "mem=", 4)) { long long v = strtoll(a + 4, &e, 10); if (v < 1 || v > 1 << 22 || (*e && strcasecmp(e, "m") && strcasecmp(e, "mb"))) return false; w->mem = v << 20; } else if (!strncmp(a, "cpu=", 4)) { long v = strtol(a + 4, &e, 10); if (v < 1 || v > 100 || (*e && strcmp(e, "%"))) return false; w->cpu = (int)v; } else return false; return true;
}
static int usage(void) { fprintf(stderr, "krox-box PID... [freeze|thaw] [mem=MB|off] [cpu=PERCENT|off] [net=on|off]\nkrox-box show PID\nkrox-box run [mem=MB] [cpu=PERCENT] [net=off] PROGRAM [ARGS]\nkrox-box ghost PROGRAM [ARGS]\nkrox-box prove\n"); return 2; }
int main(int argc, char **argv) {
    Want w = { -1, -1, -1, -1 }; if (argc < 2) return usage();
    if (!strcmp(argv[1], "session")) { if (box_krox()) return 0; if (geteuid()) { char t[32]; snprintf(t, sizeof t, "%d", (int)getppid()); return as_root("session", t, NULL) != 0; } const char *u = getenv("SUDO_UID"); return argc < 3 || !u ? 2 : session(atoi(argv[2]), (uid_t)atoi(u)); }
    if (!strcmp(argv[1], "filter") && argc == 4) { const char *u = getenv("SUDO_UID"); struct stat s; char r[4096]; if (geteuid() || !u || !realpath(argv[2], r) || strncmp(r, CG "/", strlen(CG) + 1) || !box_is_app(r) || stat(r, &s) || s.st_uid != (uid_t)atoi(u)) return 1; return net_filter(r, !strcmp(argv[3], "on")); }
    if (!strcmp(argv[1], "prove")) return prove();
    if (!strcmp(argv[1], "ghost-root")) { const char *u = getenv("SUDO_UID"); return geteuid() || !u || argc < 5 || atoi(u) != atoi(argv[2]) ? 1 : ghost_root((uid_t)atoi(argv[2]), argv[3], argv + 4); }
    if (!strcmp(argv[1], "ghost-check")) { snprintf(gdir, sizeof gdir, "%s", argv[2]); return gcheck(); }
    if (!strcmp(argv[1], "ghost")) return argc < 3 ? usage() : ghost(argv + 2);
    if (!strcmp(argv[1], "show")) { char b[4096]; if (argc != 3 || show(atoi(argv[2]), b, sizeof b)) return usage(); fputs(b, stdout); return 0; }
    if (!strcmp(argv[1], "run")) {
        int i = 2; while (i < argc && word(argv[i], &w)) i++; if (i >= argc || w.frozen >= 0) return usage();
        /* the parent sets the limits of the child, because nobody in a box may touch them; the child waits for it */
        int p[2]; if (pipe(p)) return 1; pid_t c = fork(); if (!c) { char z; close(p[1]); box_new_app(argv[i]); if (read(p[0], &z, 1) != 1) _exit(1); close(p[0]); execvp(argv[i], argv + i); perror(argv[i]); _exit(127); } close(p[0]); if (!box_krox()) ms(30);
        if (apply1(c, w)) { close(p[1]); waitpid(c, NULL, 0); return 1; } if (write(p[1], "x", 1) != 1) return 1; close(p[1]); signal(SIGINT, SIG_IGN); int st; while (waitpid(c, &st, 0) < 0 && errno == EINTR) {} return WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
    }
    bool end = false; for (int i = 1; i < argc; i++) { char *e; long v = strtol(argv[i], &e, 10); if (!strcmp(argv[i], "kill")) { end = true; continue; } if (!*e && *argv[i]) { if (v <= 1 || kill((pid_t)v, 0)) { if (errno == ESRCH) continue; fprintf(stderr, "krox-box: %ld: %s\n", v, strerror(errno)); return 1; } if (is_vital((int)v)) { fprintf(stderr, "krox-box: %s\n", T("this belongs to the screen; without it nothing could be clicked")); return 1; } if (np < N) pids[np++] = (int)v; } else if (!word(argv[i], &w)) return usage(); }
    if (!np) { fprintf(stderr, "krox-box: %s\n", T("that process is gone")); return 1; } if (end) { for (int i = 0; i < np; i++) if (pids[i] == getppid()) return 1; grow(); return end_all(); } if (w.frozen < 0 && w.cpu < 0 && w.net < 0 && w.mem < 0) return usage(); grow();
    if (w.frozen == 1) for (int i = 0; i < np; i++) if (pids[i] == getppid()) { fprintf(stderr, "krox-box: %s\n", T("it cannot freeze itself")); return 1; }
    return apply(&w);
}
