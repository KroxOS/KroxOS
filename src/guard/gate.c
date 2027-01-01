/* krox-gate: the part of the guard that needs root on Linux. The guard starts it and talks to it over its standard input and output.
   Files: the kernel asks here before it opens anything under /home (fanotify); who asks is known by its cgroup.
   Network: a small program in the kernel (cgroup BPF) looks the cgroup up in a table and lets the call through or not; both are told
   to the guard. Loopback is free. The table starts empty: a group of the session that nobody has named gets nothing but loopback.
     in:   app PID NAME NET rule...   |   old CGID NAME NET rule...   |   set CGID NET rule...     (fields by tabs, a rule is 0/1 and the beginning of a path)
     out:  ok PID CGID | no PID | files PID CGID PATH | net PID CGID ADDRESS | call PID CGID ADDRESS */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <linux/bpf.h>
#include <sys/fanotify.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include "../common/box.h"
#include "../common/guard.h"
enum { MAXAPP = 512, MAXRULE = 24 };
typedef struct { unsigned long long cg; char name[40]; int n; Rule r[MAXRULE]; } App; static App apps[MAXAPP]; static int napp;
static int map_ = -1, ring_ = -1; static char *rcons, *rprod;
static long bpf_(int c, union bpf_attr *a) { return syscall(SYS_bpf, c, a, sizeof *a); }
static unsigned long long cg_id(const char *dir) { struct stat s; return stat(dir, &s) ? 0 : (unsigned long long)s.st_ino; }      /* on 64 bit the number of the folder is the id */
static App *app_of(unsigned long long id) { for (int i = 0; i < napp; i++) if (apps[i].cg == id) return &apps[i]; return NULL; }
static void table(unsigned long long id, unsigned v) { union bpf_attr a; memset(&a, 0, sizeof a); a.map_fd = (unsigned)map_; a.key = (unsigned long)&id; a.value = (unsigned long)&v; if (map_ >= 0) bpf_(BPF_MAP_UPDATE_ELEM, &a); }

