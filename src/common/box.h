/* Limits of an app, on both kernels: ours (/proc/PID/krox) and Linux (one cgroup for each app, inside the session's own). */
#ifndef BOX_H
#define BOX_H
#include <dirent.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <sys/xattr.h>
#include <unistd.h>
#include "guard.h"
#define CG "/sys/fs/cgroup"
static inline bool box_krox(void) { static int k = -1; if (k < 0) { struct utsname u; k = !uname(&u) && !strcmp(u.sysname, "Krox"); } return k; }
static inline ssize_t box_get(const char *path, char *b, size_t n) { int f = open(path, O_RDONLY | O_CLOEXEC); if (f < 0) { *b = 0; return -1; } ssize_t k = read(f, b, n - 1); close(f); b[k > 0 ? k : 0] = 0; return k; }
static inline int box_put(const char *path, const char *s) { int f = open(path, O_WRONLY | O_CLOEXEC); if (f < 0) return -1; ssize_t k = write(f, s, strlen(s)); close(f); return k < 0 ? -1 : 0; }
/* The folder of the cgroup a process is in. */
static inline bool box_dir(int pid, char *o, size_t n) { char p[64], b[1024]; snprintf(p, sizeof p, "/proc/%d/cgroup", pid); if (box_get(p, b, sizeof b) <= 0) return false; char *s = strstr(b, "0::"); if (!s) return false; s += 3; s[strcspn(s, "\n")] = 0; snprintf(o, n, CG "%s", s); return true; }
static inline bool box_is_app(const char *dir) { const char *l = strrchr(dir, '/'); return l && !strncmp(l, "/app-", 5); }
static inline bool box_frozen(int pid) {
    char p[1200], b[1024]; if (pid <= 1) return false;
    if (box_krox()) { snprintf(p, sizeof p, "/proc/%d/krox", pid); return box_get(p, b, sizeof b) > 0 && strstr(b, "\nfrozen 1\n"); }
    char d[1100]; if (!box_dir(pid, d, sizeof d) || !box_is_app(d)) return false; snprintf(p, sizeof p, "%s/cgroup.freeze", d); return box_get(p, b, sizeof b) > 0 && *b == '1';
}
/* What holds for the app of this process. mem in bytes, 0: no limit; cpu in percent, 0: no limit. */
typedef struct { bool boxed, frozen, net, ghost; long long mem; int cpu; } BoxInfo;
static inline BoxInfo box_info(int pid) {
    BoxInfo i = { .net = true }; char p[1200], b[1024], *s;
    if (box_krox()) { snprintf(p, sizeof p, "/proc/%d/krox", pid); if (box_get(p, b, sizeof b) <= 0 || !strncmp(b, "box 0\n", 6)) return i; i.boxed = true; i.frozen = strstr(b, "\nfrozen 1\n"); i.net = !strstr(b, "\nnetwork_allowed 0\n"); i.ghost = strstr(b, "\nghost 1\n"); if ((s = strstr(b, "\nmax_memory_bytes "))) i.mem = atoll(s + 18); if ((s = strstr(b, "\ncpu_quota_percent "))) i.cpu = atoi(s + 19); return i; }
    char d[1100], x[32]; if (!box_dir(pid, d, sizeof d) || !box_is_app(d)) return i; i.boxed = true; ssize_t n = getxattr(d, "user.krox.base", x, sizeof x - 1); long long base = 0; if (n > 0) { x[n] = 0; base = atoll(x); } i.net = getxattr(d, "user.krox.net", x, sizeof x) <= 0; i.ghost = getxattr(d, "user.krox.ghost", x, sizeof x) > 0;
    snprintf(p, sizeof p, "%s/cgroup.freeze", d); i.frozen = box_get(p, b, sizeof b) > 0 && *b == '1'; snprintf(p, sizeof p, "%s/memory.max", d); if (box_get(p, b, sizeof b) > 0 && *b != 'm') i.mem = atoll(b) + base;
    long q, per; snprintf(p, sizeof p, "%s/cpu.max", d); if (box_get(p, b, sizeof b) > 0 && sscanf(b, "%ld %ld", &q, &per) == 2 && per) i.cpu = (int)((q * 100 / per + sysconf(_SC_NPROCESSORS_ONLN) / 2) / sysconf(_SC_NPROCESSORS_ONLN)); return i;
}
/* Small helpers of the desktop are no apps. */
static inline bool box_helper(const char *n) { static const char *h[] = { "krox-box", "krox-snap", "krox-guard", "krox-do", "krox-say", "krox-app" }; for (int i = 0; i < 6; i++) if (!strcmp(n, h[i])) return true; return false; }
/* Called in a new child, before exec: the app gets a cgroup of its own, so that all it ever uses is counted there. Our kernel
   does not need it, and where the session has none nothing happens. What starts inside a limited app stays in it. */
static inline void box_group(void) {
    char d[1100], p[1500], b[64]; if (!box_dir(getpid(), d, sizeof d)) return; char *l = strrchr(d, '/');
    if (box_is_app(d)) { static const char *lim[] = { "memory.max", "cpu.max" }; for (int i = 0; i < 2; i++) { snprintf(p, sizeof p, "%s/%s", d, lim[i]); if (box_get(p, b, sizeof b) > 0 && strncmp(b, "max", 3)) return; } } else if (strcmp(l, "/main")) return;
    *l = 0; DIR *q = opendir(d); struct dirent *e; while (q && (e = readdir(q))) if (!strncmp(e->d_name, "app-", 4)) { snprintf(p, sizeof p, "%s/%s", d, e->d_name); rmdir(p); } if (q) closedir(q);      /* those that ended: rmdir refuses the others */
    snprintf(p, sizeof p, "%s/app-%d", d, (int)getpid()); if (mkdir(p, 0755)) return; strcat(p, "/cgroup.procs"); box_put(p, "0");
}
/* cmd: what will run. The guard learns its name and says what it may touch. */
static inline void box_new_app(const char *cmd) { char n[40]; guard_name(cmd, n, sizeof n); if (box_helper(n)) return; if (!box_krox()) box_group(); guard_app(cmd, box_krox()); }
#endif
