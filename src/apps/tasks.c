/* krox-tasks: what is running, how much it takes, a hand on the tap of each app, who started whom, and the time machine. */
#define _GNU_SOURCE
#include <ctype.h>
#include <math.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "theme.h"
#include "../common/box.h"
enum { C_NAME, C_RAM, C_CPU, C_PIDS, C_KB, C_PCT, C_SYS, C_LIM, C_ICE, NCOL };
typedef struct { char *name; GString *pids; double kb, cpu; gboolean sys; BoxInfo box; } Task;
static GtkWidget *win, *tree, *plot, *stack, *ptree, *footer, *endb, *iceb, *limb; static GtkListStore *store; static GtkTreeStore *pstore; static GtkTreeModel *filt; static GHashTable *last; static double last_total; static gboolean all;

/* ---- the last three minutes ---- */
enum { HIST = 120, MAXC = 64 }; static double h_ram[HIST], h_cpu[HIST], h_core[MAXC][HIST]; static int hn, ncore; static char t_ram[80], t_cpu[80];
static void push(double *h, double v) { memmove(h, h + 1, (HIST - 1) * sizeof *h); h[HIST - 1] = v; }
static void hex(cairo_t *k, unsigned c, double a) { cairo_set_source_rgba(k, (c >> 16 & 255) / 255., (c >> 8 & 255) / 255., (c & 255) / 255., a); }
static void curve(cairo_t *k, const double *h, double x, double y, double w, double hh, unsigned c, double fill) { double step = w / (HIST - 1); for (int pass = fill > 0 ? 0 : 1; pass < 2; pass++) { cairo_new_path(k); double px = x, py = y + hh - h[0] * hh; cairo_move_to(k, px, py); for (int i = 1; i < HIST; i++) { double nx = x + i * step, ny = y + hh - h[i] * hh; cairo_curve_to(k, px + step / 2, py, px + step / 2, ny, nx, ny); px = nx; py = ny; } if (!pass) { cairo_line_to(k, x + w, y + hh); cairo_line_to(k, x, y + hh); cairo_close_path(k); cairo_pattern_t *g = cairo_pattern_create_linear(0, y, 0, y + hh); double R = (c >> 16 & 255) / 255., G = (c >> 8 & 255) / 255., B = (c & 255) / 255.; cairo_pattern_add_color_stop_rgba(g, 0, R, G, B, fill); cairo_pattern_add_color_stop_rgba(g, 1, R, G, B, 0.02); cairo_set_source(k, g); cairo_fill(k); cairo_pattern_destroy(g); } else { hex(k, c, fill > 0 ? 1 : .45); cairo_set_line_width(k, fill > 0 ? 2 : 1); cairo_stroke(k); } } }
static void word(cairo_t *k, const char *s, double x, double y, double size, bool bold, unsigned c) { PangoLayout *l = pango_cairo_create_layout(k); PangoFontDescription *d = pango_font_description_new(); pango_font_description_set_family(d, "Barlow Semi Condensed"); pango_font_description_set_weight(d, bold ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_MEDIUM); pango_font_description_set_absolute_size(d, size * PANGO_SCALE); pango_layout_set_font_description(l, d); pango_font_description_free(d); pango_layout_set_text(l, s, -1); hex(k, c, 1); cairo_move_to(k, x, y); pango_cairo_show_layout(k, l); g_object_unref(l); }
static void card(cairo_t *k, double x, double y, double w, double h, double r, unsigned fill, unsigned line) { cairo_new_path(k); cairo_arc(k, x + w - r, y + r, r, -G_PI / 2, 0); cairo_arc(k, x + w - r, y + h - r, r, 0, G_PI / 2); cairo_arc(k, x + r, y + h - r, r, G_PI / 2, G_PI); cairo_arc(k, x + r, y + r, r, G_PI, 1.5 * G_PI); cairo_close_path(k); hex(k, fill, 1); cairo_fill_preserve(k); hex(k, line, 1); cairo_set_line_width(k, 1); cairo_stroke(k); }
static gboolean on_plot(GtkWidget *w, cairo_t *k, gpointer u) {
    (void)u; const Theme *t = krox_look().t; double W = gtk_widget_get_allocated_width(w), H = gtk_widget_get_allocated_height(w), cw = (W - 48) / 2; for (int i = 0; i < 2; i++) { double x = 16 + i * (cw + 16) + .5, y = 14.5, h = H - 20; card(k, x, y, cw, h, 12, t->panel, t->line); cairo_save(k); cairo_rectangle(k, x + 1, y + 1, cw - 2, h - 2); cairo_clip(k); if (i) for (int c = 0; c < ncore; c++) curve(k, h_core[c], x + 1, y + 44, cw - 2, h - 50, t->muted, 0); curve(k, i ? h_cpu : h_ram, x + 1, y + 44, cw - 2, h - 50, t->accent, .35); cairo_restore(k); word(k, i ? T("Processor") : "RAM", x + 14, y + 9, 13, false, t->muted); word(k, i ? t_cpu : t_ram, x + 14 + (i ? 70 : 44), y + 5, 18, true, t->text); } return FALSE;
}
static double field_kb(const char *s, const char *k) { const char *p = strstr(s, k); return p ? strtod(p + strlen(k), NULL) : 0; }
/* The name a person knows it by, and whether it is part of the system. */
static char *friendly(int pid, const char *comm, uid_t uid, gboolean *sys) {
    static const char *known[][2] = { { "krox-files", "Files" }, { "krox-term", "Terminal" }, { "krox-settings", "Settings" }, { "krox-tasks", "Task manager" }, { "brave", "Brave" }, { "Xorg", "*Screen" }, { "krox-", "*Desktop" }, { "pipewire", "*Sound" }, { "wireplumber", "*Sound" }, { "NetworkManager", "*Internet" }, { "wpa_supplicant", "*Internet" } };
    char p[64], *cmd = NULL; gsize n = 0; snprintf(p, sizeof p, "/proc/%d/cmdline", pid); g_file_get_contents(p, &cmd, &n, NULL); char *arg0 = cmd && n ? cmd : (char *)""; char *r = NULL; *sys = uid != getuid();
    char *low = g_ascii_strdown(arg0, -1);
    if (g_str_has_suffix(low, ".exe") || strstr(comm, "wineserver") || strstr(comm, "winedevice")) {
        static const char *part[] = { "services.exe", "winedevice.exe", "plugplay.exe", "svchost.exe", "explorer.exe", "rpcss.exe", "start.exe", "conhost.exe", "wineserver", "winemenubuilder.exe", "tabtip.exe" }; gboolean in = FALSE;
        for (gsize i = 0; i < G_N_ELEMENTS(part); i++) in |= strstr(low, part[i]) || strstr(comm, part[i]);
        if (in) r = g_strdup(T("Windows support (closes by itself)")); else { char *b = strrchr(arg0, '\\'), *c = strrchr(arg0, '/'); r = g_strdup(b ? b + 1 : c ? c + 1 : arg0); }
    }
    for (gsize i = 0; !r && i < G_N_ELEMENTS(known); i++) if (g_str_has_prefix(comm, known[i][0])) { *sys = known[i][1][0] == '*'; r = g_strdup(T(known[i][1] + *sys)); }
    if (!r) { static const char *own[] = { "bash", "nano", "htop", "python3", "curl", "apt" }; gboolean mine = FALSE; for (gsize i = 0; i < G_N_ELEMENTS(own); i++) mine |= !strcmp(comm, own[i]); if (!mine) *sys = *sys || !strncmp(arg0, "/usr/", 5) || !strncmp(arg0, "/lib", 4) || !strchr(arg0, '/'); r = g_strdup(comm); }
    g_free(low); g_free(cmd); return r;
}
static void on_sel(GtkTreeSelection *s, gpointer u);
/* What the kernel holds this app to, in words. */
static char *limits(const BoxInfo *b) { GString *s = g_string_new(b->frozen ? T("Stopped") : ""); if (b->mem) g_string_append_printf(s, "%s%lld MB", s->len ? ", " : "", b->mem >> 20); if (b->cpu) g_string_append_printf(s, "%s%%%d", s->len ? ", " : "", b->cpu); if (b->boxed && !b->net) g_string_append_printf(s, "%s%s", s->len ? ", " : "", T("offline")); return g_string_free(s, FALSE); }
/* ---- who started whom ---- */
typedef struct { int pid, pp; double kb, cpu; char name[40]; gboolean ice, mine; } Proc; enum { P_NAME, P_PID, P_RAM, P_CPU, P_LIM, P_SEEN, PCOL }; static GHashTable *prow; static int round_;
static void grow_one(GArray *ps, Proc *x, int deep) {
    GtkTreeIter it, up; GtkTreeRowReference *r = g_hash_table_lookup(prow, GINT_TO_POINTER(x->pid)), *pr = g_hash_table_lookup(prow, GINT_TO_POINTER(x->pp)); GtkTreePath *p = r ? gtk_tree_row_reference_get_path(r) : NULL; if (p) { gtk_tree_model_get_iter(GTK_TREE_MODEL(pstore), &it, p); gtk_tree_path_free(p); } else { p = pr ? gtk_tree_row_reference_get_path(pr) : NULL; if (p) { gtk_tree_model_get_iter(GTK_TREE_MODEL(pstore), &up, p); gtk_tree_path_free(p); gtk_tree_store_append(pstore, &it, &up); } else gtk_tree_store_append(pstore, &it, NULL); p = gtk_tree_model_get_path(GTK_TREE_MODEL(pstore), &it); g_hash_table_insert(prow, GINT_TO_POINTER(x->pid), gtk_tree_row_reference_new(GTK_TREE_MODEL(pstore), p)); gtk_tree_path_free(p); }
    char a[32], b[32], pd[16]; snprintf(a, sizeof a, "%.0f MB", x->kb / 1024); snprintf(b, sizeof b, x->cpu < .5 ? "" : "%%%.0f", x->cpu); snprintf(pd, sizeof pd, "%d", x->pid); BoxInfo bi = box_info(x->pid); char *li = limits(&bi); gtk_tree_store_set(pstore, &it, P_NAME, x->name, P_PID, pd, P_RAM, a, P_CPU, b, P_LIM, li, P_SEEN, round_, -1); g_free(li);
    if (deep < 40) for (guint i = 0; i < ps->len; i++) { Proc *c = &g_array_index(ps, Proc, i); if (c->pp == x->pid && c->pid != x->pid) grow_one(ps, c, deep + 1); }
}
static gboolean prune(GtkTreeIter *it) { int seen; char *pd; gboolean more = TRUE; while (more) { gtk_tree_model_get(GTK_TREE_MODEL(pstore), it, P_SEEN, &seen, P_PID, &pd, -1); int pid = atoi(pd); g_free(pd); if (seen != round_) { g_hash_table_remove(prow, GINT_TO_POINTER(pid)); more = gtk_tree_store_remove(pstore, it); continue; } GtkTreeIter k; if (gtk_tree_model_iter_children(GTK_TREE_MODEL(pstore), &k, it)) prune(&k); more = gtk_tree_model_iter_next(GTK_TREE_MODEL(pstore), it); } return TRUE; }
static void grow(GArray *ps) {
    if (!ptree || !gtk_widget_get_mapped(ptree)) return; if (!prow) prow = g_hash_table_new_full(NULL, NULL, NULL, (GDestroyNotify)gtk_tree_row_reference_free); round_++; gboolean first = round_ == 1;
    for (guint i = 0; i < ps->len; i++) { Proc *x = &g_array_index(ps, Proc, i); gboolean top = TRUE; for (guint k = 0; k < ps->len; k++) top &= g_array_index(ps, Proc, k).pid != x->pp; if (top) grow_one(ps, x, 0); } GtkTreeIter it; if (gtk_tree_model_get_iter_first(GTK_TREE_MODEL(pstore), &it)) prune(&it); if (first) gtk_tree_view_expand_all(GTK_TREE_VIEW(ptree));
}
static void task_free(gpointer p) { Task *t = p; g_free(t->name); g_string_free(t->pids, TRUE); g_free(t); }
static gboolean refresh(gpointer u) {
    (void)u; char *s = NULL; double total = 0, idle = 0, cores = sysconf(_SC_NPROCESSORS_ONLN);
    if (g_file_get_contents("/proc/stat", &s, NULL, NULL)) { double v[8] = { 0 }; sscanf(s, "cpu %lf %lf %lf %lf %lf %lf %lf %lf", v, v + 1, v + 2, v + 3, v + 4, v + 5, v + 6, v + 7); for (int i = 0; i < 8; i++) total += v[i]; idle = v[3] + v[4]; static double ot[MAXC], oi[MAXC]; ncore = 0; for (char *l = strstr(s, "\ncpu"); l && ncore < MAXC; l = strstr(l + 1, "\ncpu")) { double c[8] = { 0 }; if (sscanf(l + 4, "%*d %lf %lf %lf %lf %lf %lf %lf %lf", c, c + 1, c + 2, c + 3, c + 4, c + 5, c + 6, c + 7) < 4) break; double tt = 0, ii = c[3] + c[4]; for (int i = 0; i < 8; i++) tt += c[i]; push(h_core[ncore], tt > ot[ncore] && ot[ncore] > 0 ? CLAMP(1 - (ii - oi[ncore]) / (tt - ot[ncore]), 0, 1) : 0); ot[ncore] = tt; oi[ncore++] = ii; } if (ncore == 1) ncore = 0; g_free(s); s = NULL; }
    static double lidle; double dt = total - last_total, busy = last_total && dt > 0 ? 1 - (idle - lidle) / dt : 0; lidle = idle; busy = CLAMP(busy, 0, 1);
    if (g_file_get_contents("/proc/meminfo", &s, NULL, NULL)) { double t = field_kb(s, "MemTotal:"), a = field_kb(s, "MemAvailable:"); snprintf(t_ram, sizeof t_ram, T("%.0f MB of %.0f MB"), (t - a) / 1024, t / 1024); push(h_ram, t ? (t - a) / t : 0); g_free(s); }
    snprintf(t_cpu, sizeof t_cpu, "%%%.0f", busy * 100); push(h_cpu, busy); hn++; if (plot) gtk_widget_queue_draw(plot); GArray *ps = g_array_new(FALSE, FALSE, sizeof(Proc));
    GHashTable *tasks = g_hash_table_new_full(g_str_hash, g_str_equal, NULL, task_free), *cur = g_hash_table_new_full(NULL, NULL, NULL, g_free); GDir *q = g_dir_open("/proc", 0, NULL); const char *n;
    while (q && (n = g_dir_read_name(q))) {
        if (!isdigit((unsigned char)n[0])) continue;
        int pid = atoi(n); char p[80], *st = NULL, *m = NULL; struct stat fs; snprintf(p, sizeof p, "/proc/%d/stat", pid); if (stat(p, &fs) || !g_file_get_contents(p, &st, NULL, NULL)) continue;
        char *o = strchr(st, '('), *c = strrchr(st, ')'); if (!o || !c) { g_free(st); continue; } char *comm = g_strndup(o + 1, (gsize)(c - o - 1)); double ut = 0, kt = 0; long rss = 0; char state = 0; int pp = 0;
        sscanf(c + 2, "%c %d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lf %lf %*d %*d %*d %*d %*d %*d %*u %*u %ld", &state, &pp, &ut, &kt, &rss); g_free(st);
        if (pid == 2 || pp == 2 || rss == 0) { g_free(comm); continue; }
        double kb = (double)rss * (double)sysconf(_SC_PAGESIZE) / 1024; snprintf(p, sizeof p, "/proc/%d/smaps_rollup", pid); if (g_file_get_contents(p, &m, NULL, NULL)) { double v = field_kb(m, "\nPss:"); if (v > 0) kb = v; g_free(m); } /* shared memory is counted once */
        double *was = g_hash_table_lookup(last, GINT_TO_POINTER(pid)), use = was && dt > 0 && ut + kt >= *was ? (ut + kt - *was) / dt * 100 : 0; (void)cores; double *keep = g_new(double, 1); *keep = ut + kt; g_hash_table_insert(cur, GINT_TO_POINTER(pid), keep);
        gboolean sys; char *name = friendly(pid, comm, fs.st_uid, &sys); { Proc z = { pid, pp, kb, use, "", state == 'T', fs.st_uid == getuid() }; snprintf(z.name, sizeof z.name, "%s", comm); g_array_append_val(ps, z); } g_free(comm); Task *t = g_hash_table_lookup(tasks, name);
        if (!t) { t = g_new0(Task, 1); t->name = name; t->pids = g_string_new(NULL); t->sys = sys; g_hash_table_insert(tasks, t->name, t); } else g_free(name);
        t->kb += kb; t->cpu += use; g_string_append_printf(t->pids, "%d ", pid); BoxInfo bi = box_info(pid); if (bi.frozen || bi.mem || bi.cpu || !bi.net) t->box = bi;
    }
    if (q) g_dir_close(q);
    grow(ps); g_array_free(ps, TRUE);
    g_hash_table_destroy(last); last = cur; last_total = total;
    GtkTreeIter it; gboolean ok = gtk_tree_model_get_iter_first(GTK_TREE_MODEL(store), &it); /* rows are changed in place, so the choice stays */
    while (ok) {
        char *name; gtk_tree_model_get(GTK_TREE_MODEL(store), &it, C_NAME, &name, -1); Task *t = g_hash_table_lookup(tasks, name); g_free(name); if (!t) { ok = gtk_list_store_remove(store, &it); continue; }
        char a[32], b[32]; snprintf(a, sizeof a, "%.0f MB", t->kb / 1024); snprintf(b, sizeof b, t->cpu < .5 ? "" : "%.0f%%", t->cpu); char *li = limits(&t->box); gtk_list_store_set(store, &it, C_LIM, li, C_ICE, t->box.frozen, C_RAM, a, C_CPU, b, C_PIDS, t->pids->str, C_KB, t->kb, C_PCT, t->cpu, C_SYS, t->sys, -1); g_free(li); g_hash_table_remove(tasks, t->name); ok = gtk_tree_model_iter_next(GTK_TREE_MODEL(store), &it);
    }
    GHashTableIter hi; gpointer v; g_hash_table_iter_init(&hi, tasks);
    while (g_hash_table_iter_next(&hi, NULL, &v)) { Task *t = v; char a[32], b[32]; snprintf(a, sizeof a, "%.0f MB", t->kb / 1024); snprintf(b, sizeof b, t->cpu < .5 ? "" : "%.0f%%", t->cpu); char *li = limits(&t->box); gtk_list_store_insert_with_values(store, NULL, -1, C_LIM, li, C_ICE, t->box.frozen, C_NAME, t->name, C_RAM, a, C_CPU, b, C_PIDS, t->pids->str, C_KB, t->kb, C_PCT, t->cpu, C_SYS, t->sys, -1); g_free(li); }
    if (tree) on_sel(gtk_tree_view_get_selection(GTK_TREE_VIEW(tree)), NULL);
    g_hash_table_destroy(tasks); return TRUE;
}
static gboolean on_tree(void) { return stack && !g_strcmp0(gtk_stack_get_visible_child_name(GTK_STACK(stack)), "tree"); }
static gboolean chosen(char **name, char **pids, gboolean *sys) {
    if (on_tree()) { GtkTreeIter it; GtkTreeModel *m; if (!gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(ptree)), &m, &it)) return FALSE; gtk_tree_model_get(m, &it, P_NAME, name, P_PID, pids, -1); static const char *no[] = { "Xorg", "krox-wm", "krox-bar", "krox-comp", "krox-guard", "krox-gate", "krox-session", "krox-desk", "systemd", "startx", "xinit", "init" }; struct stat st; char p[40]; snprintf(p, sizeof p, "/proc/%s", *pids); *sys = stat(p, &st) || st.st_uid != getuid(); for (gsize i = 0; i < G_N_ELEMENTS(no); i++) *sys |= !strncmp(*name, no[i], 15); return TRUE; } GtkTreeIter it; GtkTreeModel *m; if (!gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(tree)), &m, &it)) return FALSE; gtk_tree_model_get(m, &it, C_NAME, name, C_PIDS, pids, C_SYS, sys, -1); return TRUE; }
