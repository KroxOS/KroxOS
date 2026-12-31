/* krox-files [FOLDER]: the file manager. Internal disks open read-only. */
#define _GNU_SOURCE
#include <glib/gstdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <sys/utsname.h>
#include "theme.h"
#include "../common/box.h"
#include "rows.h"

static GtkWidget *win, *tree, *side, *entry, *foot, *b_back, *b_fwd, *b_up;
static Flat *store; static char *cwd; static gboolean hidden; static GQueue back = G_QUEUE_INIT, fwd = G_QUEUE_INIT;
static GFileMonitor *mon; static guint pending; static char **clip; static gboolean clip_cut; static char *want; /* select this after a reload */
static int view; static char *vq; static GtkWidget *find_, *pane, *p_img, *p_name, *p_info, *p_text; static GtkTreeViewColumn *c_where, *c_date; static GHashTable *keep_; static int nrows; static gboolean pane_on;
static const struct { const char *name, *col; } tagset[] = { { "Önemli", "#ff5a43" }, { "Okul", "#5b8cff" }, { "İş", "#2ecc8f" }, { "Kişisel", "#c586c0" }, { "Sonra", "#e6b450" } }; enum { NTAG = 5 };
static void go(const char *path, gboolean remember);
static void reload(void);

static void say(const char *h, const char *t) { krox_say(GTK_WINDOW(win), h, t, "OK", NULL); }
static gboolean ext(const char *n, const char *list) {
    const char *dot = strrchr(n, '.'); if (!dot || !dot[1]) return FALSE;
    char *l = g_ascii_strdown(dot + 1, -1), *k = g_strdup_printf(" %s ", l); gboolean r = strstr(list, k) != NULL; g_free(l); g_free(k); return r;
}
#define EXE " exe msi bat cmd lnk "
#define PIC " png jpg jpeg gif bmp svg ico webp "
#define ZIP " zip "
#define TXT " txt md ini cfg conf log json xml csv py c h cpp js ts css html htm sh lua yml yaml toml rs java cs reg nfo "

/* ---- running helpers without freezing ---- */
typedef void (*Done)(gboolean ok, const char *err, gpointer u);
typedef struct { Done f; gpointer u; } Call;
static void ran(GObject *o, GAsyncResult *r, gpointer p) {
    Call *c = p; char *out = NULL, *err = NULL; GError *e = NULL;
    gboolean ok = g_subprocess_communicate_utf8_finish(G_SUBPROCESS(o), r, &out, &err, &e) && g_subprocess_get_successful(G_SUBPROCESS(o));
    if (win && c->f) c->f(ok, ok ? out : e ? e->message : err && *err ? err : "Unknown error", c->u);
    g_clear_error(&e); g_free(out); g_free(err); g_free(c); g_object_unref(o);
}
static void run(Done f, gpointer u, const char *const *argv) {
    GError *e = NULL; GSubprocess *s = g_subprocess_newv(argv, G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_PIPE, &e);
    if (!s) { if (f) f(FALSE, e->message, u); g_error_free(e); return; }
    Call *c = g_new(Call, 1); c->f = f; c->u = u; g_subprocess_communicate_utf8_async(s, NULL, NULL, ran, c);
}
/* The guard opens this folder again if we crash. */
static gboolean line_look(gpointer u) { (void)u; if (!guard_lost()) return TRUE; guard_again(); return TRUE; }
static gboolean line_in(GIOChannel *c, GIOCondition w, gpointer u);
static void line_watch(void) { static gboolean once; if (gd_fd >= 0) { GIOChannel *c = g_io_channel_unix_new(gd_fd); g_io_add_watch(c, G_IO_IN | G_IO_HUP, line_in, NULL); g_io_channel_unref(c); } if (!once) { once = TRUE; g_timeout_add_seconds(30, line_look, NULL); } }
static gboolean line_in(GIOChannel *c, GIOCondition w, gpointer u) { (void)c; (void)w; (void)u; guard_read(); if (gd_fd >= 0) return TRUE; g_usleep(300000); if (guard_join("krox-files")) line_watch(); return FALSE; }
static void own_app(gpointer u) { box_new_app(u); }
static void start(const char *const *argv) {
    GError *e = NULL; char cmd[900]; snprintf(cmd, sizeof cmd, "%s '%s'", argv[0], argv[1] ? argv[1] : ""); if (!g_spawn_async(cwd, (char **)argv, NULL, G_SPAWN_SEARCH_PATH, own_app, cmd, NULL, &e)) { say("That did not open", e->message); g_error_free(e); }
}

