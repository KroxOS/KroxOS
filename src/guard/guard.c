/* krox-guard: looks after the desktop, on both kernels.
     krox-guard run                      starts the parts of the desktop and brings back what falls (from krox-session, krox-desk)
     krox-guard allow|refuse APP KEY     changes what an app may do, at once; KEY: net, clip, files:FOLDER
     krox-guard rights                   what was decided so far
     krox-guard crash-test [compositor|windows|shell|files|guard] [hang]   makes one of them crash for real and measures the way back */
#define _GNU_SOURCE
#include <ctype.h>
#include <signal.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include "../common/box.h"
#include "../common/guard.h"
#include "../common/tr.h"
enum { MAXC = 128, HB = 5000 };
typedef struct { const char *exe, *what; int pid, fd; double born, fell; int falls; double again; bool up, mine, hung; } Part;
static Part parts[] = { { .exe = "krox-wm", .what = "Window manager" }, { .exe = "krox-bar", .what = "Desktop shell" }, { .exe = "krox-comp", .what = "Compositor" } }; enum { NP = 3 };
typedef struct { int fd, pid; char name[40], own[300], state[600], b[1200]; size_t n; double born; bool bye, asked; Part *part; } Conn; static Conn cs[MAXC]; static int nc;
typedef struct { unsigned long long id; char name[40], own[300]; } Known; static Known known[512]; static int nknown;      /* the groups the gate knows */
static int pipe_[2], gate = -1, gate_pid, radar = -1, note = -1; static char gb[16384]; static size_t gn; static bool krox_, ending, no_gate; static char home[300];
static double ms_(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1000 + (double)t.tv_nsec / 1e6; }
static void on_sig(int s) { int e = errno; char c = (char)s; if (write(pipe_[1], &c, 1) < 0) {} errno = e; }
static int start(char *const a[], int io) { int p = fork(); if (p) return p; signal(SIGCHLD, SIG_DFL); signal(SIGTERM, SIG_DFL); signal(SIGPIPE, SIG_DFL); if (io >= 0) { dup2(io, 0); dup2(io, 1); } for (int i = 3; i < 256; i++) close(i); execvp(a[0], a); _exit(127); }
static void toast(const char *a, const char *b, const char *button, const char *cmd) { char *v[] = { "krox-say", (char *)a, (char *)b, (char *)button, (char *)cmd, NULL }; start(v, -1); }
static void log_(const char *f, const char *l) { char p[300]; guard_path(p, sizeof p, f); struct stat s; if (!stat(p, &s) && s.st_size > 200000) { char q[310]; snprintf(q, sizeof q, "%s.old", p); rename(p, q); } int d = open(p, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600); if (d >= 0) { if (write(d, l, strlen(l)) < 0) {} close(d); } }

