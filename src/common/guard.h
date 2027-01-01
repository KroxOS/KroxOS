/* The line to krox-guard: it brings back what falls, and says what an app may touch.
   A program that stays connected and ends without "bye" has crashed. The parts of the desktop also answer its "ping". */
#ifndef GUARD_H
#define GUARD_H
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/landlock.h>
#include <poll.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
#define GU static inline __attribute__((unused))
GU void guard_path(char *o, size_t n, const char *name) { const char *r = getenv("XDG_RUNTIME_DIR"); snprintf(o, n, "%s/%s", r && *r ? r : "/tmp", name); }
GU int guard_dial(void) {
    struct sockaddr_un a = { .sun_family = AF_UNIX }; guard_path(a.sun_path, sizeof a.sun_path, "krox-guard");
    int f = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0); if (f < 0) return -1; if (connect(f, (struct sockaddr *)&a, sizeof a)) { close(f); return -1; } return f;
}
static __attribute__((unused)) int gd_fd = -1; static __attribute__((unused)) char gd_name[40], gd_state[600]; static __attribute__((unused)) double gd_next;
__attribute__((format(printf, 1, 2))) GU void guard_say(const char *f, ...) { char b[700]; va_list a; va_start(a, f); int n = vsnprintf(b, sizeof b, f, a); va_end(a); if (gd_fd >= 0 && n > 0 && n < (int)sizeof b) { if (send(gd_fd, b, (size_t)n, MSG_NOSIGNAL) < 0) {} } }
GU double guard_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1000 + (double)t.tv_nsec / 1e6; }
GU bool guard_join(const char *name) { if (name != gd_name) snprintf(gd_name, sizeof gd_name, "%s", name); gd_fd = guard_dial(); if (gd_fd < 0) return false; fcntl(gd_fd, F_SETFL, O_NONBLOCK); guard_say("hello %s\n", name); if (*gd_state) guard_say("state %s\n", gd_state); return true; }
/* What to open again after a crash. */
GU void guard_state(const char *s) { snprintf(gd_state, sizeof gd_state, "%s", s); guard_say("state %s\n", s); }
/* Its line has news. If the guard itself fell, the next one is looked for five times a second. */
GU void guard_read(void) { char b[256]; if (gd_fd < 0) return; ssize_t n = recv(gd_fd, b, sizeof b - 1, 0); if (n > 0) { b[n] = 0; if (strstr(b, "ping")) guard_say("pong\n"); return; } if (n < 0 && (errno == EAGAIN || errno == EINTR)) return; close(gd_fd); gd_fd = -1; gd_next = guard_ms() + 200; }
GU bool guard_lost(void) { return gd_fd < 0 && gd_next > 0; }
GU void guard_again(void) { if (guard_lost() && guard_ms() >= gd_next) { gd_next = guard_ms() + 200; if (guard_join(gd_name)) gd_next = 0; } }
GU void guard_bye(void) { guard_say("bye\n"); }

/* ---- a new app ---- */
/* The name it is known by: the program, or for Windows the .exe. */
GU void guard_who(const char *cmd, char *o, size_t n, char *dir, size_t m) {
    char b[1600], *w[24]; int k = 0; snprintf(b, sizeof b, "%s", cmd ? cmd : ""); for (char *p = b; *p && k < 24;) { while (*p == ' ') p++; if (!*p) break; char q = *p == '\'' || *p == '"' ? *p++ : ' '; w[k++] = p; while (*p && *p != q) p++; if (*p) *p++ = 0; }
    int i = 0; while (i < k - 1) { const char *l = strrchr(w[i], '/'); l = l ? l + 1 : w[i]; if (strchr(l, '=') || !strcmp(l, "exec") || !strcmp(l, "env") || !strcmp(l, "krox-run")) i++; else if (!strcmp(l, "krox-box")) { if (strcmp(w[i + 1], "ghost") && strcmp(w[i + 1], "run")) break; i++; while (i < k - 1 && (!strcmp(w[i], "ghost") || !strcmp(w[i], "run") || strchr(w[i], '='))) i++; } else break; }
    if (dir) { *dir = 0; char r[4096]; if (k && w[i][0] == '/' && realpath(w[i], r)) { char *s = strrchr(r, '/'); const char *h = getenv("HOME"); size_t hl = h ? strlen(h) : 0; const char *q = h && !strncmp(r, h, hl) && r[hl] == '/' ? strchr(r + hl + 1, '/') : r; if (q && q < s) s[1] = 0;      /* a folder right under home is shared: there it is only the program */
        if (!strpbrk(r, "\t\n") && strlen(r) < m) snprintf(dir, m, "%s", r); } }
    const char *l = k ? w[i] : "app"; char up[60] = ""; for (const char *p = l, *was = l; *p; p++) if ((*p == '/' || *p == '\\') && p[1]) { if (!strcmp(p + 1, "app") && p > was) snprintf(up, sizeof up, "%.*s", (int)(p - was), was); l = was = p + 1; } if (*up) l = up;      /* .../sekme/app is sekme */
    snprintf(o, n, "%s", !strcmp(l, "krox-web") ? "brave-browser" : l); for (char *p = o; *p; p++) if (*p >= 'A' && *p <= 'Z') *p += 32; else if ((unsigned char)*p <= ' ') *p = '_'; o[strcspn(o, "&;|<>()$`")] = 0; if (!*o) snprintf(o, n, "app");
}
GU void guard_name(const char *cmd, char *o, size_t n) { guard_who(cmd, o, n, NULL, 0); }
typedef struct { char v, path[300]; } Rule;
/* The longest beginning that fits decides. */
GU int rule_for(const Rule *r, int n, const char *p) { size_t best = 0; int v = 1; for (int i = 0; i < n; i++) { size_t l = strlen(r[i].path); if (l >= best && !strncmp(p, r[i].path, l)) { best = l; v = r[i].v == '1'; } } return v; }
/* Opening is watched by krox-gate while the app runs. What it cannot see, removing and moving files in the folders of the
   person, and loosening the limits of the app itself, is closed here for good, together with sudo. */