/* ---- the list ---- */
static void load(void);
static char *tag_dots(const char *tags) { if (!tags || !*tags) return NULL; GString *g = g_string_new(NULL); char **v = g_strsplit(tags, ",", 12); for (int i = 0; v[i]; i++) if (*v[i]) { const char *c = "#9aa0aa"; for (int k = 0; k < NTAG; k++) if (!strcmp(v[i], tagset[k].name)) c = tagset[k].col; char *e = g_markup_escape_text(v[i], -1); g_string_append_printf(g, "%s<span foreground='%s'>\u25cf</span> %s", g->len ? "  " : "", c, e); g_free(e); } g_strfreev(v); return g_string_free(g, FALSE); }
static void count(Part *p) {
    char *t; if (view == V_SEARCH) t = g_strdup_printf(T("%d found, %u names compared in %.1f ms"), nrows, p->seen, p->ms); else if (view != V_FOLDER) t = g_strdup_printf(T("%d files, out of %u in your home folder"), nrows, p->seen); else if (p->err) t = g_strdup(T("This folder cannot be opened")); else t = nrows ? g_strdup_printf(nrows == 1 ? T("%d item%s") : T("%d items%s"), nrows, access(cwd, W_OK) ? T(", read-only") : "") : g_strdup("This folder is empty");
    gtk_label_set_text(GTK_LABEL(foot), t); g_free(t);
}
static const char *row_icon(const Row *r) { const char *n = strrchr(r->path, '/') + 1; return r->dir ? "folder-symbolic" : ext(n, EXE) ? "application-x-executable-symbolic" : ext(n, PIC) ? "image-x-generic-symbolic" : ext(n, " zip krx ") ? "package-x-generic-symbolic" : "text-x-generic-symbolic"; }
/* Lets the view look at the array anew. All rows have the same height, so this is quick, and it stays where it was scrolled to. */
static gboolean back_to(gpointer v) { gtk_adjustment_set_value(gtk_scrollable_get_vadjustment(GTK_SCROLLABLE(tree)), *(double *)v); g_free(v); return FALSE; }
static double was_at; static void let_go(void) { was_at = gtk_adjustment_get_value(gtk_scrollable_get_vadjustment(GTK_SCROLLABLE(tree))); gtk_tree_view_set_model(GTK_TREE_VIEW(tree), NULL); }      /* before the array changes */
static void refresh(gboolean top) {
    GtkTreeSelection *ts = gtk_tree_view_get_selection(GTK_TREE_VIEW(tree)); double *at = g_new(double, 1); *at = top ? 0 : was_at; int seen = -1;
    if (gtk_tree_view_get_model(GTK_TREE_VIEW(tree))) let_go(); flat_sort(store); gtk_tree_view_set_model(GTK_TREE_VIEW(tree), GTK_TREE_MODEL(store)); if (keep_ && g_hash_table_size(keep_)) for (guint i = 0; i < store->a->len; i++) if (g_hash_table_contains(keep_, g_array_index(store->a, Row, i).path)) { GtkTreePath *p = gtk_tree_path_new_from_indices((int)i, -1); gtk_tree_selection_select_path(ts, p); if (seen < 0) seen = (int)i; gtk_tree_path_free(p); }
    if (seen >= 0 && top) { GtkTreePath *p = gtk_tree_path_new_from_indices(seen, -1); gtk_tree_view_scroll_to_cell(GTK_TREE_VIEW(tree), p, NULL, FALSE, 0, 0); gtk_tree_path_free(p); g_free(at); } else g_idle_add_full(G_PRIORITY_HIGH_IDLE, back_to, at, NULL);
}
static void keep_sel(void) { GList *rows = gtk_tree_selection_get_selected_rows(gtk_tree_view_get_selection(GTK_TREE_VIEW(tree)), NULL); GtkTreeIter it; if (keep_) g_hash_table_destroy(keep_); keep_ = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL); for (GList *l = rows; l; l = l->next) if (gtk_tree_model_get_iter(GTK_TREE_MODEL(store), &it, l->data)) { char *p; gtk_tree_model_get(GTK_TREE_MODEL(store), &it, C_PATH, &p, -1); g_hash_table_add(keep_, p); } g_list_free_full(rows, (GDestroyNotify)gtk_tree_path_free); }
/* A part of the list has arrived. The first one takes the place of what was there before. */
static gboolean fresh; static gboolean look_now(gpointer u);
static void rows_got(Part *p) {
    if (p->first) { let_go(); flat_clear(store); } else { if (!p->n) { count(p); return; } keep_sel(); let_go(); } g_array_append_vals(store->a, p->r, p->n); p->n = 0; nrows = (int)store->a->len; refresh(p->first && fresh); if (p->last && pane_on) look_now(NULL); if (p->first) fresh = FALSE; count(p);
}
static void sorted(void) { static GtkTreeViewColumn *all[3]; if (!all[0]) for (int i = 0, k = 0; i < 6; i++) { GtkTreeViewColumn *c = gtk_tree_view_get_column(GTK_TREE_VIEW(tree), i); if (c && g_object_get_data(G_OBJECT(c), "by") && k < 3) all[k++] = c; } for (int i = 0; i < 3; i++) if (all[i]) { int by = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(all[i]), "by")); gtk_tree_view_column_set_sort_indicator(all[i], by == store->by); gtk_tree_view_column_set_sort_order(all[i], store->down ? GTK_SORT_DESCENDING : GTK_SORT_ASCENDING); } }
static void sort_by(int by, gboolean down) { store->by = by; store->down = down; sorted(); }
static void on_head(GtkTreeViewColumn *c, gpointer by) { (void)c; int b = GPOINTER_TO_INT(by); sort_by(b, store->by == b ? !store->down : b != C_NAME); keep_sel(); refresh(TRUE); }
static void load(void) {
    keep_sel(); if (want) { g_hash_table_remove_all(keep_); g_hash_table_add(keep_, want); want = NULL; fresh = TRUE; }
    rows_ask(view, view == V_FOLDER || view == V_SEARCH ? cwd : g_get_home_dir(), vq, hidden);
}
/* A view of files from many folders. */
static void show_view(int v, const char *q) {
    static const char *nm[] = { "", "Search", "Last changed", "Big files", "Tagged" }; int old = view; view = v; g_free(vq); vq = g_strdup(q); gtk_tree_view_column_set_visible(c_where, v != V_FOLDER); gtk_tree_view_column_set_visible(c_date, !pane_on || v == V_FOLDER); if (v != V_SEARCH && v != V_FOLDER) { gtk_entry_set_text(GTK_ENTRY(entry), T(nm[v])); gtk_window_set_title(GTK_WINDOW(win), nm[v]); if (gtk_entry_get_text_length(GTK_ENTRY(find_))) gtk_entry_set_text(GTK_ENTRY(find_), ""); view = v; }
    if (old != v) { gtk_tree_selection_unselect_all(gtk_tree_view_get_selection(GTK_TREE_VIEW(tree))); sort_by(v == V_RECENT ? C_TIME : v == V_BIG ? C_BYTES : C_NAME, v == V_RECENT || v == V_BIG); } fresh = TRUE; load();
}
static void on_find(GtkEditable *e, gpointer u) { (void)u; const char *t = gtk_entry_get_text(GTK_ENTRY(e)); if (*t) show_view(V_SEARCH, t); else if (view == V_SEARCH) show_view(V_FOLDER, NULL); }
static gboolean later(gpointer u) { (void)u; pending = 0; if (view != V_SEARCH) load(); return FALSE; }
static void reload(void) { if (!pending) pending = g_timeout_add(150, later, NULL); }
static void changed(GFileMonitor *m, GFile *a, GFile *b, GFileMonitorEvent e, gpointer u) { (void)m; (void)a; (void)b; (void)u; if (e != G_FILE_MONITOR_EVENT_CHANGED) reload(); }
static void go(const char *path, gboolean remember) {
    char *p = g_canonicalize_filename(path, cwd);
    if (!g_file_test(p, G_FILE_TEST_IS_DIR)) { say("There is no such folder", p); if (cwd) gtk_entry_set_text(GTK_ENTRY(entry), cwd); g_free(p); return; }
    if (access(p, R_OK | X_OK)) { say("This folder belongs to the system", "Your user is not allowed to look inside."); g_free(p); return; }
    if (cwd && remember && strcmp(cwd, p)) { g_queue_push_tail(&back, g_strdup(cwd)); g_queue_foreach(&fwd, (GFunc)(void (*)(void))g_free, NULL); g_queue_clear(&fwd); }
    g_free(cwd); cwd = p; gtk_entry_set_text(GTK_ENTRY(entry), cwd); if (view != V_FOLDER) { view = V_FOLDER; g_clear_pointer(&vq, g_free); gtk_tree_view_column_set_visible(c_where, FALSE); gtk_tree_view_column_set_visible(c_date, TRUE); sort_by(C_NAME, FALSE); gtk_entry_set_text(GTK_ENTRY(find_), ""); }
    char *b = g_filename_display_basename(cwd); gtk_window_set_title(GTK_WINDOW(win), strcmp(cwd, g_get_home_dir()) ? b : "Home"); g_free(b);
    gtk_widget_set_sensitive(b_back, back.length > 0); gtk_widget_set_sensitive(b_fwd, fwd.length > 0); gtk_widget_set_sensitive(b_up, strcmp(cwd, "/") != 0);
    gtk_tree_selection_unselect_all(gtk_tree_view_get_selection(GTK_TREE_VIEW(tree)));
    if (mon) g_object_unref(mon);
    char st[600]; snprintf(st, sizeof st, "krox-files %s", cwd); guard_state(st);
    GFile *f = g_file_new_for_path(cwd); mon = g_file_monitor_directory(f, G_FILE_MONITOR_NONE, NULL, NULL); g_object_unref(f);
    if (mon) g_signal_connect(mon, "changed", G_CALLBACK(changed), NULL);
    fresh = TRUE; load();
}
static void do_back(void) { char *p = g_queue_pop_tail(&back); if (p) { g_queue_push_tail(&fwd, g_strdup(cwd)); go(p, FALSE); g_free(p); } }
static void do_fwd(void) { char *p = g_queue_pop_tail(&fwd); if (p) { g_queue_push_tail(&back, g_strdup(cwd)); go(p, FALSE); g_free(p); } }
static void do_up(void) { char *p = g_path_get_dirname(cwd); want = g_strdup(cwd); go(p, TRUE); g_free(p); }

static char **selected(void) {
    GPtrArray *a = g_ptr_array_new(); GList *r = gtk_tree_selection_get_selected_rows(gtk_tree_view_get_selection(GTK_TREE_VIEW(tree)), NULL); GtkTreeIter it;
    for (GList *l = r; l; l = l->next) if (gtk_tree_model_get_iter(GTK_TREE_MODEL(store), &it, l->data)) { char *p; gtk_tree_model_get(GTK_TREE_MODEL(store), &it, C_PATH, &p, -1); g_ptr_array_add(a, p); }
    g_list_free_full(r, (GDestroyNotify)gtk_tree_path_free); g_ptr_array_add(a, NULL); return (char **)g_ptr_array_free(a, FALSE);
}