/* ================= rights ================= */
typedef struct { char app[40], key[100]; int v; } Right; static Right rights[600]; static int nr;
static const Right given[] = { { "brave-browser", "net", 1 }, { "brave-browser", "files:.config/BraveSoftware", 1 }, { "notepad++.exe", "files:*", 1 }, { "krox-run", "files:*", 1 } };
static void rights_path(char *p, size_t n) { snprintf(p, n, "%s/.config/krox/rights", home); }
static void rights_read(void) { char p[400], l[300]; rights_path(p, sizeof p); FILE *f = fopen(p, "re"); nr = 0; while (f && nr < 600 && fgets(l, sizeof l, f)) if (sscanf(l, "%39[^\t]\t%99[^\t]\t%d", rights[nr].app, rights[nr].key, &rights[nr].v) == 3) nr++; if (f) fclose(f); }
static bool rights_set(const char *app, const char *key, int v) {
    if (!*app || !*key || strpbrk(app, "\t\n") || strpbrk(key, "\t\n") || strstr(key, "..") || strlen(app) > 39 || strlen(key) > 99) return false; int i = 0; while (i < nr && (strcmp(rights[i].app, app) || strcmp(rights[i].key, key))) i++; if (i == 600) return false; if (i == nr) nr++;
    snprintf(rights[i].app, sizeof rights->app, "%s", app); snprintf(rights[i].key, sizeof rights->key, "%s", key); rights[i].v = v; char p[400], t[410]; rights_path(p, sizeof p); snprintf(t, sizeof t, "%s.new", p); char d[400]; snprintf(d, sizeof d, "%s/.config", home); mkdir(d, 0755); strcat(d, "/krox"); mkdir(d, 0755);
    FILE *f = fopen(t, "we"); if (!f) return false; for (int k = 0; k < nr; k++) fprintf(f, "%s\t%s\t%d\n", rights[k].app, rights[k].key, rights[k].v); return !fclose(f) && !rename(t, p);
}
static int right(const char *app, const char *key) { for (int i = 0; i < nr; i++) if (!strcmp(rights[i].app, app) && !strcmp(rights[i].key, key)) return rights[i].v; for (size_t i = 0; i < sizeof given / sizeof *given; i++) if (!strcmp(given[i].app, app) && !strcmp(given[i].key, key)) return given[i].v; return -1; }
/* The programs of the desktop itself, and the terminal with what is typed there. */
static bool trusted(const char *app) { char p[100]; snprintf(p, sizeof p, "/usr/bin/%s", app); return !strncmp(app, "krox-", 5) && strcmp(app, "krox-run") && !access(p, X_OK); }
/* own: the folder the program lies in; it may always look there. */
static int rules_for(const char *app, const char *own, Rule *r, int max) {
    if (trusted(app)) return 0; int n = 0; static const char *no[] = { "/", "/.ssh", "/.gnupg", "/.bash", "/.profile", "/.krox", "/.xinitrc", "/.config/krox", "/.config/autostart", "/.config/systemd", "/.config/BraveSoftware" }, *yes[] = { "/.", "/Downloads", "/.config/krox/look" };
    if (right(app, "files:*") != 1) for (size_t i = 0; i < 3 && n < max; i++) { r[n].v = '1'; snprintf(r[n++].path, sizeof r->path, "%s%s", home, yes[i]); }
    for (size_t i = right(app, "files:*") == 1; i < sizeof no / sizeof *no && n < max; i++) { r[n].v = '0'; snprintf(r[n++].path, sizeof r->path, "%s%s", home, no[i]); }
    for (int t = 0; t < 2; t++) for (int i = 0; i < (t ? nr : (int)(sizeof given / sizeof *given)) && n < max; i++) { const Right *q = t ? &rights[i] : &given[i]; if (strcmp(q->app, app) || strncmp(q->key, "files:", 6) || q->key[6] == '*') continue; r[n].v = q->v ? '1' : '0'; snprintf(r[n++].path, sizeof r->path, "%s/%s", home, q->key + 6); }
    if (*own && n < max && !strncmp(own, home, strlen(home))) { r[n].v = '1'; snprintf(r[n++].path, sizeof r->path, "%s", own); }
    return n;
}
static int net_for(const char *app) { return trusted(app) ? 1 : right(app, "net") == 1; }
/* Our kernel takes the limits from here, Linux through the gate. */
static bool apply(const char *app, const char *own, int pid, unsigned long long id) {
    Rule r[24]; int n = rules_for(app, own, r, 24); char b[8192]; size_t k = 0;
    if (krox_) { if (trusted(app)) return true; if (own) { int i = 0; while (i < nknown && known[i].id != (unsigned long long)pid) i++; if (i == nknown && nknown == 512) { memmove(known, known + 1, sizeof *known * 511); i--; } else if (i == nknown) nknown++; known[i].id = (unsigned long long)pid; snprintf(known[i].name, sizeof known->name, "%s", app); if (own != known[i].own) snprintf(known[i].own, sizeof known->own, "%s", own); } char p[64]; k = (size_t)snprintf(b, sizeof b, "app %s\nnetwork_allowed %d\nrules 0\n", app, net_for(app)); snprintf(p, sizeof p, "/proc/%d/krox", pid); if (box_put(p, b)) return false; for (int i = 0; i < n; i++) { snprintf(b, sizeof b, "rule %c %s\n", r[i].v, r[i].path); if (box_put(p, b)) return false; } return true; }
    if (gate < 0) return false; if (id) k = (size_t)snprintf(b, sizeof b, "set\t%llu\t%d", id, net_for(app)); else k = (size_t)snprintf(b, sizeof b, "app\t%d\t%s\t%d", pid, app, net_for(app)); for (int i = 0; i < n; i++) k += (size_t)snprintf(b + k, sizeof b - k, "\t%c%s", r[i].v, r[i].path); b[k++] = '\n'; return write(gate, b, k) == (ssize_t)k;
}
static void apply_all(const char *app) {
    if (!krox_) { for (int i = 0; i < nknown; i++) if (!strcmp(known[i].name, app)) apply(app, known[i].own, 0, known[i].id); return; }
    DIR *q = opendir("/proc"); struct dirent *e; char p[64], b[2048], w[60]; snprintf(w, sizeof w, "\napp %s\n", app); while (q && (e = readdir(q))) if (isdigit((unsigned char)*e->d_name)) { snprintf(p, sizeof p, "/proc/%.20s/krox", e->d_name); if (box_get(p, b, sizeof b) > 0 && strstr(b, w)) { const char *own = ""; for (int i = 0; i < nknown; i++) if (known[i].id == strtoull(e->d_name, NULL, 10) && !strcmp(known[i].name, app)) own = known[i].own; apply(app, own, atoi(e->d_name), 0); } } if (q) closedir(q);
}