static void sig_all(const char *pids, int sig) { char **v = g_strsplit(pids, " ", -1); for (int i = 0; v[i]; i++) if (atoi(v[i]) > 1) kill(atoi(v[i]), sig); g_strfreev(v); }
static gboolean force(gpointer p) { char *pids = p, *c = g_strdup_printf("krox-box %s kill", pids); char **v = g_strsplit(pids, " ", -1); bool left = false; for (int i = 0; v[i]; i++) { int pid = atoi(v[i]); left |= pid > 1 && g_hash_table_contains(last, GINT_TO_POINTER(pid)) && !kill(pid, 0); } if (left) g_spawn_command_line_async(c, NULL); g_strfreev(v); g_free(c); g_free(pids); refresh(NULL); return FALSE; }
/* Asks krox-box, and shows what it answers when the kernel says no. */
static void box(const char *pids, const char *how) {
    char *c = g_strdup_printf("krox-box %s %s", pids, how), *e = NULL; int st = 0; GError *g = NULL; if (!g_spawn_command_line_sync(c, NULL, &e, &st, &g)) { krox_say(GTK_WINDOW(win), "That did not work", g->message, "OK", NULL); g_error_free(g); }
    else if (st) { char *m = strstr(e, ": "); g_strchomp(e); krox_say(GTK_WINDOW(win), "That did not work", m ? m + 2 : e, "OK", NULL); } g_free(e); g_free(c); refresh(NULL);
}
static gboolean mine(char **n, char **p) { gboolean sys; refresh(NULL); if (!chosen(n, p, &sys)) return FALSE; if (!sys) return TRUE; krox_say(GTK_WINDOW(win), "This one belongs to the system", "Without it nothing could be clicked, so it is not held back.", "OK", NULL); g_free(*n); g_free(*p); return FALSE; }
static BoxInfo info_of(const char *pids) { BoxInfo r = { 0 }; r.net = true; char **v = g_strsplit(pids, " ", -1); for (int i = 0; v[i]; i++) if (atoi(v[i]) > 1) { BoxInfo b = box_info(atoi(v[i])); if (b.boxed) r = b; if (b.frozen || b.mem || b.cpu || !b.net) break; } g_strfreev(v); return r; }
static void ice(void) { char *n, *p; if (!mine(&n, &p)) return; box(p, info_of(p).frozen ? "thaw" : "freeze"); g_free(n); g_free(p); }
/* One click on the tap. */
static void tap(GtkWidget *w, gpointer how) { (void)w; char *n, *p; if (!mine(&n, &p)) return; box(p, how); g_free(n); g_free(p); }
static void end(void); static void limit(void); static void kill9(void) { char *n, *p; if (!mine(&n, &p)) return; box(p, "kill"); g_free(n); g_free(p); }
static gboolean on_press(GtkWidget *w, GdkEventButton *e, gpointer u) {
    (void)u; if (e->type != GDK_BUTTON_PRESS || e->button != 3) return FALSE; GtkTreePath *p = NULL; if (!gtk_tree_view_get_path_at_pos(GTK_TREE_VIEW(w), (int)e->x, (int)e->y, &p, NULL, NULL, NULL)) return FALSE; gtk_tree_selection_select_path(gtk_tree_view_get_selection(GTK_TREE_VIEW(w)), p); gtk_tree_path_free(p); static const char *it[][2] = { { "Stop", "freeze" }, { "Go on", "thaw" }, { "", NULL }, { "RAM: at most 200 MB", "mem=200" }, { "RAM: at most 500 MB", "mem=500" }, { "Processor: at most 10%", "cpu=10" }, { "Processor: at most 25%", "cpu=25" }, { "Cut the internet", "net=off" }, { "Give the internet back", "net=on" }, { "Lift all limits", "mem=off cpu=off net=on" }, { "", NULL } }; GtkWidget *m = gtk_menu_new(); for (gsize i = 0; i < G_N_ELEMENTS(it); i++) { GtkWidget *x = it[i][1] ? gtk_menu_item_new_with_label(it[i][0]) : gtk_separator_menu_item_new(); if (it[i][1]) g_signal_connect(x, "activate", G_CALLBACK(tap), (gpointer)it[i][1]); gtk_menu_shell_append(GTK_MENU_SHELL(m), x); } GtkWidget *x = gtk_menu_item_new_with_label("End at once"); g_signal_connect_swapped(x, "activate", G_CALLBACK(kill9), NULL); gtk_menu_shell_append(GTK_MENU_SHELL(m), x); gtk_menu_attach_to_widget(GTK_MENU(m), w, NULL); gtk_widget_show_all(m); gtk_menu_popup_at_pointer(GTK_MENU(m), (GdkEvent *)e); return TRUE;
}
static void sense(GtkToggleButton *b, gpointer w) { gtk_widget_set_sensitive(w, gtk_toggle_button_get_active(b)); }
static GtkWidget *row(GtkGrid *g, int y, const char *t, gboolean on, double v, double lo, double hi, double step, const char *unit, GtkWidget **spin) {
    GtkWidget *c = gtk_check_button_new_with_label(t), *u = krox_cls(gtk_label_new(unit), "muted"); *spin = gtk_spin_button_new_with_range(lo, hi, step); gtk_spin_button_set_value(GTK_SPIN_BUTTON(*spin), v); gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(c), on); gtk_widget_set_sensitive(*spin, on); g_signal_connect(c, "toggled", G_CALLBACK(sense), *spin);
    gtk_grid_attach(g, c, 0, y, 1, 1); gtk_grid_attach(g, *spin, 1, y, 1, 1); gtk_grid_attach(g, u, 2, y, 1, 1); return c;
}
static void limit(void) {
    char *n, *p; if (!mine(&n, &p)) return; BoxInfo b = info_of(p); GtkTreeIter it; GtkTreeModel *m; double kb = 0; if (gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(tree)), &m, &it)) gtk_tree_model_get(m, &it, C_KB, &kb, -1);
    GtkWidget *dl = gtk_dialog_new(), *g = gtk_grid_new(), *ms, *cs, *net = gtk_check_button_new_with_label("May use the internet"); char *h = g_strdup_printf(T("Limit %s"), n); gtk_window_set_title(GTK_WINDOW(dl), h); gtk_window_set_transient_for(GTK_WINDOW(dl), GTK_WINDOW(win)); gtk_window_set_modal(GTK_WINDOW(dl), TRUE); gtk_window_set_resizable(GTK_WINDOW(dl), FALSE);
    gtk_grid_set_row_spacing(GTK_GRID(g), 12); gtk_grid_set_column_spacing(GTK_GRID(g), 12); gtk_container_set_border_width(GTK_CONTAINER(g), 20);
    GtkWidget *mc = row(GTK_GRID(g), 0, "Memory, at most", b.mem > 0, b.mem ? (double)(b.mem >> 20) : ceil(kb / 1024 * 1.5 / 50) * 50 + 50, 16, 65536, 50, "MB", &ms), *cc = row(GTK_GRID(g), 1, "Processor, at most", b.cpu > 0, b.cpu ? b.cpu : 25, 1, 99, 5, "%", &cs);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(net), b.net); gtk_grid_attach(GTK_GRID(g), net, 0, 2, 3, 1); gtk_container_add(GTK_CONTAINER(gtk_dialog_get_content_area(GTK_DIALOG(dl))), g); gtk_dialog_add_button(GTK_DIALOG(dl), "Cancel", GTK_RESPONSE_CANCEL); krox_cls(gtk_dialog_add_button(GTK_DIALOG(dl), "Apply", GTK_RESPONSE_OK), "go"); gtk_dialog_set_default_response(GTK_DIALOG(dl), GTK_RESPONSE_OK); gtk_widget_show_all(dl);
    if (gtk_dialog_run(GTK_DIALOG(dl)) == GTK_RESPONSE_OK) {
        gtk_spin_button_update(GTK_SPIN_BUTTON(ms)); gtk_spin_button_update(GTK_SPIN_BUTTON(cs)); char a[32] = "mem=off", c[32] = "cpu=off", w[100]; if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(mc))) snprintf(a, sizeof a, "mem=%d", gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(ms))); if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(cc))) snprintf(c, sizeof c, "cpu=%d", gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(cs)));
        gboolean wn = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(net)); snprintf(w, sizeof w, "%s %s%s", a, c, wn == b.net ? "" : wn ? " net=on" : " net=off"); gtk_widget_destroy(dl); box(p, w);
    } else gtk_widget_destroy(dl);
    g_free(h); g_free(n); g_free(p);
}
static void end(void) {
    char *n, *p; gboolean sys; if (!chosen(&n, &p, &sys)) return;
    if (sys) krox_say(GTK_WINDOW(win), "This one belongs to the system", "Ending it could stop the screen, the sound or the internet.", "OK", NULL);
    else { char *h = g_strdup_printf(T("End %s?"), n); if (krox_say(GTK_WINDOW(win), h, "What is not saved in it is lost.", "End it", "Keep") == GTK_RESPONSE_OK) { if (info_of(p).frozen) box(p, "thaw"); sig_all(p, SIGTERM); g_timeout_add(1500, force, g_strdup(p));  } g_free(h); }
    g_free(n); g_free(p);
}
static gboolean show(GtkTreeModel *m, GtkTreeIter *it, gpointer u) { (void)u; gboolean s; gtk_tree_model_get(m, it, C_SYS, &s, -1); return all || !s; }
static void on_all(GtkToggleButton *b, gpointer u) { (void)u; all = gtk_toggle_button_get_active(b); gtk_tree_model_filter_refilter(GTK_TREE_MODEL_FILTER(filt)); }
static void on_sel(GtkTreeSelection *s, gpointer u) { (void)u; (void)s; if (!endb) return; GtkTreeIter it; GtkTreeModel *m; gboolean tr = on_tree(), on = gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(tr ? ptree : tree)), &m, &it), f = FALSE; if (on && !tr) gtk_tree_model_get(m, &it, C_ICE, &f, -1); else if (on) { char *pd; gtk_tree_model_get(m, &it, P_PID, &pd, -1); f = box_frozen(atoi(pd)); g_free(pd); } gtk_widget_set_sensitive(endb, on); gtk_widget_set_sensitive(iceb, on); gtk_widget_set_sensitive(limb, on); gtk_button_set_label(GTK_BUTTON(iceb), T(f ? "Go on" : "Stop")); }
static gboolean on_key(GtkWidget *w, GdkEventKey *e, gpointer u) { (void)w; (void)u; if (e->keyval == GDK_KEY_Delete) { end(); return TRUE; } if (e->keyval == GDK_KEY_Escape) { gtk_widget_destroy(win); return TRUE; } return FALSE; }
static void col(const char *t, int c, int sort, gboolean wide) { GtkCellRenderer *r = gtk_cell_renderer_text_new(); g_object_set(r, "ypad", 8, "xpad", 8, "xalign", wide ? 0. : 1., "ellipsize", wide ? PANGO_ELLIPSIZE_END : PANGO_ELLIPSIZE_NONE, NULL); GtkTreeViewColumn *v = gtk_tree_view_column_new_with_attributes(T(t), r, "text", c, NULL); gtk_tree_view_column_set_expand(v, wide); gtk_tree_view_column_set_min_width(v, wide ? 200 : 100); gtk_tree_view_column_set_alignment(v, wide ? 0 : 1); (void)sort; gtk_tree_view_append_column(GTK_TREE_VIEW(tree), v); }
static void pcol(const char *t, int c, gboolean wide) { GtkCellRenderer *r = gtk_cell_renderer_text_new(); g_object_set(r, "ypad", 5, "xpad", 8, "xalign", wide ? 0. : 1., NULL); GtkTreeViewColumn *v = gtk_tree_view_column_new_with_attributes(T(t), r, "text", c, NULL); gtk_tree_view_column_set_expand(v, wide); gtk_tree_view_column_set_min_width(v, 80); gtk_tree_view_append_column(GTK_TREE_VIEW(ptree), v); }
#include "studio.h"
static void on_page(void) { on_sel(NULL, NULL); gboolean t = !g_strcmp0(gtk_stack_get_visible_child_name(GTK_STACK(stack)), "time"); gtk_widget_set_visible(footer, !t); gtk_widget_set_visible(plot, !t); if (t) studio_load(); else refresh(NULL); }
int main(int argc, char **argv) {
    gtk_init(&argc, &argv); krox_theme(); last = g_hash_table_new_full(NULL, NULL, NULL, g_free); win = gtk_window_new(GTK_WINDOW_TOPLEVEL); gtk_window_set_title(GTK_WINDOW(win), "Task manager"); gtk_window_set_default_size(GTK_WINDOW(win), 860, 600); gtk_window_set_icon_name(GTK_WINDOW(win), "krox-tasks");
    GtkWidget *v = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0), *s = gtk_scrolled_window_new(NULL, NULL), *s2 = gtk_scrolled_window_new(NULL, NULL), *f = krox_cls(gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8), "bar"), *c = gtk_check_button_new_with_label("Show the system too"), *sw = gtk_stack_switcher_new(), *hb = krox_cls(gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0), "bar"); footer = f; plot = gtk_drawing_area_new(); gtk_widget_set_size_request(plot, -1, 150); g_signal_connect(plot, "draw", G_CALLBACK(on_plot), NULL);
    store = gtk_list_store_new(NCOL, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_DOUBLE, G_TYPE_DOUBLE, G_TYPE_BOOLEAN, G_TYPE_STRING, G_TYPE_BOOLEAN); gtk_tree_sortable_set_sort_column_id(GTK_TREE_SORTABLE(store), C_KB, GTK_SORT_DESCENDING); filt = gtk_tree_model_filter_new(GTK_TREE_MODEL(store), NULL); gtk_tree_model_filter_set_visible_func(GTK_TREE_MODEL_FILTER(filt), show, NULL, NULL);
    tree = gtk_tree_view_new_with_model(filt); col("App", C_NAME, C_NAME, TRUE); col("RAM", C_RAM, C_KB, FALSE); col("Processor", C_CPU, C_PCT, FALSE); col("Limits", C_LIM, C_LIM, FALSE); gtk_container_add(GTK_CONTAINER(s), tree);
    pstore = gtk_tree_store_new(PCOL, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_INT); ptree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(pstore)); pcol("Process", P_NAME, TRUE); pcol("No.", P_PID, FALSE); pcol("RAM", P_RAM, FALSE); pcol("Processor", P_CPU, FALSE); pcol("Limits", P_LIM, FALSE); gtk_tree_view_set_enable_tree_lines(GTK_TREE_VIEW(ptree), TRUE); gtk_container_add(GTK_CONTAINER(s2), ptree);
    stack = gtk_stack_new(); gtk_stack_set_transition_type(GTK_STACK(stack), GTK_STACK_TRANSITION_TYPE_CROSSFADE); gtk_stack_add_titled(GTK_STACK(stack), s, "apps", "Apps"); gtk_stack_add_titled(GTK_STACK(stack), s2, "tree", "Process tree"); gtk_stack_add_titled(GTK_STACK(stack), studio(), "time", "Time machine"); gtk_stack_switcher_set_stack(GTK_STACK_SWITCHER(sw), GTK_STACK(stack)); gtk_widget_set_halign(sw, GTK_ALIGN_CENTER); gtk_box_pack_start(GTK_BOX(hb), sw, TRUE, FALSE, 0);
    endb = krox_cls(gtk_button_new_with_label("End"), "go"); gtk_widget_set_sensitive(endb, FALSE); g_signal_connect_swapped(endb, "clicked", G_CALLBACK(end), NULL); g_signal_connect(c, "toggled", G_CALLBACK(on_all), NULL); GtkWidget *tv[] = { tree, ptree }; for (int i = 0; i < 2; i++) { g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(tv[i])), "changed", G_CALLBACK(on_sel), NULL); g_signal_connect(tv[i], "button-press-event", G_CALLBACK(on_press), NULL); }
    iceb = gtk_button_new_with_label("Stop"); limb = gtk_button_new_with_label("Limit..."); gtk_widget_set_sensitive(iceb, FALSE); gtk_widget_set_sensitive(limb, FALSE); gtk_widget_set_tooltip_text(iceb, "It keeps its memory and uses no processor until it goes on"); g_signal_connect_swapped(iceb, "clicked", G_CALLBACK(ice), NULL); g_signal_connect_swapped(limb, "clicked", G_CALLBACK(limit), NULL);
    gtk_box_pack_start(GTK_BOX(f), c, TRUE, TRUE, 6); gtk_box_pack_start(GTK_BOX(f), iceb, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(f), limb, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(f), endb, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(v), hb, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(v), plot, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(v), stack, TRUE, TRUE, 0); gtk_box_pack_start(GTK_BOX(v), f, FALSE, FALSE, 0); gtk_container_add(GTK_CONTAINER(win), v);
    g_signal_connect(win, "destroy", G_CALLBACK(gtk_main_quit), NULL); g_signal_connect(win, "key-press-event", G_CALLBACK(on_key), NULL); refresh(NULL); gtk_widget_show_all(win); g_signal_connect(stack, "notify::visible-child", G_CALLBACK(on_page), NULL); if (argc > 1 && !strcmp(argv[1], "--time")) gtk_stack_set_visible_child_name(GTK_STACK(stack), "time"); g_timeout_add(1500, refresh, NULL); gtk_main(); return 0;
}