/* ---- opening ---- */
static void picture(const char *path) {
    GdkRectangle m; gdk_monitor_get_workarea(gdk_display_get_monitor_at_window(gdk_display_get_default(), gtk_widget_get_window(win)), &m);
    GError *e = NULL; int w = 0, h = 0; if (!gdk_pixbuf_get_file_info(path, &w, &h)) { w = h = 512; }
    int mw = m.width - 60, mh = m.height - 90; GdkPixbuf *p = w > mw || h > mh ? gdk_pixbuf_new_from_file_at_size(path, mw, mh, &e) : gdk_pixbuf_new_from_file(path, &e);
    if (!p) { say("This picture cannot be shown", e->message); g_error_free(e); return; }
    GtkWidget *v = gtk_window_new(GTK_WINDOW_TOPLEVEL); char *t = g_filename_display_basename(path); gtk_window_set_title(GTK_WINDOW(v), t); g_free(t);
    if (!gtk_widget_get_visible(win)) g_signal_connect(v, "destroy", G_CALLBACK(gtk_main_quit), NULL);
    gtk_container_add(GTK_CONTAINER(v), gtk_image_new_from_pixbuf(p)); g_object_unref(p); gtk_widget_show_all(v);
}
static void unzipped(gboolean ok, const char *err, gpointer u) {
    if (ok) go(u, TRUE); else { rmdir(u); say("The .zip could not be extracted", strstr(err, "password") ? "It is locked with a password." : "It is damaged, incomplete, or there is no room left."); }
    g_free(u);
}
static char *free_name(const char *dir, const char *base) { /* "a.txt" -> "a (2).txt" when taken */
    char *p = g_build_filename(dir, base, NULL); const char *dot = strrchr(base, '.'); int stem = dot && dot != base ? (int)(dot - base) : (int)strlen(base);
    for (int i = 2; g_file_test(p, G_FILE_TEST_EXISTS) || g_file_test(p, G_FILE_TEST_IS_SYMLINK); i++) { g_free(p); char *n = g_strdup_printf("%.*s (%d)%s", stem, base, i, base + stem); p = g_build_filename(dir, n, NULL); g_free(n); }
    return p;
}
static void unzip(const char *path) {
    char *b = g_path_get_basename(path); char *dot = strrchr(b, '.'); if (dot && dot != b) *dot = 0;
    char *d = free_name(cwd, b); g_free(b);
    if (g_mkdir(d, 0755)) { say("Nothing can be written here", "Copy the .zip to your Home folder first."); g_free(d); return; }
    gtk_label_set_text(GTK_LABEL(foot), "Extracting..."); const char *a[] = { "unzip", "-q", "-n", "-P", "", "-d", d, path, NULL }; run(unzipped, d, a);
}
static void open_path(const char *p) {
    if (g_file_test(p, G_FILE_TEST_IS_DIR)) { go(p, TRUE); return; }
    if (access(p, R_OK)) { say("This file cannot be read", "It belongs to the system, or it was removed."); return; }
    if (ext(p, EXE)) { const char *a[] = { "krox-run", p, NULL }; start(a); return; }
    if (ext(p, " krx ")) { char *q = g_shell_quote(p), *c = g_strdup_printf("krox-app install %s", q); const char *a[] = { "krox-term", "--keep", "-e", c, NULL }; start(a); g_free(q); g_free(c); return; }
    if (ext(p, ZIP)) { unzip(p); return; }
    if (ext(p, PIC)) { picture(p); return; }
    char *ct = g_content_type_guess(p, NULL, 0, NULL); gboolean text = ext(p, TXT) || g_content_type_is_a(ct, "text/plain");
    GFile *f = g_file_new_for_path(p); GAppInfo *ai = g_file_query_default_handler(f, NULL, NULL); GList l = { f, NULL, NULL };
    if (ai && !text) g_app_info_launch(ai, &l, NULL, NULL);
    else if (text) { const char *a[] = { "krox-edit", p, NULL }; start(a); }
    else say("Nothing installed opens this kind of file", "If you have a Windows program for it, open the program and choose the file from there.");
    if (ai) g_object_unref(ai);
    g_object_unref(f); g_free(ct);
}
static void on_activate(GtkTreeView *t, GtkTreePath *tp, GtkTreeViewColumn *c, gpointer u) {
    (void)t; (void)c; (void)u; GtkTreeIter it; char *p; if (!gtk_tree_model_get_iter(GTK_TREE_MODEL(store), &it, tp)) return;
    gtk_tree_model_get(GTK_TREE_MODEL(store), &it, C_PATH, &p, -1); open_path(p); g_free(p);
}