/* ================= the radar ================= */
/* kind: files, net, clip: refused; call: a first call that was let through. The shell shows this file. */
static void radar_line(int pid, const char *app, const char *kind, const char *what) {
    static struct { char k[340]; double t; } seen[128]; static int ns; char key[300], line[1400], t[12], id[340]; bool ask = strcmp(kind, "call") != 0; if (trusted(app)) return;
    if (!strcmp(kind, "files")) { size_t h = strlen(home); const char *q = !strncmp(what, home, h) && what[h] == '/' ? what + h + 1 : what; if (*q == '.' || *q == '/') snprintf(key, sizeof key, "-"); else snprintf(key, sizeof key, "files:%.*s", (int)strcspn(q, "/"), q); if (*q == '.') ask = false; } else snprintf(key, sizeof key, "%s", !strcmp(kind, "call") ? "net" : kind);
    snprintf(id, sizeof id, "%s %s %.200s", app, key, ask ? "" : what); double now = ms_(); for (int i = 0; i < 128; i++) if (!strcmp(seen[i].k, id)) { if (now - seen[i].t < (ask ? 4000 : 600000)) return; seen[i].t = now; goto known_; } snprintf(seen[ns].k, sizeof seen->k, "%s", id); seen[ns].t = now; ns = (ns + 1) & 127;
known_:; time_t c = time(NULL); strftime(t, sizeof t, "%H:%M:%S", localtime(&c)); snprintf(line, sizeof line, "%s\t%s\t%d\t%s\t%.900s\t%s%s\n", t, app, pid, kind, what, !strcmp(kind, "call") ? what : key, ask ? "" : "\tdone"); log_("krox-radar", line); if (!ask) return;
    static char told[64][150]; static int nt; char k2[150]; snprintf(k2, sizeof k2, "%.40s %.100s", app, key); for (int i = 0; i < 64; i++) if (!strcmp(told[i], k2)) return; snprintf(told[nt], sizeof told[0], "%s", k2); nt = (nt + 1) & 63;      /* one window for each, the rest is in the list */
    if (!strcmp(kind, "clip")) return; char head[200], cmd[400], text[260]; snprintf(head, sizeof head, T(!strcmp(kind, "net") ? "%s wants to go online" : "%s wants to open your files"), app); snprintf(text, sizeof text, "%.120s", !strcmp(kind, "net") ? what : key + 6); snprintf(cmd, sizeof cmd, "krox-guard allow '%s' '%s'", app, key); if (strchr(app, '\'') || strchr(key, '\'')) *cmd = 0; toast(head, text, *cmd ? T("Allow") : "", cmd);
}
static void lines(char *b, size_t *n, void (*f)(char *)) { b[*n] = 0; char *s = b, *e; while ((e = strchr(s, '\n'))) { *e = 0; f(s); s = e + 1; } *n = strlen(s); memmove(b, s, *n + 1); }
static bool locks(const char *nm) { return !trusted(nm) && strcmp(nm, "brave-browser"); }
static void answer(int pid, bool locked, const char *app, const char *own) {
    for (int i = 0; i < nc; i++) if (cs[i].asked && cs[i].pid == pid) { char b[8192]; size_t k = (size_t)snprintf(b, sizeof b, locked ? "lock\n" : "free\n"); if (locked) { Rule r[24]; int n = rules_for(app, own, r, 24); for (int j = 0; j < n; j++) k += (size_t)snprintf(b + k, sizeof b - k, "rule %c %s\n", r[j].v, r[j].path); } k += (size_t)snprintf(b + k, sizeof b - k, ".\n"); if (send(cs[i].fd, b, k, MSG_NOSIGNAL) < 0) {} cs[i].asked = false; }
}
static void on_gate(char *l) {
    char *f[4] = { l, "", "", "" }, *s = l; for (int i = 1; i < 4; i++) { s = strchr(s, '\t'); if (!s) break; *s++ = 0; f[i] = s; } int pid = atoi(f[1]); unsigned long long id = strtoull(f[2], NULL, 10);
    if (!strcmp(f[0], "ok")) { const char *nm = "app", *own = ""; for (int i = 0; i < nc; i++) if (cs[i].asked && cs[i].pid == pid) { nm = cs[i].name; own = cs[i].own; } if (nknown == 512) memmove(known, known + 1, sizeof *known * (size_t)--nknown); known[nknown].id = id; snprintf(known[nknown].own, sizeof known->own, "%s", own); snprintf(known[nknown++].name, sizeof known->name, "%s", nm); answer(pid, locks(nm), nm, own); }      /* the browser brings its own locks, and they need a helper that Landlock would stop */
    else if (!strcmp(f[0], "ready")) { for (int i = 0; i < nknown; i++) { Rule r[24]; int n = rules_for(known[i].name, known[i].own, r, 24); char b[8192]; size_t k = (size_t)snprintf(b, sizeof b, "old\t%llu\t%s\t%d", known[i].id, known[i].name, net_for(known[i].name)); for (int j = 0; j < n; j++) k += (size_t)snprintf(b + k, sizeof b - k, "\t%c%s", r[j].v, r[j].path); b[k++] = '\n'; if (write(gate, b, k) < 0) break; } }
    else if (!strcmp(f[0], "no")) answer(pid, false, "", ""); else for (int i = 0; i < nknown; i++) if (known[i].id == id) radar_line(pid, known[i].name, f[0], f[3]);
}
static void on_radar(char *l) { char *f[4] = { l, "", "", "" }, *s = l; for (int i = 1; i < 4; i++) { s = strchr(s, '\t'); if (!s) break; *s++ = 0; f[i] = s; } radar_line(atoi(f[0]), f[1], f[2], f[3]); }
static void gate_start(void) { static double last; static int tries; if (krox_ || ending || no_gate || (tries > 5 && ms_() - last < 30000)) return; last = ms_(); tries++; int p[2]; if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, p)) return; char u[20]; snprintf(u, sizeof u, "%d", (int)getpid()); char *a[] = { "sudo", "-n", "krox-gate", u, NULL }; gate_pid = start(a, p[1]); close(p[1]); gate = p[0]; gn = 0; }