/* ---- network ---- */
#define I(c, d, s, o, i) ((struct bpf_insn){ .code = (c), .dst_reg = (d), .src_reg = (s), .off = (o), .imm = (i) })
#define LD(d, s, o) I(BPF_LDX | BPF_W | BPF_MEM, d, s, o, 0)
#define ST(d, o, s) I(BPF_STX | BPF_W | BPF_MEM, d, s, o, 0)
#define STD(d, o, s) I(BPF_STX | BPF_DW | BPF_MEM, d, s, o, 0)
#define MOV(d, s) I(BPF_ALU64 | BPF_MOV | BPF_X, d, s, 0, 0)
#define SET(d, v) I(BPF_ALU64 | BPF_MOV | BPF_K, d, 0, 0, v)
#define ADD(d, v) I(BPF_ALU64 | BPF_ADD | BPF_K, d, 0, 0, v)
#define CALL(f) I(BPF_JMP | BPF_CALL, 0, 0, 0, f)
#define JEQ(d, v, o) I(BPF_JMP | BPF_JEQ | BPF_K, d, 0, o, v)
#define MAP(d, fd) I(BPF_LD | BPF_DW | BPF_IMM, d, BPF_PSEUDO_MAP_FD, 0, fd), I(0, 0, 0, 0, 0)
#define END I(BPF_JMP | BPF_EXIT, 0, 0, 0, 0)
typedef struct { unsigned long long cg, pid; unsigned ip[4], port, ok; } Call;      /* 40 bytes: at r10-40 */
static int prog(int type, int at, bool six, int root) {
    struct bpf_insn p[80]; int n = 0;
#define P(...) do { struct bpf_insn x_[] = { __VA_ARGS__ }; memcpy(p + n, x_, sizeof x_); n += (int)(sizeof x_ / sizeof *x_); } while (0)
    P(MOV(6, 1));
    for (int i = 0; i < 4; i++) { if (six) P(LD(2, 6, 8 + 4 * i)); else if (i) P(SET(2, 0)); else P(LD(2, 6, 4)); P(ST(10, -24 + 4 * i, 2)); if (i == 0) P(MOV(7, 2)); }
    if (six) { P(LD(2, 10, -20), I(BPF_ALU64 | BPF_OR | BPF_X, 7, 2, 0, 0), LD(2, 10, -16), I(BPF_ALU64 | BPF_OR | BPF_X, 7, 2, 0, 0), JEQ(7, 0, 1), I(BPF_JMP | BPF_JA, 0, 0, 2, 0), SET(0, 1), END); }
    else P(I(BPF_ALU64 | BPF_AND | BPF_K, 7, 0, 0, 255), I(BPF_JMP | BPF_JNE | BPF_K, 7, 0, 2, 127), SET(0, 1), END);
    P(LD(2, 6, 24), ST(10, -8, 2), CALL(BPF_FUNC_get_current_cgroup_id), STD(10, -40, 0), CALL(BPF_FUNC_get_current_pid_tgid), STD(10, -32, 0));
    P(MAP(1, map_), MOV(2, 10), ADD(2, -40), CALL(BPF_FUNC_map_lookup_elem), SET(8, 0), JEQ(0, 0, 1), LD(8, 0, 0), ST(10, -4, 8));
    P(I(BPF_JMP | BPF_JEQ | BPF_K, 8, 0, 7, 2));      /* 2: the desktop itself: nothing to tell */
    P(MAP(1, ring_), MOV(2, 10), ADD(2, -40), SET(3, 40), SET(4, 0), CALL(BPF_FUNC_ringbuf_output), SET(0, 1), JEQ(8, 0, 1), END, SET(0, 0), END);
    static char log[8192]; union bpf_attr a; memset(&a, 0, sizeof a); a.prog_type = (unsigned)type; a.insns = (unsigned long)p; a.insn_cnt = (unsigned)n; a.license = (unsigned long)"GPL"; a.expected_attach_type = (unsigned)at; int f = (int)bpf_(BPF_PROG_LOAD, &a);
    if (f < 0) { a.log_buf = (unsigned long)log; a.log_size = sizeof log; a.log_level = 1; bpf_(BPF_PROG_LOAD, &a); fprintf(stderr, "krox-gate: %s\n%s\n", strerror(errno), log); return -1; }
    memset(&a, 0, sizeof a); a.target_fd = (unsigned)root; a.attach_bpf_fd = (unsigned)f; a.attach_type = (unsigned)at; a.attach_flags = BPF_F_ALLOW_MULTI; if (bpf_(BPF_PROG_ATTACH, &a)) { perror("krox-gate: attach"); return -1; } return 0;
}
enum { RING = 65536 };
static void net_start(const char *session) {
    union bpf_attr a; memset(&a, 0, sizeof a); a.map_type = BPF_MAP_TYPE_HASH; a.key_size = 8; a.value_size = 4; a.max_entries = 1024; map_ = (int)bpf_(BPF_MAP_CREATE, &a);
    memset(&a, 0, sizeof a); a.map_type = BPF_MAP_TYPE_RINGBUF; a.max_entries = RING; ring_ = (int)bpf_(BPF_MAP_CREATE, &a); if (map_ < 0 || ring_ < 0) { perror("krox-gate: bpf"); return; }
    long pg = sysconf(_SC_PAGESIZE); rcons = mmap(NULL, (size_t)pg, PROT_READ | PROT_WRITE, MAP_SHARED, ring_, 0); rprod = mmap(NULL, (size_t)pg + 2 * RING, PROT_READ, MAP_SHARED, ring_, pg); int g = open(session, O_RDONLY | O_DIRECTORY); if (g < 0 || rcons == MAP_FAILED || rprod == MAP_FAILED) { perror("krox-gate: ring"); return; }
    char m[1200]; snprintf(m, sizeof m, "%s/main", session); table(cg_id(m), 2); table(cg_id(session), 2);
    prog(BPF_PROG_TYPE_CGROUP_SOCK_ADDR, BPF_CGROUP_INET4_CONNECT, false, g); prog(BPF_PROG_TYPE_CGROUP_SOCK_ADDR, BPF_CGROUP_INET6_CONNECT, true, g); prog(BPF_PROG_TYPE_CGROUP_SOCK_ADDR, BPF_CGROUP_UDP4_SENDMSG, false, g); prog(BPF_PROG_TYPE_CGROUP_SOCK_ADDR, BPF_CGROUP_UDP6_SENDMSG, true, g); close(g);
}
static void net_read(void) {
    char *data = rprod + sysconf(_SC_PAGESIZE); unsigned long c = __atomic_load_n((unsigned long *)rcons, __ATOMIC_ACQUIRE), e = __atomic_load_n((unsigned long *)rprod, __ATOMIC_ACQUIRE); static Call last; static double lt;
    while (c < e) {
        unsigned *h = (unsigned *)(data + (c & (RING - 1))), len = __atomic_load_n(h, __ATOMIC_ACQUIRE); if (len & BPF_RINGBUF_BUSY_BIT) break; Call *q = (Call *)(h + 2); struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); double t = (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
        if (!(len & BPF_RINGBUF_DISCARD_BIT) && (t - lt > 1 || last.cg != q->cg || last.ip[0] != q->ip[0] || last.ip[3] != q->ip[3] || last.port != q->port)) { char s[64]; bool six = q->ip[1] | q->ip[2] | q->ip[3]; inet_ntop(six ? AF_INET6 : AF_INET, q->ip, s, sizeof s); printf("%s\t%d\t%llu\t%s:%d\n", q->ok ? "call" : "net", (int)(q->pid >> 32), q->cg, s, ntohs((unsigned short)q->port)); last = *q; lt = t; }
        c += ((len & ~(BPF_RINGBUF_BUSY_BIT | BPF_RINGBUF_DISCARD_BIT)) + 8 + 7) & ~7ul; __atomic_store_n((unsigned long *)rcons, c, __ATOMIC_RELEASE);
    }
}