/* ---- changing files ---- */
static char *ask_name(const char *head, const char *old, const char *yes) {
    GtkWidget *dl = gtk_dialog_new_with_buttons(T(head), GTK_WINDOW(win), GTK_DIALOG_MODAL, T("Cancel"), GTK_RESPONSE_CANCEL, NULL), *e = gtk_entry_new(), *box = gtk_dialog_get_content_area(GTK_DIALOG(dl));
    krox_cls(gtk_dialog_add_button(GTK_DIALOG(dl), yes, GTK_RESPONSE_OK), "go"); gtk_dialog_set_default_response(GTK_DIALOG(dl), GTK_RESPONSE_OK);
    gtk_container_set_border_width(GTK_CONTAINER(box), 18); gtk_box_set_spacing(GTK_BOX(box), 14); gtk_entry_set_text(GTK_ENTRY(e), old); gtk_entry_set_width_chars(GTK_ENTRY(e), 36); gtk_entry_set_activates_default(GTK_ENTRY(e), TRUE);
    gtk_box_pack_start(GTK_BOX(box), e, FALSE, FALSE, 0); gtk_widget_show_all(dl); gtk_widget_grab_focus(e);
    const char *dot = strrchr(old, '.'); gtk_editable_select_region(GTK_EDITABLE(e), 0, dot && dot != old ? (int)g_utf8_pointer_to_offset(old, dot) : -1);
    char *r = NULL; if (gtk_dialog_run(GTK_DIALOG(dl)) == GTK_RESPONSE_OK) r = g_strstrip(g_strdup(gtk_entry_get_text(GTK_ENTRY(e))));
    gtk_widget_destroy(dl);
    if (r && (!*r || strchr(r, '/') || !strcmp(r, ".") || !strcmp(r, ".."))) { say("That name does not work", "A name needs at least one letter and cannot contain /"); g_clear_pointer(&r, g_free); }
    return r;
}
static void do_rename(void) {
    char **s = selected(); if (s[0] && !s[1]) {
        char *b = g_path_get_basename(s[0]), *n = ask_name("Rename", b, "Rename");
        if (n && strcmp(n, b)) { char *dn = g_path_get_dirname(s[0]), *p = g_build_filename(dn, n, NULL); g_free(dn); rows_forget();
            if (g_file_test(p, G_FILE_TEST_EXISTS)) say("That name is taken", "Another file here already has it."); else if (g_rename(s[0], p)) say("The name was not changed", "This place is read-only."); else want = g_strdup(p);
            g_free(p); }
        g_free(b); g_free(n);
    }
    g_strfreev(s); reload();
}
static void do_new(void) {
    if (view != V_FOLDER) return;
    char *n = ask_name("New folder", "New folder", "Create"); if (!n) return;
    char *p = g_build_filename(cwd, n, NULL);
    if (g_file_test(p, G_FILE_TEST_EXISTS)) say("That name is taken", "Another file here already has it."); else if (g_mkdir(p, 0755)) say("The folder was not created", "This place is read-only."); else want = g_strdup(p);
    g_free(p); g_free(n); reload();
}
static char *trash_dir(void) { return g_build_filename(g_get_user_data_dir(), "Trash", "files", NULL); }
static void do_trash(void) {
    char **s = selected(), *td = trash_dir(); gboolean in = g_str_has_prefix(cwd, td); int bad = 0;
    if (s[0] && !in) for (int i = 0; s[i]; i++) { GFile *f = g_file_new_for_path(s[i]); if (!g_file_trash(f, NULL, NULL)) bad++; g_object_unref(f); }
    if (s[0] && in) say("Already in the Trash", "To delete everything in it for good, use Empty Trash in the right-click menu.");
    if (bad) say("Not everything went to the Trash", "This place is read-only, or it has no Trash. Nothing was deleted.");
    g_strfreev(s); g_free(td); rows_forget(); reload();
}
static void emptied(gboolean ok, const char *err, gpointer u) { (void)u; if (!ok) say("The Trash is not empty yet", err); reload(); }
static void do_empty(void) {
    if (krox_say(GTK_WINDOW(win), "Empty the Trash?", "Everything in it is deleted for good.", "Empty Trash", "Keep") != GTK_RESPONSE_OK) return;
    char *t = g_build_filename(g_get_user_data_dir(), "Trash", NULL); const char *a[] = { "find", t, "-mindepth", "2", "-delete", NULL }; run(emptied, NULL, a); g_free(t);
}
static void do_copy(gboolean cut) { char **s = selected(); if (s[0]) { g_strfreev(clip); clip = s; clip_cut = cut; } else g_strfreev(s); }
static void pasted(gboolean ok, const char *err, gpointer u) { (void)u; if (!ok) say("Not everything was copied", strstr(err, "No space") ? "There is no room left here." : strstr(err, "Read-only") ? "This place is read-only." : err); reload(); }
static void do_paste(void) {
    if (!clip || view != V_FOLDER) return;
    if (access(cwd, W_OK)) { say("Nothing can be written here", "This place is read-only."); return; }
    for (int i = 0; clip[i]; i++) {
        char *b = g_path_get_basename(clip[i]), *dn = g_path_get_dirname(clip[i]), *pre = g_strconcat(clip[i], "/", NULL), *here = g_strconcat(cwd, "/", NULL);
        if (g_str_has_prefix(here, pre)) say("A folder cannot go into itself", b);
        else if (!(clip_cut && !strcmp(dn, cwd))) {
            char *to = free_name(cwd, b); const char *a[] = { clip_cut ? "mv" : "cp", clip_cut ? "-n" : "-a", "-T", "--", clip[i], to, NULL };
            gtk_label_set_text(GTK_LABEL(foot), clip_cut ? "Moving..." : "Copying..."); run(pasted, NULL, a); g_free(to);
        }
        g_free(b); g_free(dn); g_free(pre); g_free(here);
    }
    if (clip_cut) { g_strfreev(clip); clip = NULL; }
}