/* ================= falling and coming back ================= */
static void healed(const char *what, const char *exe, double t, bool hung) { char b[200], l[300]; snprintf(b, sizeof b, T(hung ? "%s had stopped answering; back after %.0f ms" : "%s crashed; back after %.0f ms"), T(what), t); toast(T("The system repaired itself"), b, "", ""); snprintf(l, sizeof l, "%.0f\t%s\t%.1f\n", ms_(), exe, t); log_("krox-healed", l); }
static bool screen(void) { const char *v = getenv("DISPLAY"); struct sockaddr_un a = { .sun_family = AF_UNIX }; snprintf(a.sun_path, sizeof a.sun_path, "/tmp/.X11-unix/X%d", v && strchr(v, ':') ? atoi(strchr(v, ':') + 1) : 0); int f = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0); bool ok = f >= 0 && !connect(f, (struct sockaddr *)&a, sizeof a); if (f >= 0) close(f); return ok; }
static void part_start(Part *p) { char *a[] = { (char *)p->exe, NULL }; p->born = ms_(); p->again = 0; p->up = false; p->pid = start(a, -1); p->mine = true; }
static void part_fell(Part *p) {
    if (ending || p->again) return; double t = ms_(); if (!p->fell) p->fell = t; p->pid = 0; p->falls = t - p->born < 3000 ? p->falls + 1 : 0; if (!screen()) { ending = true; return; }
    if (p->falls < 2) part_start(p); else { double w = 125 * (1 << (p->falls > 6 ? 6 : p->falls)); p->again = t + (w > 5000 ? 5000 : w); }      /* at once; one that falls again and again gets longer and longer breaks and never the whole machine */
}
static double fell_test;
static void drop(int i) {
    Conn *c = &cs[i]; close(c->fd); double t = ms_();
    if (c->part) { if (c->part->pid == c->pid && !c->part->mine) part_fell(c->part); }      /* those we started ourselves tell it by SIGCHLD */
    else if (*c->state && !c->bye && t - c->born > 3000 && !ending) { char cmd[700]; snprintf(cmd, sizeof cmd, "%s", c->state); fell_test = t; int p = fork(); if (!p) { signal(SIGCHLD, SIG_DFL); signal(SIGPIPE, SIG_DFL); setsid(); for (int k = 3; k < 256; k++) close(k); box_new_app(c->name); setenv("KROX_AGAIN", "1", 1); char *sp = strchr(cmd, ' '); if (sp) *sp++ = 0; execlp(cmd, cmd, sp, (char *)NULL); _exit(127); } }
    cs[i] = cs[--nc];
}
/* Who starts a program from inside a restricted app does not get a better name that way. */
static void whose(Conn *c) {
    char p[64], b[2048], *q; int pp = 0; snprintf(p, sizeof p, "/proc/%d/stat", c->pid); if (box_get(p, b, sizeof b) > 0 && (q = strrchr(b, ')'))) sscanf(q + 2, "%*c %d", &pp);
    if (krox_) { snprintf(p, sizeof p, "/proc/%d/krox", pp); if (pp > 1 && box_get(p, b, sizeof b) > 0 && (q = strstr(b, "\napp ")) && q[5] != '\n') snprintf(c->name, sizeof c->name, "%.*s", (int)strcspn(q + 5, "\n"), q + 5); return; }
    char d[1100]; struct stat s; if (pp <= 1 || !box_dir(pp, d, sizeof d)) { snprintf(c->name, sizeof c->name, "app"); return; } if (!box_is_app(d)) return; if (stat(d, &s)) return; for (int i = 0; i < nknown; i++) if (known[i].id == s.st_ino && !trusted(known[i].name)) { snprintf(c->name, sizeof c->name, "%s", known[i].name); return; }
}
/* An app gives itself no rights, and does not wipe out a refusal either. */
static bool stranger(Conn *c) { char d[1100]; struct stat s;
    if (krox_) { char p[64], b[1024], n[40], *q; snprintf(p, sizeof p, "/proc/%d/krox", c->pid); if (box_get(p, b, sizeof b) <= 0 || !(q = strstr(b, "\napp ")) || q[5] == '\n' || !q[5]) return false; snprintf(n, sizeof n, "%.*s", (int)strcspn(q + 5, "\n"), q + 5); if (trusted(n)) return false; if (send(c->fd, "no\n", 3, MSG_NOSIGNAL) < 0) {} return true; }
    if ( !box_dir(c->pid, d, sizeof d) || !box_is_app(d) || stat(d, &s)) return false; for (int i = 0; i < nknown; i++) if (known[i].id == (unsigned long long)s.st_ino && !trusted(known[i].name)) { if (send(c->fd, "no\n", 3, MSG_NOSIGNAL) < 0) {} return true; } return false; }