GU void guard_lock(const Rule *r, int nr) {
    enum { GONE = LANDLOCK_ACCESS_FS_REMOVE_DIR | LANDLOCK_ACCESS_FS_REMOVE_FILE | LANDLOCK_ACCESS_FS_REFER, WR = LANDLOCK_ACCESS_FS_WRITE_FILE };
    struct landlock_ruleset_attr a = { .handled_access_fs = GONE | WR }; int f = (int)syscall(SYS_landlock_create_ruleset, &a, sizeof a, 0); if (f < 0) return; const char *home = getenv("HOME");
    for (int t = 0; t < 2; t++) {
        const char *top = t ? home : "/"; if (!top) continue; static const char *make[] = { ".config", ".cache", ".local", ".wine", "Downloads" }; if (t) for (int i = 0; i < 5; i++) { char p[600]; snprintf(p, sizeof p, "%s/%s", home, make[i]); mkdir(p, 0755); }
        DIR *q = opendir(top); struct dirent *e; while (q && (e = readdir(q))) { if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue; char p[700]; snprintf(p, sizeof p, "%s/%s", t ? top : "", e->d_name); if (!t && (!strcmp(p, "/sys") || !strcmp(p, "/home"))) continue; if (t && !rule_for(r, nr, p)) continue; struct stat s; if (lstat(p, &s) || S_ISLNK(s.st_mode)) continue; struct landlock_path_beneath_attr b = { .allowed_access = S_ISDIR(s.st_mode) ? GONE | WR : WR, .parent_fd = open(p, O_PATH | O_CLOEXEC) }; if (b.parent_fd >= 0) { syscall(SYS_landlock_add_rule, f, LANDLOCK_RULE_PATH_BENEATH, &b, 0); close(b.parent_fd); } } if (q) closedir(q);
    }
    struct landlock_path_beneath_attr b = { .allowed_access = WR, .parent_fd = open("/home", O_PATH | O_CLOEXEC) }; if (b.parent_fd >= 0) { syscall(SYS_landlock_add_rule, f, LANDLOCK_RULE_PATH_BENEATH, &b, 0); close(b.parent_fd); }
    if (!prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0)) syscall(SYS_landlock_restrict_self, f, 0); close(f);
}
GU void guard_reply(char *b) { static Rule r[32]; int nr = 0; for (char *l = strtok(b, "\n"); l && nr < 32; l = strtok(NULL, "\n")) if (!strncmp(l, "rule ", 5) && l[5] && l[6] == ' ') { r[nr].v = l[5]; snprintf(r[nr++].path, sizeof r->path, "%s", l + 7); } guard_lock(r, nr); }
/* A ghost is still to be built, with sudo: it takes its lock along (KROX_LOCK) and puts it on inside. */
GU void guard_later(void) { char *l = getenv("KROX_LOCK"); if (!l) return; static char b[8192]; snprintf(b, sizeof b, "%s", l); unsetenv("KROX_LOCK"); guard_reply(b); }
/* In the new child, once it stands in its own group and before exec: the guard learns who it is, sets what it may do and answers. */
GU void guard_app_(const char *cmd, bool krox, bool later) {
    char nm[40], own[280], b[8192]; guard_who(cmd, nm, sizeof nm, own, sizeof own); int f = guard_dial(); if (f < 0) return; snprintf(b, sizeof b, "app %s\t%s\n", nm, own); if (send(f, b, strlen(b), MSG_NOSIGNAL) < 0) { close(f); return; }
    size_t n = 0; struct pollfd p = { f, POLLIN, 0 }; while (n < sizeof b - 1 && poll(&p, 1, 2000) > 0) { ssize_t k = recv(f, b + n, sizeof b - 1 - n, 0); if (k <= 0) break; n += (size_t)k; b[n] = 0; if (strstr(b, ".\n")  && (n < 3 || !strcmp(b + n - 2, ".\n"))) break; } b[n] = 0; close(f); if (krox || strncmp(b, "lock\n", 5)) return;
    if (later) setenv("KROX_LOCK", b, 1); else guard_reply(b);
}
GU void guard_app(const char *cmd, bool krox) { guard_app_(cmd, krox, false); }
#endif