/* ---- the side: places and disks ---- */
typedef struct { char *path, *dev; gboolean ro; int view; } Place;
static void place_free(gpointer p) { Place *q = p; g_free(q->path); g_free(q->dev); g_free(q); }
static void add_side(const char *icon, const char *name, const char *path, const char *dev, gboolean ro) {
    GtkWidget *r = gtk_list_box_row_new(), *b = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10), *l = gtk_label_new(name);
    if (icon) gtk_box_pack_start(GTK_BOX(b), gtk_image_new_from_icon_name(icon, GTK_ICON_SIZE_MENU), FALSE, FALSE, 0);
    gtk_label_set_ellipsize(GTK_LABEL(l), PANGO_ELLIPSIZE_END); gtk_label_set_xalign(GTK_LABEL(l), 0); gtk_box_pack_start(GTK_BOX(b), l, TRUE, TRUE, 0); gtk_container_add(GTK_CONTAINER(r), b);
    if (!icon) { krox_cls(r, "head"); krox_cls(r, "muted"); gtk_list_box_row_set_selectable(GTK_LIST_BOX_ROW(r), FALSE); gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(r), FALSE); }
    else { Place *p = g_new0(Place, 1); p->path = g_strdup(path); p->dev = g_strdup(dev); p->ro = ro; g_object_set_data_full(G_OBJECT(r), "place", p, place_free);
           if (dev) gtk_widget_set_tooltip_text(r, ro ? "Opens read-only, so nothing on it can be changed" : "USB disk"); }
    gtk_container_add(GTK_CONTAINER(side), r); gtk_widget_show_all(r);
}
static char *val(const char *line, const char *key) { /* KEY="value" from lsblk -P */
    char *k = g_strdup_printf("%s=\"", key), *r = NULL; const char *p = line;
    while ((p = strstr(p, k)) && p != line && p[-1] != ' ') p++;
    if (p) { p += strlen(k); const char *e = strchr(p, '"'); if (e) { char *raw = g_strndup(p, (gsize)(e - p)); GString *s = g_string_new(NULL);
        for (char *c = raw; *c; c++) { unsigned x; if (c[0] == '\\' && c[1] == 'x' && sscanf(c + 2, "%2x", &x) == 1) { g_string_append_c(s, (char)x); c += 3; } else g_string_append_c(s, *c); }
        g_free(raw); r = g_utf8_make_valid(s->str, -1); g_string_free(s, TRUE); } }
    g_free(k); return r ? r : g_strdup("");
}
static void got_disks(gboolean ok, const char *out, gpointer u) {
    (void)u; GList *k = gtk_container_get_children(GTK_CONTAINER(side)); int i = 0; for (GList *l = k; l; l = l->next) if (++i > 12) gtk_widget_destroy(l->data); g_list_free(k);
    if (!ok) return;
    char **ln = g_strsplit(out, "\n", -1); gboolean head = FALSE;
    for (int j = 0; ln[j]; j++) {
        char *dev = val(ln[j], "PATH"), *fs = val(ln[j], "FSTYPE"), *lab = val(ln[j], "LABEL"), *size = val(ln[j], "SIZE"), *mp = val(ln[j], "MOUNTPOINT"), *tran = val(ln[j], "TRAN"), *pk = val(ln[j], "PKNAME");
        for (int m = 0; !*tran && *pk && ln[m]; m++) { char *kn = val(ln[m], "KNAME"); if (!strcmp(kn, pk)) { g_free(tran); tran = val(ln[m], "TRAN"); } g_free(kn); }
        gboolean usb = !strcmp(tran, "usb");
        if (*fs && !strstr(" squashfs swap iso9660 LVM2_member crypto_LUKS linux_raid_member BitLocker ", fs) && !g_str_has_prefix(mp, "/run/live") && strcmp(lab, "KROXOS")) {
            if (!head) { add_side(NULL, "Disks", NULL, NULL, FALSE); head = TRUE; }
            char *n = *lab ? g_strdup_printf("%s (%s)", lab, size) : g_strdup_printf("%s disk", size); add_side(usb ? "media-removable-symbolic" : "drive-harddisk-symbolic", n, *mp ? mp : NULL, dev, !usb); g_free(n);
        }
        g_free(dev); g_free(fs); g_free(lab); g_free(size); g_free(mp); g_free(tran); g_free(pk);
    }
    g_strfreev(ln);
}
static gboolean disks(gpointer u) { (void)u; const char *a[] = { "lsblk", "-P", "-o", "PATH,KNAME,PKNAME,LABEL,FSTYPE,SIZE,MOUNTPOINT,TRAN", NULL }; run(got_disks, NULL, a); return TRUE; }
/* The kernel tells when a disk comes, goes or is opened: a device appears in /dev, or the list of mounts changes. Nothing is asked in between. */
static guint soon; static gboolean disks_later(gpointer u) { (void)u; soon = 0; disks(NULL); return FALSE; }
static void disks_soon(void) { if (!soon) soon = g_timeout_add(400, disks_later, NULL); }
static void on_dev(GFileMonitor *m, GFile *f, GFile *g, GFileMonitorEvent e, gpointer u) { (void)m; (void)g; (void)u; if (e != G_FILE_MONITOR_EVENT_CREATED && e != G_FILE_MONITOR_EVENT_DELETED) return; char *b = g_file_get_basename(f); if (b && (g_str_has_prefix(b, "sd") || g_str_has_prefix(b, "vd") || g_str_has_prefix(b, "nvme") || g_str_has_prefix(b, "mmcblk") || g_str_has_prefix(b, "sr"))) disks_soon(); g_free(b); }
static gboolean on_mounts(GIOChannel *c, GIOCondition k, gpointer u) { (void)u; (void)k; char b[4096]; gsize n; g_io_channel_seek_position(c, 0, G_SEEK_SET, NULL); while (g_io_channel_read_chars(c, b, sizeof b, &n, NULL) == G_IO_STATUS_NORMAL && n) {} disks_soon(); return TRUE; }
static void watch_disks(void) {
    GFile *f = g_file_new_for_path("/dev"); GFileMonitor *m = g_file_monitor_directory(f, G_FILE_MONITOR_NONE, NULL, NULL); if (m) g_signal_connect(m, "changed", G_CALLBACK(on_dev), NULL); g_object_unref(f);
    struct utsname un; if (uname(&un) || strcmp(un.sysname, "Linux")) return; GIOChannel *c = g_io_channel_new_file("/proc/self/mounts", "r", NULL); if (!c) return; g_io_channel_set_encoding(c, NULL, NULL); g_io_channel_set_buffered(c, FALSE); g_io_add_watch(c, G_IO_PRI | G_IO_ERR, on_mounts, NULL);
}
static void mounted(gboolean ok, const char *out, gpointer u) {
    (void)u; const char *at = ok ? strstr(out, " at ") : NULL;
    if (at) { char *p = g_strchomp(g_strdup(at + 4)); size_t l = strlen(p); if (l && p[l - 1] == '.' && !g_file_test(p, G_FILE_TEST_IS_DIR)) p[l - 1] = 0; go(p, TRUE); g_free(p); disks(NULL); }
    else say("This disk cannot be opened", "It may be encrypted, not shut down properly (start its own system once and shut it down), or in a format KroxOS cannot read. Nothing on it was changed.");
}
static void on_tagview(GtkWidget *w, gpointer t) { (void)w; show_view(V_TAGS, t); }
static void on_side(GtkListBox *b, GtkListBoxRow *r, gpointer u) {
    (void)b; (void)u; Place *p = g_object_get_data(G_OBJECT(r), "place"); if (!p) return;
    if (p->view == V_TAGS) { GtkWidget *m = gtk_menu_new(); GtkWidget *x = gtk_menu_item_new_with_label("All tags"); g_signal_connect(x, "activate", G_CALLBACK(on_tagview), NULL); gtk_menu_shell_append(GTK_MENU_SHELL(m), x); for (int i = 0; i < NTAG; i++) { x = gtk_menu_item_new_with_label(""); char *mk = g_strdup_printf("<span foreground='%s'>\u25cf</span>  %s", tagset[i].col, tagset[i].name); gtk_label_set_markup(GTK_LABEL(gtk_bin_get_child(GTK_BIN(x))), mk); g_free(mk); g_signal_connect(x, "activate", G_CALLBACK(on_tagview), (gpointer)tagset[i].name); gtk_menu_shell_append(GTK_MENU_SHELL(m), x); } show_view(V_TAGS, NULL); gtk_menu_attach_to_widget(GTK_MENU(m), side, NULL); gtk_widget_show_all(m); gtk_menu_popup_at_widget(GTK_MENU(m), GTK_WIDGET(r), GDK_GRAVITY_NORTH_EAST, GDK_GRAVITY_NORTH_WEST, NULL); return; } if (p->view) { show_view(p->view, NULL); return; }
    if (p->path) { g_mkdir_with_parents(p->path, 0755); go(p->path, TRUE); return; }
    const char *ro[] = { "udisksctl", "mount", "--no-user-interaction", "-b", p->dev, "-o", "ro", NULL }, *rw[] = { "udisksctl", "mount", "--no-user-interaction", "-b", p->dev, NULL }; run(mounted, NULL, p->ro ? ro : rw);
}
static void ejected(gboolean ok, const char *err, gpointer u) { (void)err; (void)u; if (ok) say("You can take it out", "Everything is written."); else say("It is still in use", "Close the programs that use it and try again."); disks(NULL); }
static void do_eject(GtkWidget *w, gpointer dev) { (void)w; go(g_get_home_dir(), TRUE); const char *a[] = { "udisksctl", "unmount", "--no-user-interaction", "-b", dev, NULL }; run(ejected, NULL, a); }
static gboolean side_press(GtkWidget *w, GdkEventButton *e, gpointer u) {
    (void)w; (void)u; GtkListBoxRow *r = gtk_list_box_get_row_at_y(GTK_LIST_BOX(side), (int)e->y); Place *p = r ? g_object_get_data(G_OBJECT(r), "place") : NULL;
    if (e->button != 3 || !p || !p->dev || !p->path) return FALSE;
    GtkWidget *m = gtk_menu_new(), *i = gtk_menu_item_new_with_label("Safely remove"); char *dv = g_strdup(p->dev); g_object_set_data_full(G_OBJECT(m), "dev", dv, g_free);
    g_signal_connect(i, "activate", G_CALLBACK(do_eject), dv); gtk_menu_shell_append(GTK_MENU_SHELL(m), i); gtk_menu_attach_to_widget(GTK_MENU(m), side, NULL); gtk_widget_show_all(m); gtk_menu_popup_at_pointer(GTK_MENU(m), (GdkEvent *)e); return TRUE;
}

