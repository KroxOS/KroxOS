/* krox-tasks: what is running, how much it takes, and a button to end it. */
#define _GNU_SOURCE
#include <ctype.h>
#include <math.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "theme.h"
enum { C_NAME, C_RAM, C_CPU, C_PIDS, C_KB, C_PCT, C_SYS, NCOL };
typedef struct { char *name; GString *pids; double kb, cpu; gboolean sys; } Task;
static GtkWidget *win, *tree, *ramb, *raml, *cpub, *cpul, *endb; static GtkListStore *store; static GtkTreeModel *filt; static GHashTable *last; static double last_total; static gboolean all;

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
static void task_free(gpointer p) { Task *t = p; g_free(t->name); g_string_free(t->pids, TRUE); g_free(t); }
static gboolean refresh(gpointer u) {
    (void)u; char *s = NULL, buf[128]; double total = 0, idle = 0, cores = sysconf(_SC_NPROCESSORS_ONLN);
    if (g_file_get_contents("/proc/stat", &s, NULL, NULL)) { double v[8] = { 0 }; sscanf(s, "cpu %lf %lf %lf %lf %lf %lf %lf %lf", v, v + 1, v + 2, v + 3, v + 4, v + 5, v + 6, v + 7); for (int i = 0; i < 8; i++) total += v[i]; idle = v[3] + v[4]; g_free(s); s = NULL; }
    static double lidle; double dt = total - last_total, busy = last_total && dt > 0 ? 1 - (idle - lidle) / dt : 0; lidle = idle; busy = CLAMP(busy, 0, 1);
    if (g_file_get_contents("/proc/meminfo", &s, NULL, NULL)) { double t = field_kb(s, "MemTotal:"), a = field_kb(s, "MemAvailable:"); snprintf(buf, sizeof buf, T("%.0f MB of %.0f MB"), (t - a) / 1024, t / 1024); gtk_label_set_text(GTK_LABEL(raml), buf); gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(ramb), t ? (t - a) / t : 0); g_free(s); }
    snprintf(buf, sizeof buf, "%.0f%%", busy * 100); gtk_label_set_text(GTK_LABEL(cpul), buf); gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(cpub), busy);
    GHashTable *tasks = g_hash_table_new_full(g_str_hash, g_str_equal, NULL, task_free), *cur = g_hash_table_new_full(NULL, NULL, NULL, g_free); GDir *q = g_dir_open("/proc", 0, NULL); const char *n;
    while (q && (n = g_dir_read_name(q))) {
        if (!isdigit((unsigned char)n[0])) continue;
        int pid = atoi(n); char p[80], *st = NULL, *m = NULL; struct stat fs; snprintf(p, sizeof p, "/proc/%d/stat", pid); if (stat(p, &fs) || !g_file_get_contents(p, &st, NULL, NULL)) continue;
        char *o = strchr(st, '('), *c = strrchr(st, ')'); if (!o || !c) { g_free(st); continue; } char *comm = g_strndup(o + 1, (gsize)(c - o - 1)); double ut = 0, kt = 0; long rss = 0; char state = 0; int pp = 0;
        sscanf(c + 2, "%c %d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lf %lf %*d %*d %*d %*d %*d %*d %*u %*u %ld", &state, &pp, &ut, &kt, &rss); g_free(st);
        if (pid == 2 || pp == 2 || rss == 0) { g_free(comm); continue; }
        double kb = (double)rss * (double)sysconf(_SC_PAGESIZE) / 1024; snprintf(p, sizeof p, "/proc/%d/smaps_rollup", pid); if (g_file_get_contents(p, &m, NULL, NULL)) { double v = field_kb(m, "\nPss:"); if (v > 0) kb = v; g_free(m); } /* shared memory is counted once */
        double *was = g_hash_table_lookup(last, GINT_TO_POINTER(pid)), use = was && dt > 0 && ut + kt >= *was ? (ut + kt - *was) / dt * 100 : 0; (void)cores; double *keep = g_new(double, 1); *keep = ut + kt; g_hash_table_insert(cur, GINT_TO_POINTER(pid), keep);
        gboolean sys; char *name = friendly(pid, comm, fs.st_uid, &sys); g_free(comm); Task *t = g_hash_table_lookup(tasks, name);
        if (!t) { t = g_new0(Task, 1); t->name = name; t->pids = g_string_new(NULL); t->sys = sys; g_hash_table_insert(tasks, t->name, t); } else g_free(name);
        t->kb += kb; t->cpu += use; g_string_append_printf(t->pids, "%d ", pid);
    }
    if (q) g_dir_close(q);
    g_hash_table_destroy(last); last = cur; last_total = total;
    GtkTreeIter it; gboolean ok = gtk_tree_model_get_iter_first(GTK_TREE_MODEL(store), &it); /* rows are changed in place, so the choice stays */
    while (ok) {
        char *name; gtk_tree_model_get(GTK_TREE_MODEL(store), &it, C_NAME, &name, -1); Task *t = g_hash_table_lookup(tasks, name); g_free(name); if (!t) { ok = gtk_list_store_remove(store, &it); continue; }
        char a[32], b[32]; snprintf(a, sizeof a, "%.0f MB", t->kb / 1024); snprintf(b, sizeof b, t->cpu < .5 ? "" : "%.0f%%", t->cpu); gtk_list_store_set(store, &it, C_RAM, a, C_CPU, b, C_PIDS, t->pids->str, C_KB, t->kb, C_PCT, t->cpu, C_SYS, t->sys, -1); g_hash_table_remove(tasks, t->name); ok = gtk_tree_model_iter_next(GTK_TREE_MODEL(store), &it);
    }
    GHashTableIter hi; gpointer v; g_hash_table_iter_init(&hi, tasks);
    while (g_hash_table_iter_next(&hi, NULL, &v)) { Task *t = v; char a[32], b[32]; snprintf(a, sizeof a, "%.0f MB", t->kb / 1024); snprintf(b, sizeof b, t->cpu < .5 ? "" : "%.0f%%", t->cpu); gtk_list_store_insert_with_values(store, NULL, -1, C_NAME, t->name, C_RAM, a, C_CPU, b, C_PIDS, t->pids->str, C_KB, t->kb, C_PCT, t->cpu, C_SYS, t->sys, -1); }
    g_hash_table_destroy(tasks); return TRUE;
}
static gboolean chosen(char **name, char **pids, gboolean *sys) { GtkTreeIter it; GtkTreeModel *m; if (!gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(tree)), &m, &it)) return FALSE; gtk_tree_model_get(m, &it, C_NAME, name, C_PIDS, pids, C_SYS, sys, -1); return TRUE; }
static void send(const char *pids, int sig) { char **v = g_strsplit(pids, " ", -1); for (int i = 0; v[i]; i++) if (atoi(v[i]) > 1) kill(atoi(v[i]), sig); g_strfreev(v); }
static gboolean force(gpointer p) { char *pids = p; char **v = g_strsplit(pids, " ", -1); for (int i = 0; v[i]; i++) { int pid = atoi(v[i]); if (pid > 1 && g_hash_table_contains(last, GINT_TO_POINTER(pid)) && !kill(pid, 0)) kill(pid, SIGKILL); } g_strfreev(v); g_free(pids); refresh(NULL); return FALSE; }
static void end(void) {
    char *n, *p; gboolean sys; if (!chosen(&n, &p, &sys)) return;
    if (sys) krox_say(GTK_WINDOW(win), "This one belongs to the system", "Ending it could stop the screen, the sound or the internet.", "OK", NULL);
    else { char *h = g_strdup_printf(T("End %s?"), n); if (krox_say(GTK_WINDOW(win), h, "What is not saved in it is lost.", "End it", "Keep") == GTK_RESPONSE_OK) { send(p, SIGTERM); g_timeout_add(1500, force, g_strdup(p));  } g_free(h); }
    g_free(n); g_free(p);
}
static gboolean show(GtkTreeModel *m, GtkTreeIter *it, gpointer u) { (void)u; gboolean s; gtk_tree_model_get(m, it, C_SYS, &s, -1); return all || !s; }
static void on_all(GtkToggleButton *b, gpointer u) { (void)u; all = gtk_toggle_button_get_active(b); gtk_tree_model_filter_refilter(GTK_TREE_MODEL_FILTER(filt)); }
static void on_sel(GtkTreeSelection *s, gpointer u) { (void)u; gtk_widget_set_sensitive(endb, gtk_tree_selection_count_selected_rows(s) > 0); }
static gboolean on_key(GtkWidget *w, GdkEventKey *e, gpointer u) { (void)w; (void)u; if (e->keyval == GDK_KEY_Delete) { end(); return TRUE; } if (e->keyval == GDK_KEY_Escape) { gtk_widget_destroy(win); return TRUE; } return FALSE; }
static void col(const char *t, int c, int sort, gboolean wide) { GtkCellRenderer *r = gtk_cell_renderer_text_new(); g_object_set(r, "ypad", 8, "xpad", 8, "xalign", wide ? 0. : 1., "ellipsize", wide ? PANGO_ELLIPSIZE_END : PANGO_ELLIPSIZE_NONE, NULL); GtkTreeViewColumn *v = gtk_tree_view_column_new_with_attributes(T(t), r, "text", c, NULL); gtk_tree_view_column_set_expand(v, wide); gtk_tree_view_column_set_min_width(v, wide ? 200 : 100); gtk_tree_view_column_set_alignment(v, wide ? 0 : 1); (void)sort; gtk_tree_view_append_column(GTK_TREE_VIEW(tree), v); }
static GtkWidget *meter(const char *t, GtkWidget **bar, GtkWidget **lab) { GtkWidget *v = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6), *h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0); *lab = krox_cls(gtk_label_new(""), "big"); *bar = gtk_progress_bar_new(); GtkWidget *n = krox_cls(gtk_label_new(t), "muted"); gtk_widget_set_halign(n, GTK_ALIGN_START); gtk_widget_set_halign(*lab, GTK_ALIGN_START); gtk_box_pack_start(GTK_BOX(v), n, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(h), *lab, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(v), h, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(v), *bar, FALSE, FALSE, 0); return v; }
int main(int argc, char **argv) {
    gtk_init(&argc, &argv); krox_theme(); last = g_hash_table_new_full(NULL, NULL, NULL, g_free); win = gtk_window_new(GTK_WINDOW_TOPLEVEL); gtk_window_set_title(GTK_WINDOW(win), "Task manager"); gtk_window_set_default_size(GTK_WINDOW(win), 620, 520); gtk_window_set_icon_name(GTK_WINDOW(win), "krox-tasks");
    GtkWidget *v = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0), *top = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 28), *s = gtk_scrolled_window_new(NULL, NULL), *f = krox_cls(gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8), "bar"), *c = gtk_check_button_new_with_label("Show the system too"); gtk_container_set_border_width(GTK_CONTAINER(top), 20); gtk_box_set_homogeneous(GTK_BOX(top), TRUE);
    gtk_box_pack_start(GTK_BOX(top), meter("RAM", &ramb, &raml), TRUE, TRUE, 0); gtk_box_pack_start(GTK_BOX(top), meter("Processor", &cpub, &cpul), TRUE, TRUE, 0);
    store = gtk_list_store_new(NCOL, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_DOUBLE, G_TYPE_DOUBLE, G_TYPE_BOOLEAN); gtk_tree_sortable_set_sort_column_id(GTK_TREE_SORTABLE(store), C_KB, GTK_SORT_DESCENDING); filt = gtk_tree_model_filter_new(GTK_TREE_MODEL(store), NULL); gtk_tree_model_filter_set_visible_func(GTK_TREE_MODEL_FILTER(filt), show, NULL, NULL);
    tree = gtk_tree_view_new_with_model(filt); col("App", C_NAME, C_NAME, TRUE); col("RAM", C_RAM, C_KB, FALSE); col("Processor", C_CPU, C_PCT, FALSE); gtk_container_add(GTK_CONTAINER(s), tree);
    endb = krox_cls(gtk_button_new_with_label("End"), "go"); gtk_widget_set_sensitive(endb, FALSE); g_signal_connect_swapped(endb, "clicked", G_CALLBACK(end), NULL); g_signal_connect(c, "toggled", G_CALLBACK(on_all), NULL); g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(tree)), "changed", G_CALLBACK(on_sel), NULL);
    gtk_box_pack_start(GTK_BOX(f), c, TRUE, TRUE, 6); gtk_box_pack_start(GTK_BOX(f), endb, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(v), top, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(v), s, TRUE, TRUE, 0); gtk_box_pack_start(GTK_BOX(v), f, FALSE, FALSE, 0); gtk_container_add(GTK_CONTAINER(win), v);
    g_signal_connect(win, "destroy", G_CALLBACK(gtk_main_quit), NULL); g_signal_connect(win, "key-press-event", G_CALLBACK(on_key), NULL); refresh(NULL); gtk_widget_show_all(win); g_timeout_add(1500, refresh, NULL); gtk_main(); return 0;
}