static void on_line(Conn *c, char *l) {
    if (!strncmp(l, "hello ", 6)) { snprintf(c->name, sizeof c->name, "%s", l + 6); c->born = ms_(); for (int i = 0; i < NP; i++) if (!strcmp(parts[i].exe, c->name)) { Part *p = &parts[i]; if (p->pid && p->pid != c->pid) return; c->part = p; if (p->pid != c->pid) { p->pid = c->pid; p->mine = false; p->born = 0; } p->up = true; if (p->fell) { healed(p->what, p->exe, ms_() - p->fell, p->hung); p->fell = 0; p->hung = false; } } if (!c->part && fell_test && ms_() - fell_test < 10000) { healed("File manager", c->name, ms_() - fell_test, false); fell_test = 0; } }
    else if (!strncmp(l, "state ", 6)) snprintf(c->state, sizeof c->state, "%s", l + 6); else if (!strcmp(l, "bye")) c->bye = true; else if (!strcmp(l, "pong")) c->asked = false;
    else if (!strncmp(l, "reap ", 5)) { for (int i = 0; i < nc; i++) if (cs[i].pid == atoi(l + 5)) cs[i].bye = true; } else if (!strcmp(l, "heard?")) { if (send(c->fd, "ok\n", 3, MSG_NOSIGNAL) < 0) {} }
    else if (!strncmp(l, "app ", 4)) { char *o = strchr(l + 4, '\t'); if (o) *o++ = 0; snprintf(c->name, sizeof c->name, "%s", l + 4); snprintf(c->own, sizeof c->own, "%s", o ? o : ""); whose(c); c->asked = true; bool ok = apply(c->name, c->own, c->pid, 0); if (krox_ || !ok) answer(c->pid, !krox_ && locks(c->name), c->name, c->own);      /* without the gate at least the lock that needs none */ }
    else if (!strncmp(l, "allow\t", 6) || !strncmp(l, "refuse\t", 7)) { char *a = strchr(l, '\t') + 1, *k = strchr(a, '\t'), key[100]; bool on = *l == 'a'; if (!k) return; *k++ = 0; snprintf(key, sizeof key, "%s", k); if (stranger(c)) return;
        bool ok = rights_set(a, key, on); apply_all(a); char b[400], t[12]; time_t n = time(NULL); strftime(t, sizeof t, "%H:%M:%S", localtime(&n)); snprintf(b, sizeof b, "%s\t%s\t0\t%s\t%s\t%s\tdone\n", t, a, on ? "given" : "taken", key, key); log_("krox-radar", b); if (send(c->fd, ok ? "ok\n" : "no\n", 3, MSG_NOSIGNAL) < 0) {} }
    else if (!strncmp(l, "forget\t", 7)) { if (stranger(c)) return; int n = 0; for (int i = 0; i < nr; i++) if (strcmp(rights[i].app, l + 7)) rights[n++] = rights[i]; bool any = n != nr; nr = n; if (any) { char p[400]; rights_path(p, sizeof p); FILE *f = fopen(p, "we"); for (int i = 0; f && i < nr; i++) fprintf(f, "%s\t%s\t%d\n", rights[i].app, rights[i].key, rights[i].v); if (f) fclose(f); apply_all(l + 7); } if (send(c->fd, "ok\n", 3, MSG_NOSIGNAL) < 0) {} }
    else if (!strncmp(l, "clip\t", 5)) { char *p = strchr(l + 5, '\t'); if (p) { *p++ = 0; radar_line(atoi(l + 5), p, "clip", T("The clipboard, from the background")); } }
}
static void reap(void) { int st, p; while ((p = waitpid(-1, &st, WNOHANG)) > 0) { if (p == gate_pid) { if (WIFEXITED(st) && WEXITSTATUS(st) == 3) no_gate = true; gate_pid = 0; if (gate >= 0) close(gate); gate = -1; gate_start(); for (int i = 0; i < nc; i++) if (cs[i].asked && !cs[i].part && !apply(cs[i].name, cs[i].own, cs[i].pid, 0)) answer(cs[i].pid, locks(cs[i].name), cs[i].name, cs[i].own); } for (int i = 0; i < NP; i++) if (parts[i].pid == p) part_fell(&parts[i]); } }
static int run(void) {
    char sp[300]; struct sockaddr_un a = { .sun_family = AF_UNIX }; guard_path(sp, sizeof sp, "krox-guard"); snprintf(a.sun_path, sizeof a.sun_path, "%s", sp); int t = guard_dial(); if (t >= 0) { fprintf(stderr, "krox-guard: runs already\n"); return 0; } unlink(sp); int ls = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0); if (ls < 0 || bind(ls, (struct sockaddr *)&a, sizeof a) || chmod(sp, 0600) || listen(ls, 32)) { perror("krox-guard"); return 1; }
    if (pipe2(pipe_, O_CLOEXEC | O_NONBLOCK)) return 1; struct sigaction sa = { .sa_handler = on_sig, .sa_flags = SA_RESTART }; sigaction(SIGCHLD, &sa, NULL); sigaction(SIGTERM, &sa, NULL); sigaction(SIGHUP, &sa, NULL); signal(SIGPIPE, SIG_IGN); rights_read(); gate_start(); if (krox_) radar = open("/dev/krox-radar", O_RDONLY | O_NONBLOCK | O_CLOEXEC); else { note = inotify_init1(IN_NONBLOCK | IN_CLOEXEC); inotify_add_watch(note, "/run/krox", IN_CLOSE_WRITE); }
    /* a guard that fell itself finds its parts alive: they call within a second */
    char lp[300], lb[40]; guard_path(lp, sizeof lp, "krox-guard.pid"); bool second = box_get(lp, lb, sizeof lb) > 0 && getenv("DISPLAY") && strstr(lb, getenv("DISPLAY")); char me[60]; snprintf(me, sizeof me, "%d %s\n", (int)getpid(), getenv("DISPLAY") ? getenv("DISPLAY") : ""); int o = open(lp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600); if (o >= 0) { if (write(o, me, strlen(me)) < 0) {} close(o); }
    double from = ms_(); for (int i = 0; i < NP; i++) { if (second) parts[i].again = from + 1600; else part_start(&parts[i]); } if (second) healed("The guard itself", "krox-guard", 0, false); double beat = from + HB; static char rb[8192]; static size_t rn;
    while (!ending) {
        struct pollfd p[MAXC + 5]; p[0] = (struct pollfd){ pipe_[0], POLLIN, 0 }; p[1] = (struct pollfd){ ls, POLLIN, 0 }; p[2] = (struct pollfd){ gate, POLLIN, 0 }; p[3] = (struct pollfd){ radar, POLLIN, 0 }; p[4] = (struct pollfd){ note, POLLIN, 0 }; int n0 = nc; for (int i = 0; i < nc; i++) p[5 + i] = (struct pollfd){ cs[i].fd, POLLIN, 0 };
        double now = ms_(), w = beat - now; for (int i = 0; i < NP; i++) if (parts[i].again && parts[i].again - now < w) w = parts[i].again - now; int r = poll(p, (nfds_t)(5 + n0), w < 0 ? 0 : (int)w + 1); if (r < 0) continue; now = ms_();
        if (p[0].revents) { char c[64]; ssize_t k = read(pipe_[0], c, sizeof c); for (ssize_t i = 0; i < k; i++) if (c[i] != SIGCHLD) ending = true; }
        for (int i = n0 - 1; i >= 0; i--) if (p[5 + i].revents) { Conn *c = &cs[i]; ssize_t k = recv(c->fd, c->b + c->n, sizeof c->b - 1 - c->n, MSG_DONTWAIT); if (k <= 0) { if (k < 0 && (errno == EAGAIN || errno == EINTR)) continue; drop(i); continue; } c->n += (size_t)k; c->b[c->n] = 0; char *s = c->b, *e; while ((e = strchr(s, '\n'))) { *e = 0; char *l = s; s = e + 1; size_t left = c->n; on_line(c, l); c->n = left; } c->n = strlen(s); memmove(c->b, s, c->n + 1); if (c->n > 1100) c->n = 0; }
        reap();
        if (p[1].revents) { int f = accept4(ls, NULL, NULL, SOCK_CLOEXEC); if (f >= 0 && nc == MAXC) close(f); else if (f >= 0) { struct ucred u = { 0 }; socklen_t l = sizeof u; getsockopt(f, SOL_SOCKET, SO_PEERCRED, &u, &l); if (u.uid != getuid()) close(f); else { Conn *c = &cs[nc++]; memset(c, 0, sizeof *c); c->fd = f; c->pid = u.pid; c->born = now; } } }
        if (p[2].revents) { ssize_t k = read(gate, gb + gn, sizeof gb - 1 - gn); if (k > 0) { gn += (size_t)k; lines(gb, &gn, on_gate); if (gn > 8000) gn = 0; } else { close(gate); gate = -1; } }
        if (p[3].revents) { ssize_t k = read(radar, rb + rn, sizeof rb - 1 - rn); if (k > 0) { rn += (size_t)k; lines(rb, &rn, on_radar); } }
        if (p[4].revents) { char b[4096]; while (read(note, b, sizeof b) > 0) {} static long at; FILE *f = fopen("/run/krox/fell", "re"); char l[200]; if (f) { fseek(f, 0, SEEK_END); if (ftell(f) < at) at = 0; fseek(f, at, SEEK_SET); while (fgets(l, sizeof l, f)) { l[strcspn(l, "\n")] = 0; char b2[260]; snprintf(b2, sizeof b2, T("%s crashed; it was started again"), T(l)); toast(T("The system repaired itself"), b2, "", ""); } at = ftell(f); fclose(f); } }
        now = ms_(); for (int i = 0; i < NP; i++) if (parts[i].again && now >= parts[i].again) { if (parts[i].pid && !parts[i].fell) parts[i].again = 0; else part_start(&parts[i]); }
        if (now >= beat) { beat = now + HB; for (int i = 0; i < nc; i++) if (cs[i].part) { if (cs[i].asked) { cs[i].asked = false; cs[i].part->fell = now; cs[i].part->hung = true; kill(cs[i].pid, SIGKILL); } else { cs[i].asked = true; if (send(cs[i].fd, "ping\n", 5, MSG_NOSIGNAL | MSG_DONTWAIT) < 0) {} } } }
    }
    for (int i = 0; i < NP; i++) if (parts[i].pid) kill(parts[i].pid, SIGTERM); unlink(sp); unlink(lp); return 0;
}
/* ================= from outside ================= */
static int ask(const char *m) { int f = guard_dial(); char b[20] = ""; if (f < 0) { fprintf(stderr, "krox-guard: %s\n", T("the guard does not run")); return 1; } if (send(f, m, strlen(m), MSG_NOSIGNAL) < 0) return 1; struct pollfd p = { f, POLLIN, 0 }; if (poll(&p, 1, 3000) > 0 && recv(f, b, sizeof b - 1, 0) < 0) *b = 0; close(f); return strncmp(b, "ok", 2) != 0; }
static int find(const char *exe) { DIR *q = opendir("/proc"); struct dirent *e; int r = 0; while (q && (e = readdir(q))) if (isdigit((unsigned char)*e->d_name)) { char p[64], b[64]; struct stat s; snprintf(p, sizeof p, "/proc/%.20s/comm", e->d_name); if (stat(p, &s) || s.st_uid != getuid() || box_get(p, b, sizeof b) <= 0) continue; b[strcspn(b, "\n")] = 0; if (!strcmp(b, exe) && atoi(e->d_name) != getpid()) r = atoi(e->d_name); } if (q) closedir(q); return r; }
static int crash(const char *who, bool hang) {
    static const struct { const char *n, *exe, *what; } t[] = { { "compositor", "krox-comp", "Compositor" }, { "windows", "krox-wm", "Window manager" }, { "shell", "krox-bar", "Desktop shell" }, { "files", "krox-files", "File manager" }, { "guard", "krox-guard", "The guard itself" } }; int k = 0; while (k < 5 && strcmp(t[k].n, who)) k++; if (k == 5) return -1;
    int pid = 0; if (k == 4) { char p[300], b[40]; guard_path(p, sizeof p, "krox-guard.pid"); box_get(p, b, sizeof b); pid = atoi(b); } else pid = find(t[k].exe); if (!pid || kill(pid, 0)) { printf("%s: %s\n", T(t[k].what), T("does not run")); return 1; }
    char p[300]; guard_path(p, sizeof p, "krox-healed"); struct stat s; long at = stat(p, &s) ? 0 : s.st_size; double t0 = ms_(); kill(pid, hang ? SIGSTOP : SIGSEGV); printf("%s (%d): %s\n", T(t[k].what), pid, T(hang ? "stopped on purpose, waiting for the guard to notice" : "crashed on purpose")); fflush(stdout);
    while (ms_() - t0 < (hang ? 16000 : 8000)) { struct timespec z = { 0, 5000000 }; nanosleep(&z, NULL); if (stat(p, &s) || s.st_size <= at) continue; FILE *f = fopen(p, "re"); char l[300]; if (!f) continue; fseek(f, at, SEEK_SET); while (fgets(l, sizeof l, f)) { double when, ms; char x[100]; if (sscanf(l, "%lf\t%99[^\t]\t%lf", &when, x, &ms) == 3 && !strcmp(x, t[k].exe)) { fclose(f); printf(T("back after %.0f ms, new process %d\n"), k == 4 ? ms_() - t0 : ms, find(t[k].exe)); return 0; } } fclose(f); }
    printf("%s\n", T("did not come back")); return 1;
}
int main(int argc, char **argv) {
    krox_ = box_krox(); snprintf(home, sizeof home, "%s", getenv("HOME") ? getenv("HOME") : "/"); const char *a = argc > 1 ? argv[1] : "";
    if (!strcmp(a, "run")) return run();
    if ((!strcmp(a, "allow") || !strcmp(a, "refuse")) && argc == 4) { char b[400]; snprintf(b, sizeof b, "%s\t%s\t%s\n", a, argv[2], argv[3]); return ask(b); }
    if (!strcmp(a, "forget") && argc == 3) { char b[200]; snprintf(b, sizeof b, "forget\t%.100s\n", argv[2]); return ask(b); }
    if (!strcmp(a, "rights")) { rights_read(); for (int i = 0; i < nr; i++) printf("%-24s %-28s %s\n", rights[i].app, rights[i].key, T(rights[i].v ? "allowed" : "refused")); return 0; }
    if (!strcmp(a, "crash-test")) { int r = crash(argc > 2 ? argv[2] : "compositor", argc > 3 && !strcmp(argv[3], "hang")); if (r >= 0) return r; }
    fprintf(stderr, "krox-guard run | allow APP KEY | refuse APP KEY | rights | crash-test compositor|windows|shell|files|guard [hang]\n"); return 2;
}