/* ---- keys and menu ---- */
static void do_open(void) { char **s = selected(); if (s[0] && !s[1]) open_path(s[0]); else for (int i = 0; s[i]; i++) if (!g_file_test(s[i], G_FILE_TEST_IS_DIR)) open_path(s[i]); g_strfreev(s); }
static void do_term(void) { const char *a[] = { "krox-term", NULL }; start(a); }
static void do_all(void) { gtk_tree_selection_select_all(gtk_tree_view_get_selection(GTK_TREE_VIEW(tree))); }
static void do_hidden(void) { hidden = !hidden; load(); }
static void do_wall(void) {
    char **s = selected(); if (s[0]) { if (!gdk_pixbuf_get_file_info(s[0], NULL, NULL)) say("This is not a picture", "Pick a .jpg or .png file."); else { const char *a[] = { "krox-settings", "--wall", s[0], NULL }; start(a); } } g_strfreev(s);
}
static void m_cut(void) { do_copy(TRUE); } static void m_copy(void) { do_copy(FALSE); }
/* Tags stand in the file itself (an extended attribute), so they move with it. */
static void tag_flip(const char *t) {
    char **s = selected(); int bad = 0; gboolean all = TRUE; for (int i = 0; s[i]; i++) { char *g = tags_of(s[i]); all &= has_tag(g, t); g_free(g); }
    for (int i = 0; s[i]; i++) { char *old = tags_of(s[i]); GString *n = g_string_new(NULL); char **v = g_strsplit(old ? old : "", ",", 12); for (int k = 0; v[k]; k++) if (*v[k] && strcmp(v[k], t)) g_string_append_printf(n, "%s%s", n->len ? "," : "", v[k]); if (!all) g_string_append_printf(n, "%s%s", n->len ? "," : "", t); if (n->len ? setxattr(s[i], TAGKEY, n->str, n->len, 0) : old && removexattr(s[i], TAGKEY)) bad++; g_strfreev(v); g_string_free(n, TRUE); g_free(old); }
    if (bad) say("The tag was not set", "This place cannot keep tags, or it is read-only."); g_strfreev(s); load();
}
static void on_tag(GtkWidget *w, gpointer t) { (void)w; tag_flip(t); }
static void on_newtag(void) { char *n = ask_name("New tag", "", "Add"); if (n) { g_strdelimit(n, ",\t\n", ' '); g_strstrip(n); if (*n) tag_flip(n); } g_free(n); }
static GtkWidget *tag_menu(void) { GtkWidget *m = gtk_menu_new(); char **s = selected(); for (int i = 0; i < NTAG; i++) { gboolean on = s[0] != NULL; for (int k = 0; s[k]; k++) { char *g = tags_of(s[k]); on &= has_tag(g, tagset[i].name); g_free(g); } char *mk = g_strdup_printf("<span foreground='%s'>\u25cf</span>  %s%s", tagset[i].col, tagset[i].name, on ? "   \u2713" : ""); GtkWidget *x = gtk_menu_item_new_with_label(""); gtk_label_set_markup(GTK_LABEL(gtk_bin_get_child(GTK_BIN(x))), mk); g_free(mk); g_signal_connect(x, "activate", G_CALLBACK(on_tag), (gpointer)tagset[i].name); gtk_menu_shell_append(GTK_MENU_SHELL(m), x); } g_strfreev(s); GtkWidget *x = gtk_menu_item_new_with_label("New tag..."); g_signal_connect_swapped(x, "activate", G_CALLBACK(on_newtag), NULL); gtk_menu_shell_append(GTK_MENU_SHELL(m), x); return m; }
static void do_edit(void) { char **s = selected(); if (s[0] && !g_file_test(s[0], G_FILE_TEST_IS_DIR)) { const char *a[] = { "krox-edit", s[0], NULL }; start(a); } g_strfreev(s); }
static void do_ghost(void) { char **s = selected(); if (s[0]) { const char *a[] = { "krox-box", "ghost", "krox-run", s[0], NULL }; char cmd[900]; snprintf(cmd, sizeof cmd, "krox-run '%s'", s[0]); g_spawn_async(cwd, (char **)a, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL); } g_strfreev(s); }
static void do_where(void) { char **s = selected(); if (s[0]) { char *d = g_path_get_dirname(s[0]); want = g_strdup(s[0]); go(d, TRUE); g_free(d); } g_strfreev(s); }

/* ---- the preview: read by a thread, shown if it is still the one that is selected ---- */
typedef struct { char *path, *text, *info; GdkPixbuf *pic; int gen; } Peek; static int look_gen;
static gboolean look_done(gpointer u) {
    Peek *l = u; if (l->gen == look_gen && pane_on) { char *n = g_filename_display_basename(l->path); (gtk_label_set_text)(GTK_LABEL(p_name), n); g_free(n); (gtk_label_set_text)(GTK_LABEL(p_info), l->info); gtk_widget_set_visible(p_img, l->pic != NULL); if (l->pic) gtk_image_set_from_pixbuf(GTK_IMAGE(p_img), l->pic); gtk_widget_set_visible(p_text, l->text != NULL); (gtk_label_set_text)(GTK_LABEL(p_text), l->text ? l->text : ""); }
    g_clear_object(&l->pic); g_free(l->path); g_free(l->text); g_free(l->info); g_free(l); return FALSE;
}
static gpointer look_run(gpointer u) {
    Peek *l = u; struct stat s; char *tg = tags_of(l->path); if (stat(l->path, &s)) memset(&s, 0, sizeof s); GDateTime *t = g_date_time_new_from_unix_local(s.st_mtime); char *d = t ? g_date_time_format(t, "%d.%m.%Y %H:%M") : g_strdup(""), *z = S_ISDIR(s.st_mode) ? NULL : g_format_size((guint64)s.st_size); if (t) g_date_time_unref(t); int w = 0, h = 0, n = 0;
    if (S_ISDIR(s.st_mode)) { DIR *q = opendir(l->path); struct dirent *e; while (q && (e = readdir(q))) n += e->d_name[0] != '.'; if (q) closedir(q); z = g_strdup_printf(T("%d items%s"), n, ""); }
    else if (ext(l->path, PIC) && gdk_pixbuf_get_file_info(l->path, &w, &h)) l->pic = w > 260 || h > 300 ? gdk_pixbuf_new_from_file_at_size(l->path, 260, 300, NULL) : gdk_pixbuf_new_from_file(l->path, NULL);
    else if (S_ISREG(s.st_mode)) { char b[2401]; int f = open(l->path, O_RDONLY | O_CLOEXEC | O_NONBLOCK); ssize_t k = f >= 0 ? read(f, b, 2400) : 0; if (f >= 0) close(f); if (k > 0 && !memchr(b, 0, (size_t)k)) { b[k] = 0; const char *end; if (!g_utf8_validate(b, k, &end)) { if (k - (end - b) < 4) *(char *)end = 0; else k = 0; } if (k) { char **v = g_strsplit(b, "\n", 36); if (g_strv_length(v) == 36) { g_free(v[35]); v[35] = NULL; } l->text = g_strjoinv("\n", v); g_strfreev(v); } } }
    l->info = w ? g_strdup_printf("%s\n%d x %d\n%s%s%s", z, w, h, d, tg ? "\n" : "", tg ? tg : "") : g_strdup_printf("%s\n%s%s%s", z ? z : "", d, tg ? "\n" : "", tg ? tg : ""); g_free(d); g_free(z); g_free(tg); g_idle_add(look_done, l); return NULL;
}
static gboolean look_now(gpointer u) { (void)u; look_gen++; char **s = selected(); if (s[0] && pane_on) { Peek *l = g_new0(Peek, 1); l->path = g_strdup(s[0]); l->gen = look_gen; g_thread_unref(g_thread_new("look", look_run, l)); } else if (pane_on) { (gtk_label_set_text)(GTK_LABEL(p_name), ""); (gtk_label_set_text)(GTK_LABEL(p_info), T("Choose a file to look inside")); (gtk_label_set_text)(GTK_LABEL(p_text), ""); gtk_widget_hide(p_img); } g_strfreev(s); return FALSE; }
static void on_sel(GtkTreeSelection *t, gpointer u) { (void)t; (void)u; static guint id; if (!pane_on) return; if (id) { GSource *q = g_main_context_find_source_by_id(NULL, id); if (q) g_source_destroy(q); } id = g_timeout_add(60, look_now, NULL); }
static void do_pane(void) { pane_on = !pane_on; gtk_tree_view_column_set_visible(c_date, !pane_on || view == V_FOLDER); gtk_widget_set_visible(pane, pane_on); if (pane_on) look_now(NULL); }