/* ---- files ---- */
static int fan = -1;
static void files_start(void) {
    struct stat a, b; if (!stat("/home", &a) && !stat("/", &b) && a.st_dev == b.st_dev) mount("/home", "/home", NULL, MS_BIND, NULL);      /* without a disk of its own /home gets a mount of its own */
    fan = fanotify_init(FAN_CLASS_CONTENT | FAN_CLOEXEC | FAN_NONBLOCK | FAN_UNLIMITED_QUEUE, O_RDONLY | O_CLOEXEC | O_LARGEFILE); if (fan < 0) { perror("krox-gate: fanotify"); return; }
    if (fanotify_mark(fan, FAN_MARK_ADD | FAN_MARK_MOUNT, FAN_OPEN_PERM | FAN_ONDIR, AT_FDCWD, "/home")) { perror("krox-gate: mark"); close(fan); fan = -1; }
}
/* Nothing here may open a file under /home: the kernel would ask this program, which is busy asking. */
static struct { int pid; unsigned long long cg; double at; } seen[64];
static bool may(int pid, int fd) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); double t = (double)ts.tv_sec + (double)ts.tv_nsec / 1e9; int s = pid & 63; if (pid == getpid()) return true;
    if (seen[s].pid != pid || t - seen[s].at > .5) { char d[1100]; seen[s].pid = pid; seen[s].at = t; seen[s].cg = box_dir(pid, d, sizeof d) && box_is_app(d) ? cg_id(d) : 0; } if (!seen[s].cg) return true; App *a = app_of(seen[s].cg); if (!a) return true;
    char l[64], p[4096]; snprintf(l, sizeof l, "/proc/self/fd/%d", fd); ssize_t n = readlink(l, p, sizeof p - 1); if (n <= 0) return true; p[n] = 0; if (rule_for(a->r, a->n, p)) return true; for (char *c = p; *c; c++) if (*c == '\n' || *c == '\t') *c = '?'; printf("files\t%d\t%llu\t%.900s\n", pid, a->cg, p); return false;
}
static void files_read(void) {
    static char b[8192] __attribute__((aligned(8))); ssize_t n; while ((n = read(fan, b, sizeof b)) > 0) for (struct fanotify_event_metadata *m = (void *)b; FAN_EVENT_OK(m, n); m = FAN_EVENT_NEXT(m, n)) if (m->fd >= 0) { struct fanotify_response r = { m->fd, may(m->pid, m->fd) ? FAN_ALLOW : FAN_DENY }; if (write(fan, &r, sizeof r) < 0) {} close(m->fd); }
}

