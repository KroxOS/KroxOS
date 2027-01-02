/* krox-wifi run: keeps the computer on the network. One loop for the card, for packets of the kernel, and for those who ask over a socket.
   Known networks lie in a file only the user can read; not the password is kept but the key it became, which opens this one network and nothing else. */
#include "all.h"
#include "krox.h"
#include <fcntl.h>
#include <poll.h>
#include <stdarg.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include <signal.h>
extern volatile sig_atomic_t stop;
#define SOCK "/run/krox-wifi"
static const char *book(void) { const char *p = getenv("KROX_WIFI_BOOK"); return p ? p : "/home/krox/.config/krox/wifi"; } typedef struct { char key[65], name[33]; } Known; static Known known[32]; static int nknown;
static void book_read(void) { nknown = 0; FILE *f = fopen(book(), "re"); char l[160]; while (f && nknown < 32 && fgets(l, sizeof l, f)) { l[strcspn(l, "\n")] = 0; char *s = strchr(l, ' '); if (!s || s - l > 64 || strlen(s + 1) > 32 || !s[1]) continue; *s = 0; Known *k = &known[nknown++]; snprintf(k->key, sizeof k->key, "%s", strcmp(l, "-") ? l : ""); snprintf(k->name, sizeof k->name, "%s", s + 1); } if (f) fclose(f); }
static void book_write(void) { char t[300]; snprintf(t, sizeof t, "%s.new", book()); unlink(t); int d = open(t, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600); if (d < 0) { perror(t); return; } FILE *f = fdopen(d, "w"); for (int i = 0; i < nknown; i++) fprintf(f, "%s %s\n", known[i].key[0] ? known[i].key : "-", known[i].name); struct stat s; char p[300]; snprintf(p, sizeof p, "%s", book()); *strrchr(p, '/') = 0; if (!stat(p, &s) && fchown(d, s.st_uid, s.st_gid)) {} fflush(f); fsync(d); fclose(f); if (rename(t, book())) perror(book()); }
static Known *find(const char *n) { for (int i = 0; i < nknown; i++) if (!strcmp(known[i].name, n)) return &known[i]; return NULL; }
static void keep(const char *n) { if (strchr(n, '\n')) return; Known k = { 0 }, *o = find(n); snprintf(k.name, sizeof k.name, "%s", n); snprintf(k.key, sizeof k.key, "%s", join_psk); if (o) { memmove(known + 1, known, (size_t)(o - known) * sizeof *known); } else { if (nknown == 32) nknown--; memmove(known + 1, known, (size_t)nknown * sizeof *known); nknown++; } known[0] = k; book_write(); }
static int join_it(const char *n, const char *pw) { host_net(false, NULL); int r = wifi_join(n, pw); if (!r) { if (host_net(true, vif->addr)) printf("the kernel keeps its other network\n"); net_got = host_in; } return r; }
/* ---- those who ask ---- */
static int ear = -1, who = -1; static char q[256]; static int qn; static u64 who_at; static bool want_scan, left; static char want_join[40], want_pw[72];
static void tell(const char *f, ...) { char b[400]; va_list a; va_start(a, f); int n = vsnprintf(b, sizeof b, f, a); va_end(a); if (who >= 0 && send(who, b, (size_t)min(n, (int)sizeof b - 1), MSG_NOSIGNAL | MSG_DONTWAIT) < 0) {} } static void bye(void) { if (who >= 0) close(who); who = -1; qn = 0; memset(q, 0, sizeof q); host_ear = ear; }
static void listing(void) { for (int i = 0; i < nnet; i++) { Net *x = &nets[i]; if (!x->n || strpbrk((char *)x->ssid, "\n\t")) continue; int s = min(100, max(0, 2 * (x->sig + 100))); bool dup = false; for (int j = 0; j < nnet; j++) dup |= j != i && nets[j].n == x->n && !memcmp(nets[j].ssid, x->ssid, x->n) && (nets[j].sig > x->sig || (nets[j].sig == x->sig && j < i)); if (!dup) tell("%d\t%d\t%s\t%d\t%s\n", wifi_on() && !strcmp(wifi_ssid, (char *)x->ssid), s, x->sec, find((char *)x->ssid) != NULL, x->ssid); } }
static void hear(void) {
    if (who < 0) { who = accept4(ear, NULL, NULL, SOCK_CLOEXEC | SOCK_NONBLOCK); if (who >= 0) { who_at = now_us(); host_ear = who; } return; } ssize_t n = recv(who, q + qn, sizeof q - 1 - (size_t)qn, 0); if (n == 0 || (n < 0 && errno != EAGAIN)) { bye(); return; } if (n > 0) qn += (int)n; q[qn] = 0; char *e = strchr(q, '\n'); if (!e) { if (qn == sizeof q - 1 || now_us() - who_at > 3000000) bye(); return; } *e = 0; char *p = e + 1;
    if (!strcmp(q, "list")) { listing(); bye(); } else if (!strcmp(q, "state")) { if (wifi_on()) tell("on\t%d\t%s\n", min(100, max(0, 2 * (wifi_sig + 100))), wifi_ssid); else tell("off\t0\t%s\n", wifi_why); bye(); } else if (!strcmp(q, "scan")) want_scan = true; else if (!strcmp(q, "leave")) { left = true; host_net(false, NULL); wifi_leave("leaving"); bye(); } else if (!strncmp(q, "forget ", 7)) { Known *k = find(q + 7); if (k) { memmove(k, k + 1, (size_t)(known + nknown - k - 1) * sizeof *k); nknown--; book_write(); } tell("ok\n"); bye(); }
    else if (!strncmp(q, "join ", 5)) { char *z = strchr(p, '\n'); if (!z) { *e = '\n'; if (qn == sizeof q - 1 || now_us() - who_at > 3000000) bye(); return; } *z = 0; snprintf(want_join, sizeof want_join, "%.32s", q + 5); snprintf(want_pw, sizeof want_pw, "%.70s", p); } else { tell("?\n"); bye(); }
}
static void ears(void) { struct pollfd p = { who >= 0 ? who : ear, POLLIN, 0 }; if (!*want_join && !want_scan && poll(&p, 1, 0) > 0) hear(); else if (who >= 0 && !*want_join && !want_scan && now_us() - who_at > 3000000) bye(); }
static void packets(void) { if (!wifi_on()) return; u8 b[1600]; for (int i = 0; i < 64; i++) { int n = host_out(b, sizeof b); if (n <= 0) break; net_send(b, (unsigned)n); } }
int serve(void) {
    struct sockaddr_un a = { .sun_family = AF_UNIX, .sun_path = SOCK }; unlink(SOCK); ear = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0); if (ear < 0 || bind(ear, (void *)&a, sizeof a) || listen(ear, 8)) { perror(SOCK); return 1; } if (chown(SOCK, 0, 1000) || chmod(SOCK, 0660)) perror(SOCK); host_ear = ear; book_read(); u64 look = 0; int tries = 0; bool was = false;
    wifi_scan(); while (!stop) {
        u64 n = now_us(); host_rest = was ? 20000 : 50000; loop_once(n + host_rest); host_rest = 2000; wifi_step(); packets(); ears();
        if (was && !wifi_on()) { was = false; host_net(false, NULL); look = now_us() + 1000000; tries = 0; } 
        if (want_scan) { wifi_scan(); listing(); want_scan = false; bye(); }
        if (*want_join) { Known *k = find(want_join); const char *pw = *want_pw ? want_pw : k ? k->key : ""; if (wifi_on() && !strcmp(wifi_ssid, want_join)) tell("ok\n"); else { bool there = false; for (int i = 0; i < nnet; i++) there |= !strcmp((char *)nets[i].ssid, want_join); if (!there) { host_net(false, NULL); wifi_leave("leaving"); wifi_scan(); } int r = join_it(want_join, pw); if (!r) { keep(want_join); left = false; was = true; tell("ok\n"); } else { was = false; look = now_us() + 15000000; tell("no\t%s\n", wifi_why); } } memset(want_pw, 0, sizeof want_pw); *want_join = 0; bye(); }
        if (!wifi_on() && !left && nknown && now_us() >= look && who < 0) { if (tries) wifi_scan(); int best = -1; for (int i = 0; i < nnet; i++) if (find((char *)nets[i].ssid) && (best < 0 || nets[i].sig > nets[best].sig)) best = i; if (best >= 0) { char name[33]; snprintf(name, sizeof name, "%s", nets[best].ssid); if (!join_it(name, find(name)->key)) was = true; } tries++; look = now_us() + (u64)min(60, 5 * tries) * 1000000; }
    }
    host_net(false, NULL); wifi_leave("leaving"); unlink(SOCK); return 0;
}
int ask(int c, char **v) {
    if (c < 1) return 1; char m[300]; int n = snprintf(m, sizeof m, "%s%s%s\n", v[0], c > 1 ? " " : "", c > 1 ? v[1] : ""); if (n >= 200 || strchr(c > 1 ? v[1] : "", '\n')) return 1; if (!strcmp(v[0], "join")) { char p[80] = ""; if (!fgets(p, sizeof p, stdin)) *p = 0; p[strcspn(p, "\r\n")] = 0; n += snprintf(m + n, sizeof m - (size_t)n, "%s\n", p); memset(p, 0, sizeof p); }
    struct sockaddr_un a = { .sun_family = AF_UNIX, .sun_path = SOCK }; int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0); if (s < 0 || connect(s, (void *)&a, sizeof a)) return 3; if (send(s, m, (size_t)n, MSG_NOSIGNAL) != n) return 3; memset(m, 0, sizeof m); char b[4096]; ssize_t r; bool no = false, first = true; while ((r = recv(s, b, sizeof b, 0)) > 0) { if (first && !strncmp(b, "no\t", 3)) no = true; first = false; fwrite(b, 1, (size_t)r, stdout); } return no ? 4 : first && !strcmp(v[0], "join") ? 3 : 0;
}