static void item(GtkWidget *m, const char *t, void (*f)(void), gboolean on) { GtkWidget *i = gtk_menu_item_new_with_label(t); gtk_widget_set_sensitive(i, on); g_signal_connect_swapped(i, "activate", G_CALLBACK(f), NULL); gtk_menu_shell_append(GTK_MENU_SHELL(m), i); }
static void line(GtkWidget *m) { gtk_menu_shell_append(GTK_MENU_SHELL(m), gtk_separator_menu_item_new()); }
static gboolean on_press(GtkWidget *w, GdkEventButton *e, gpointer u) {
    (void)u; if (e->type != GDK_BUTTON_PRESS) return FALSE;
    if (e->button == 8) { do_back(); return TRUE; } if (e->button == 9) { do_fwd(); return TRUE; }
    if (e->window != gtk_tree_view_get_bin_window(GTK_TREE_VIEW(w))) return FALSE;
    GtkTreePath *p = NULL; GtkTreeSelection *s = gtk_tree_view_get_selection(GTK_TREE_VIEW(w)); gtk_tree_view_get_path_at_pos(GTK_TREE_VIEW(w), (int)e->x, (int)e->y, &p, NULL, NULL, NULL);
    if (!p) gtk_tree_selection_unselect_all(s);
    if (e->button != 3) { if (p) gtk_tree_path_free(p); return FALSE; }
    if (p && !gtk_tree_selection_path_is_selected(s, p)) { gtk_tree_selection_unselect_all(s); gtk_tree_selection_select_path(s, p); }
    int n = gtk_tree_selection_count_selected_rows(s); GtkWidget *m = gtk_menu_new(); char *td = trash_dir();
    if (n) { item(m, "Open", do_open, TRUE); if (view != V_FOLDER) item(m, "Show in its folder", do_where, n == 1); char **sl = selected(); if (n == 1 && !g_file_test(sl[0], G_FILE_TEST_IS_DIR)) { if (ext(sl[0], EXE)) item(m, "Open as a ghost, leaves nothing", do_ghost, TRUE); else item(m, "Edit", do_edit, TRUE); if (ext(sl[0], PIC)) item(m, "Set as wallpaper", do_wall, TRUE); } g_strfreev(sl); { GtkWidget *x = gtk_menu_item_new_with_label("Tag"); gtk_menu_item_set_submenu(GTK_MENU_ITEM(x), tag_menu()); gtk_menu_shell_append(GTK_MENU_SHELL(m), x); } line(m); item(m, "Cut", m_cut, TRUE); item(m, "Copy", m_copy, TRUE); item(m, "Rename", do_rename, n == 1); item(m, "Move to Trash", do_trash, TRUE); }
    else { item(m, "Paste", do_paste, clip != NULL && view == V_FOLDER); item(m, "New folder", do_new, view == V_FOLDER); item(m, "Open terminal here", do_term, TRUE); item(m, hidden ? "Hide hidden files" : "Show hidden files", do_hidden, TRUE); }
    if (g_str_has_prefix(cwd, td)) { line(m); item(m, "Empty Trash", do_empty, TRUE); }
    g_free(td); gtk_menu_attach_to_widget(GTK_MENU(m), w, NULL); gtk_widget_show_all(m); gtk_menu_popup_at_pointer(GTK_MENU(m), (GdkEvent *)e); if (p) gtk_tree_path_free(p); return TRUE;
}
static gboolean on_key(GtkWidget *w, GdkEventKey *e, gpointer u) {
    (void)w; (void)u; guint k = gdk_keyval_to_lower(e->keyval); gboolean c = e->state & GDK_CONTROL_MASK, s = e->state & GDK_SHIFT_MASK, a = e->state & GDK_MOD1_MASK;
    if (gtk_widget_has_focus(entry)) { if (k == GDK_KEY_Escape) { gtk_entry_set_text(GTK_ENTRY(entry), cwd); gtk_widget_grab_focus(tree); return TRUE; } return FALSE; }
    if (gtk_widget_has_focus(find_)) { if (k == GDK_KEY_Escape) { gtk_entry_set_text(GTK_ENTRY(find_), ""); gtk_widget_grab_focus(tree); return TRUE; } if (k == GDK_KEY_Down || k == GDK_KEY_Return) { GtkTreePath *p = gtk_tree_path_new_first(); GtkTreeIter it; if (gtk_tree_model_get_iter(GTK_TREE_MODEL(store), &it, p)) { gtk_widget_grab_focus(tree); gtk_tree_view_set_cursor(GTK_TREE_VIEW(tree), p, NULL, FALSE); } gtk_tree_path_free(p); return TRUE; } return FALSE; }
    if (c && s && k == GDK_KEY_n) { do_new(); return TRUE; }
    if (c) switch (k) { case GDK_KEY_c: do_copy(FALSE); return TRUE; case GDK_KEY_x: do_copy(TRUE); return TRUE; case GDK_KEY_v: do_paste(); return TRUE; case GDK_KEY_h: do_hidden(); return TRUE; case GDK_KEY_f: gtk_widget_grab_focus(find_); return TRUE; case GDK_KEY_e: do_edit(); return TRUE;
        case GDK_KEY_l: gtk_widget_grab_focus(entry); return TRUE; case GDK_KEY_a: do_all(); return TRUE; default: return FALSE; }
    if (a) switch (k) { case GDK_KEY_Left: do_back(); return TRUE; case GDK_KEY_Right: do_fwd(); return TRUE; case GDK_KEY_Up: do_up(); return TRUE; default: return FALSE; }
    switch (k) { case GDK_KEY_BackSpace: do_up(); return TRUE; case GDK_KEY_F2: do_rename(); return TRUE; case GDK_KEY_F3: do_pane(); return TRUE; case GDK_KEY_Delete: do_trash(); return TRUE; case GDK_KEY_F5: load(); return TRUE; default: return FALSE; }
}
static void on_entry(GtkEntry *e, gpointer u) { (void)u; const char *t = gtk_entry_get_text(e); char *p = t[0] == '~' ? g_strconcat(g_get_home_dir(), t + 1, NULL) : g_strdup(t); go(p, TRUE); g_free(p); gtk_widget_grab_focus(tree); }
static GtkTreeViewColumn *col(const char *t, int c, int sort, int w) {
    GtkCellRenderer *r = gtk_cell_renderer_text_new(); GtkTreeViewColumn *v = gtk_tree_view_column_new(); gtk_tree_view_column_set_title(v, T(t));
    if (c == C_NAME) { GtkCellRenderer *i = gtk_cell_renderer_pixbuf_new(); g_object_set(i, "xpad", 8, NULL); gtk_tree_view_column_pack_start(v, i, FALSE); gtk_tree_view_column_add_attribute(v, i, "icon-name", C_ICON); g_object_set(r, "ellipsize", PANGO_ELLIPSIZE_END, NULL); gtk_tree_view_column_set_expand(v, TRUE); }
    g_object_set(r, "ypad", 7, NULL); if (c == C_WHERE) g_object_set(r, "ellipsize", PANGO_ELLIPSIZE_MIDDLE, NULL); if (c == C_SIZE) g_object_set(r, "xalign", 1.0, NULL);
    gtk_tree_view_column_pack_start(v, r, TRUE); gtk_tree_view_column_add_attribute(v, r, c == C_TAG ? "markup" : "text", c); if (sort >= 0) { g_object_set_data(G_OBJECT(v), "by", GINT_TO_POINTER(sort)); gtk_tree_view_column_set_clickable(v, TRUE); g_signal_connect(v, "clicked", G_CALLBACK(on_head), GINT_TO_POINTER(sort)); } gtk_tree_view_column_set_sizing(v, GTK_TREE_VIEW_COLUMN_FIXED); gtk_tree_view_column_set_fixed_width(v, w); gtk_tree_view_column_set_resizable(v, TRUE); gtk_tree_view_column_set_min_width(v, w); gtk_tree_view_append_column(GTK_TREE_VIEW(tree), v); return v;
}
static GtkWidget *tool(GtkWidget *bar, const char *icon, const char *tip, void (*f)(void)) {
    GtkWidget *b = krox_cls(gtk_button_new_from_icon_name(icon, GTK_ICON_SIZE_MENU), "flat"); gtk_widget_set_tooltip_text(b, tip); gtk_widget_set_focus_on_click(b, FALSE); g_signal_connect_swapped(b, "clicked", G_CALLBACK(f), NULL); gtk_box_pack_start(GTK_BOX(bar), b, FALSE, FALSE, 0); return b;
}
int main(int argc, char **argv) {
    gtk_init(&argc, &argv); krox_theme();
    win = gtk_window_new(GTK_WINDOW_TOPLEVEL); gtk_window_set_default_size(GTK_WINDOW(win), 960, 600); gtk_window_set_icon_name(GTK_WINDOW(win), "krox-files");
    GtkWidget *v = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0), *bar = krox_cls(gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4), "bar"), *h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0), *s1 = krox_cls(gtk_scrolled_window_new(NULL, NULL), "side"), *s2 = gtk_scrolled_window_new(NULL, NULL);
    b_back = tool(bar, "go-previous-symbolic", "Back", do_back); b_fwd = tool(bar, "go-next-symbolic", "Forward", do_fwd); b_up = tool(bar, "go-up-symbolic", "Up", do_up);
    entry = gtk_entry_new(); gtk_box_pack_start(GTK_BOX(bar), entry, TRUE, TRUE, 6); find_ = gtk_search_entry_new(); gtk_entry_set_placeholder_text(GTK_ENTRY(find_), T("Search below here")); gtk_entry_set_width_chars(GTK_ENTRY(find_), 18); gtk_box_pack_start(GTK_BOX(bar), find_, FALSE, FALSE, 0); g_signal_connect(find_, "changed", G_CALLBACK(on_find), NULL); tool(bar, "folder-new-symbolic", "New folder", do_new); tool(bar, "view-dual-symbolic", "Preview (F3)", do_pane);
    side = gtk_list_box_new(); gtk_container_add(GTK_CONTAINER(s1), side); gtk_widget_set_size_request(s1, 200, -1); gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(s1), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    store = g_object_new(flat_get_type(), NULL);
    tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(store)); col("Name", C_NAME, C_NAME, 150); c_where = col("Folder", C_WHERE, -1, 130); gtk_tree_view_column_set_visible(c_where, FALSE); col("Tag", C_TAG, -1, 60); col("Size", C_SIZE, C_BYTES, 90); c_date = col("Changed", C_DATE, C_TIME, 140);
    gtk_tree_view_set_fixed_height_mode(GTK_TREE_VIEW(tree), TRUE); gtk_tree_view_set_search_column(GTK_TREE_VIEW(tree), C_NAME); sorted(); gtk_tree_selection_set_mode(gtk_tree_view_get_selection(GTK_TREE_VIEW(tree)), GTK_SELECTION_MULTIPLE); gtk_container_add(GTK_CONTAINER(s2), tree);
    foot = gtk_label_new(""); gtk_label_set_xalign(GTK_LABEL(foot), 0); GtkWidget *fb = krox_cls(gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0), "foot"); krox_cls(fb, "muted"); gtk_box_pack_start(GTK_BOX(fb), foot, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(v), bar, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(h), s1, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(h), s2, TRUE, TRUE, 0); pane = krox_cls(gtk_box_new(GTK_ORIENTATION_VERTICAL, 10), "side"); gtk_widget_set_size_request(pane, 290, -1); p_img = gtk_image_new(); p_name = krox_cls(gtk_label_new(""), "big"); p_info = krox_cls(gtk_label_new(""), "muted"); p_text = krox_cls(gtk_label_new(""), "code"); GtkWidget *pw[] = { p_img, p_name, p_info, p_text }; for (int i = 0; i < 4; i++) { if (i) { gtk_label_set_xalign(GTK_LABEL(pw[i]), 0); gtk_label_set_max_width_chars(GTK_LABEL(pw[i]), 30); if (i == 3) gtk_label_set_ellipsize(GTK_LABEL(pw[i]), PANGO_ELLIPSIZE_END); else { gtk_label_set_line_wrap(GTK_LABEL(pw[i]), TRUE); gtk_label_set_line_wrap_mode(GTK_LABEL(pw[i]), PANGO_WRAP_WORD_CHAR); } } gtk_widget_set_margin_start(pw[i], 14); gtk_widget_set_margin_end(pw[i], 14); if (!i) gtk_widget_set_margin_top(pw[i], 14); gtk_box_pack_start(GTK_BOX(pane), pw[i], FALSE, FALSE, 0); gtk_widget_show(pw[i]); } gtk_widget_set_no_show_all(pane, TRUE); gtk_box_pack_end(GTK_BOX(h), pane, FALSE, FALSE, 0); g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(tree)), "changed", G_CALLBACK(on_sel), NULL); gtk_box_pack_start(GTK_BOX(v), h, TRUE, TRUE, 0); gtk_box_pack_start(GTK_BOX(v), fb, FALSE, FALSE, 0); gtk_container_add(GTK_CONTAINER(win), v);
    const char *hm = g_get_home_dir(); char *p; add_side("user-home-symbolic", "Home", hm, NULL, FALSE);
    static const char *pl[][2] = { { "Desktop", "user-desktop-symbolic" }, { "Downloads", "folder-download-symbolic" }, { "Documents", "folder-documents-symbolic" }, { "Pictures", "folder-pictures-symbolic" }, { "Apps", "applications-games-symbolic" } };
    for (int i = 0; i < 5; i++) { p = g_build_filename(hm, pl[i][0], NULL); add_side(pl[i][1], pl[i][0], p, NULL, FALSE); g_free(p); }
    p = g_build_filename(hm, ".wine", "drive_c", NULL); add_side("computer-symbolic", "Windows C:", p, NULL, FALSE); g_free(p); p = trash_dir(); add_side("user-trash-symbolic", "Trash", p, NULL, FALSE); add_side(NULL, "Views", NULL, NULL, FALSE); add_side("document-open-recent-symbolic", "Last changed", NULL, NULL, FALSE); add_side("drive-harddisk-symbolic", "Big files", NULL, NULL, FALSE); add_side("starred-symbolic", "Tagged", NULL, NULL, FALSE); { GList *k = gtk_container_get_children(GTK_CONTAINER(side)); for (int v = V_RECENT; v <= V_TAGS; v++) ((Place *)g_object_get_data(G_OBJECT(g_list_nth_data(k, (guint)(9 + v - V_RECENT))), "place"))->view = v; g_list_free(k); } g_free(p);
    g_signal_connect(tree, "row-activated", G_CALLBACK(on_activate), NULL); g_signal_connect(tree, "button-press-event", G_CALLBACK(on_press), NULL); g_signal_connect(win, "key-press-event", G_CALLBACK(on_key), NULL);
    g_signal_connect(entry, "activate", G_CALLBACK(on_entry), NULL); g_signal_connect(side, "row-activated", G_CALLBACK(on_side), NULL); g_signal_connect(side, "button-press-event", G_CALLBACK(side_press), NULL); g_signal_connect(win, "destroy", G_CALLBACK(gtk_main_quit), NULL);
    /* --open FILE: what a double click on the desktop does */
    if (argc == 3 && !strcmp(argv[1], "--open") && !g_file_test(argv[2], G_FILE_TEST_IS_DIR)) {
        cwd = g_path_get_dirname(argv[2]); gtk_widget_realize(win); if (!ext(argv[2], ZIP)) { open_path(argv[2]); if (ext(argv[2], PIC)) gtk_main(); return 0; }
        go(cwd, FALSE); gtk_widget_show_all(win); open_path(argv[2]); gtk_main(); return 0;
    }
    if (argc == 3 && !strcmp(argv[1], "--open")) argv[1] = argv[2];
    gtk_widget_show_all(win); go(hm, FALSE); if (argc > 1 && g_file_test(argv[1], G_FILE_TEST_IS_DIR)) go(argv[1], FALSE);
    gtk_widget_grab_focus(tree); disks(NULL); watch_disks(); guard_join("krox-files"); line_watch(); gtk_main(); guard_bye(); return 0;
}