/* ---- the guard ---- */
static void rules(App *a, char *s) { a->n = 0; for (char *t = strtok(s, "\t"); t && a->n < MAXRULE; t = strtok(NULL, "\t")) if (*t && t[1] == '/') { a->r[a->n].v = *t; snprintf(a->r[a->n++].path, sizeof a->r->path, "%s", t + 1); } }
static void order(char *l) {
    char *f[4] = { l, "", "", "" }, *s = l; for (int i = 1; i < 4; i++) { s = strchr(s, '\t'); if (!s) break; *s++ = 0; f[i] = s; }
    if (!strcmp(f[0], "app")) { char d[1100], *q = strchr(f[3], '\t'); int pid = atoi(f[1]); if (q) *q++ = 0; if (!box_dir(pid, d, sizeof d) || !box_is_app(d) || app_of(cg_id(d))) { printf("no\t%d\n", pid); return; }
        if (napp == MAXAPP) { union bpf_attr x; memset(&x, 0, sizeof x); x.map_fd = (unsigned)map_; x.key = (unsigned long)&apps[0].cg; bpf_(BPF_MAP_DELETE_ELEM, &x); memmove(apps, apps + 1, sizeof *apps * (size_t)--napp); } App *a = &apps[napp++]; memset(a, 0, sizeof *a); a->cg = cg_id(d); snprintf(a->name, sizeof a->name, "%s", f[2]); if (q) rules(a, q); table(a->cg, (unsigned)atoi(f[3])); seen[pid & 63].pid = 0;      /* it was seen outside of its group a moment ago */
        setxattr(d, "user.krox.app", a->name, strlen(a->name), 0); printf("ok\t%d\t%llu\n", pid, a->cg); }
    else if (!strcmp(f[0], "old")) { unsigned long long id = strtoull(f[1], NULL, 10); char *q = strchr(f[3], '\t'); if (q) *q++ = 0; if (!id || app_of(id) || napp == MAXAPP) return; App *a = &apps[napp++]; memset(a, 0, sizeof *a); a->cg = id; snprintf(a->name, sizeof a->name, "%s", f[2]); if (q) rules(a, q); table(id, (unsigned)atoi(f[3])); }      /* from before this gate was started */
    else if (!strcmp(f[0], "set")) { App *a = app_of(strtoull(f[1], NULL, 10)); if (!a) return; table(a->cg, (unsigned)atoi(f[2])); rules(a, f[3]); }
}
int main(int argc, char **argv) {
    if (geteuid() || argc != 2 || !getenv("SUDO_UID")) { fprintf(stderr, "krox-gate: started by krox-guard\n"); return 1; } char d[1100]; if (!box_dir(atoi(argv[1]), d, sizeof d) || strcmp(strrchr(d, '/'), "/main")) { fprintf(stderr, "krox-gate: no app groups\n"); return 3; } *strrchr(d, '/') = 0;
    setvbuf(stdout, NULL, _IOLBF, 4096); net_start(d); files_start(); printf("ready\n"); static char b[32768]; size_t n = 0;
    for (;;) {
        struct pollfd p[3] = { { 0, POLLIN, 0 }, { fan, POLLIN, 0 }, { ring_, POLLIN, 0 } }; if (poll(p, 3, -1) < 0) continue; if (p[1].revents) files_read(); if (p[2].revents && rprod) net_read();
        if (p[0].revents) { ssize_t k = read(0, b + n, sizeof b - 1 - n); if (k <= 0) return 0; n += (size_t)k; b[n] = 0; char *s = b, *e; while ((e = strchr(s, '\n'))) { *e = 0; order(s); s = e + 1; } n = strlen(s); memmove(b, s, n + 1); if (n == sizeof b - 1) n = 0; }
        if (ferror(stdout)) return 0;
    }
}
