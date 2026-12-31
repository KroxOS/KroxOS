/* What each app really takes: processor, memory, disk and network, read from the kernel. Only while somebody looks. */
#include <linux/inet_diag.h>
#include <linux/netlink.h>
#include <linux/rtnetlink.h>
#include <linux/sock_diag.h>
#include <linux/tcp.h>
#include <netinet/in.h>
#include <sys/socket.h>
typedef struct { char name[64], icon[200]; char pids[700]; int n, lead; double cpu, kb, disk, net; unsigned long long ticks, rw, bytes; bool sys, seen; BoxInfo box; Window win; } Use;
static Use use[128]; static int nuse; static double cpu_all, cpu_core[64]; static int ncore; static double use_t;
static void read_cores(void) {
    static unsigned long long last[65][2]; FILE *f = fopen("/proc/stat", "r"); char l[256]; int i = 0; ncore = 0;
    while (f && fgets(l, sizeof l, f) && !strncmp(l, "cpu", 3) && i < 65) { unsigned long long v[8] = { 0 }, t = 0; sscanf(l + (isdigit((unsigned char)l[3]) ? 4 : 3) + (l[3] != ' ' && isdigit((unsigned char)l[4]) ? 1 : 0), "%llu %llu %llu %llu %llu %llu %llu %llu", v, v + 1, v + 2, v + 3, v + 4, v + 5, v + 6, v + 7); for (int j = 0; j < 8; j++) t += v[j]; unsigned long long idle = v[3] + v[4], dt = t - last[i][0], di = idle - last[i][1]; double u = last[i][0] && dt ? 1 - (double)di / (double)dt : 0; u = u < 0 ? 0 : u > 1 ? 1 : u; if (!i) cpu_all = u; else { cpu_core[i - 1] = u; ncore = i; } last[i][0] = t; last[i][1] = idle; i++; }
    if (f) fclose(f);
}
/* Bytes of every TCP connection, asked from the kernel (sock_diag), by the number of the socket. */
typedef struct { unsigned ino; unsigned long long b; } SockB; static SockB sockb[2048]; static int nsockb;
static void read_socks(void) {
    nsockb = 0; if (box_krox()) return; int s = socket(AF_NETLINK, SOCK_DGRAM | SOCK_CLOEXEC, NETLINK_SOCK_DIAG); if (s < 0) return; struct timeval tv = { 0, 200000 }; setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv); static char b[65536];
    for (int fam = 0; fam < 2; fam++) {
        struct { struct nlmsghdr h; struct inet_diag_req_v2 r; } q = { { sizeof q, SOCK_DIAG_BY_FAMILY, NLM_F_REQUEST | NLM_F_DUMP, 0, 0 }, { .sdiag_family = fam ? AF_INET6 : AF_INET, .sdiag_protocol = IPPROTO_TCP, .idiag_ext = 1 << (INET_DIAG_INFO - 1), .idiag_states = ~0u } }; if (send(s, &q, sizeof q, 0) < 0) break;
        for (bool more = true; more;) { ssize_t n = recv(s, b, sizeof b, 0); if (n <= 0) break; for (struct nlmsghdr *h = (void *)b; NLMSG_OK(h, (unsigned)n); h = NLMSG_NEXT(h, n)) { if (h->nlmsg_type == NLMSG_DONE || h->nlmsg_type == NLMSG_ERROR) { more = false; break; } struct inet_diag_msg *m = NLMSG_DATA(h); if (nsockb >= 2048) break; int len = (int)(h->nlmsg_len - NLMSG_LENGTH(sizeof *m)); for (struct rtattr *a = (void *)(m + 1); RTA_OK(a, len); a = RTA_NEXT(a, len)) if (a->rta_type == INET_DIAG_INFO && (size_t)RTA_PAYLOAD(a) >= offsetof(struct tcp_info, tcpi_bytes_received) + 8) { struct tcp_info *i = RTA_DATA(a); sockb[nsockb++] = (SockB){ m->idiag_inode, i->tcpi_bytes_acked + i->tcpi_bytes_received }; } } }
    }
    close(s);
}
static unsigned long long net_of(int pid) {
    char p[80], l[80]; if (box_krox()) { char b[1024]; snprintf(p, sizeof p, "/proc/%d/krox", pid); if (box_get(p, b, sizeof b) <= 0) return 0; char *s = strstr(b, "\nnetwork_bytes "); return s ? strtoull(s + 15, NULL, 10) : 0; }
    if (!nsockb) return 0; snprintf(p, sizeof p, "/proc/%d/fd", pid); DIR *q = opendir(p); struct dirent *e; unsigned long long r = 0; while (q && (e = readdir(q))) { char f[400]; snprintf(f, sizeof f, "%s/%s", p, e->d_name); ssize_t n = readlink(f, l, sizeof l - 1); if (n < 9 || strncmp(l, "socket:[", 8)) continue; l[n] = 0; unsigned ino = (unsigned)strtoul(l + 8, NULL, 10); for (int i = 0; i < nsockb; i++) if (sockb[i].ino == ino) { r += sockb[i].b; break; } } if (q) closedir(q); return r;
}
/* The app a process belongs to: its cgroup (Linux) or its box, else its oldest ancestor that has a window or stands under the shell. */
typedef struct { int pid, pp; char comm[32]; unsigned long long t; long rss; bool mine; } P1;
static bool sys_name(const char *c) { static const char *v[] = { "Xorg", "krox-wm", "krox-bar", "krox-comp", "krox-guard", "krox-session", "krox-desk", "krox-x", "krox-update", "krox-splash", "startx", "xinit", "bash", "sh", "init", "sleep", "dbus-daemon", "pipewire", "wireplumber", "dconf-service", "systemd", "krox-preload" }; for (size_t i = 0; i < sizeof v / sizeof *v; i++) if (!strncmp(c, v[i], 15)) return true; return false; }
static int by_use(const void *a, const void *b) { const Use *x = a, *y = b; double p = x->cpu * 40 + x->kb / 1024 + (x->box.frozen ? 1e6 : 0), q = y->cpu * 40 + y->kb / 1024 + (y->box.frozen ? 1e6 : 0); return p < q ? 1 : p > q ? -1 : strcmp(x->name, y->name); }
static void read_use(void) {
    static P1 ps[1024]; int np = 0; DIR *q = opendir("/proc"); struct dirent *e; uid_t me = getuid(); double t = now_ms(), dt = (t - use_t) / 1000; use_t = t; read_socks(); long hz = sysconf(_SC_CLK_TCK), pg = sysconf(_SC_PAGESIZE) / 1024;
    while (q && (e = readdir(q)) && np < 1024) { if (!isdigit((unsigned char)e->d_name[0])) continue; char p[300], b[600]; struct stat st; snprintf(p, sizeof p, "/proc/%s/stat", e->d_name); if (stat(p, &st) || box_get(p, b, sizeof b) <= 0) continue; char *o = strchr(b, '('), *c = strrchr(b, ')'); if (!o || !c) continue; *c = 0; P1 *x = &ps[np]; x->pid = atoi(e->d_name); snprintf(x->comm, sizeof x->comm, "%s", o + 1); unsigned long long u = 0, k = 0; x->rss = 0; if (sscanf(c + 2, "%*c %d %*d %*d %*d %*d %*u %*u %*u %*u %*u %llu %llu %*d %*d %*d %*d %*d %*d %*u %*u %ld", &x->pp, &u, &k, &x->rss) < 4) continue; x->t = u + k; x->mine = st.st_uid == me; if (x->rss) np++; }
    if (q) closedir(q);
    static Use old[128]; int no = nuse; memcpy(old, use, sizeof old); nuse = 0;
    for (int i = 0; i < np; i++) {
        P1 *x = &ps[i]; if (!x->mine || sys_name(x->comm)) continue; int lead = x->pid; Window lw = None; const char *cls = "";
        for (int hop = 0, at = x->pid; hop < 32; hop++) { bool win = false; for (int w = 0; w < nwin; w++) if (wins[w].pid == at) { win = true; lw = wins[w].w; cls = wins[w].cls; } P1 *me_ = NULL; for (int j = 0; j < np; j++) if (ps[j].pid == at) { me_ = &ps[j]; break; } if (!me_) break; if (sys_name(me_->comm) && strcmp(me_->comm, "bash") && strcmp(me_->comm, "sh")) break; lead = at; if (win) break; at = me_->pp; if (at <= 1) break; }
        Use *u = NULL; for (int j = 0; j < nuse; j++) if (use[j].lead == lead) u = &use[j];
        if (!u) { if (nuse >= 128) continue; u = &use[nuse++]; memset(u, 0, sizeof *u); u->lead = lead; u->win = lw; const char *nm = x->comm; for (int j = 0; j < np; j++) if (ps[j].pid == lead) nm = ps[j].comm; snprintf(u->name, sizeof u->name, "%s", nm); snprintf(u->icon, sizeof u->icon, "krox-exe"); for (int j = 0; j < napp; j++) { char f[96]; snprintf(f, sizeof f, "%s", apps[j].file); char *dot = strstr(f, ".desktop"); if (dot) *dot = 0; if ((*cls && !strcasecmp(f, cls)) || !strncmp(apps[j].exec, nm, strlen(nm)) || (strlen(nm) > 4 && strstr(apps[j].exec, nm))) { snprintf(u->name, sizeof u->name, "%.60s", apps[j].name); snprintf(u->icon, sizeof u->icon, "%s", apps[j].icon); break; } } u->box = box_info(lead); }
        size_t l = strlen(u->pids); if (l + 12 < sizeof u->pids) snprintf(u->pids + l, sizeof u->pids - l, "%d ", x->pid); u->n++; u->ticks += x->t; char p[80], b[8192]; snprintf(p, sizeof p, "/proc/%d/smaps_rollup", x->pid); double kb = (double)(x->rss * pg); if (box_get(p, b, sizeof b) > 0) { char *s = strstr(b, "\nPss:"); if (s) kb = atof(s + 5); } u->kb += kb;
        snprintf(p, sizeof p, "/proc/%d/io", x->pid); if (box_get(p, b, sizeof b) > 0) { char *s = strstr(b, "read_bytes:"); if (s) u->rw += strtoull(s + 11, NULL, 10); s = strstr(b, "\nwrite_bytes:"); if (s) u->rw += strtoull(s + 13, NULL, 10); } u->bytes += net_of(x->pid);
    }
    for (int i = 0; i < nuse; i++) for (int j = 0; j < no; j++) if (old[j].lead == use[i].lead && dt > 0 && dt < 10) { Use *u = &use[i]; u->cpu = u->ticks >= old[j].ticks ? (double)(u->ticks - old[j].ticks) / (double)hz / dt * 100 / (ncore ? ncore : 1) : 0; u->disk = u->rw >= old[j].rw ? (double)(u->rw - old[j].rw) / dt : 0; u->net = u->bytes >= old[j].bytes ? (double)(u->bytes - old[j].bytes) / dt : 0; }
    qsort(use, (size_t)nuse, sizeof *use, by_use);
}
static const char *rate(double b, char *o, size_t n) { if (b < 1) snprintf(o, n, "0"); else if (b < 1024 * 1000) snprintf(o, n, "%.0f KB/s", ceil(b / 1024)); else snprintf(o, n, "%.1f MB/s", b / 1048576); return o; }
