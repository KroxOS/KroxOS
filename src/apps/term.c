/* krox-term [--keep] [-e COMMAND | -x PROGRAM ARGS...]
   Tabs: Ctrl+Shift+T opens, Ctrl+Shift+W closes, Ctrl+Tab or Alt+1..9 goes to one. */
#define _GNU_SOURCE
#include <string.h>
#include <unistd.h>
#include <vte/vte.h>
#include "theme.h"
static gboolean keep; static GtkWidget *win, *book; static int nterm; static GtkWidget *add_tab(char **cmd);
static VteTerminal *now_(void) { GtkWidget *s = gtk_notebook_get_nth_page(GTK_NOTEBOOK(book), gtk_notebook_get_current_page(GTK_NOTEBOOK(book))); return s ? VTE_TERMINAL(gtk_bin_get_child(GTK_BIN(s))) : NULL; }
static void tabs(void) { gtk_notebook_set_show_tabs(GTK_NOTEBOOK(book), gtk_notebook_get_n_pages(GTK_NOTEBOOK(book)) > 1); }
static void shut(GtkWidget *t) { GtkWidget *s = gtk_widget_get_parent(t); int i = gtk_notebook_page_num(GTK_NOTEBOOK(book), s); if (i >= 0) gtk_notebook_remove_page(GTK_NOTEBOOK(book), i); if (!gtk_notebook_get_n_pages(GTK_NOTEBOOK(book))) gtk_widget_destroy(win); else { tabs(); gtk_widget_grab_focus(GTK_WIDGET(now_())); } }
static void on_exit_(VteTerminal *t, int st, gpointer w) {
    (void)w; if (!keep) { shut(GTK_WIDGET(t)); return; }
    char *m = g_strdup_printf(T("\r\n\033[90mFinished%s. Press Enter to close.\033[0m\r\n"), st ? T(" with an error") : "");
    vte_terminal_feed(t, m, -1); g_free(m); g_object_set_data(G_OBJECT(t), "over", GINT_TO_POINTER(1));
}
static void on_spawn(VteTerminal *t, GPid p, GError *e, gpointer u) {
    (void)u; if (!e) { g_object_set_data(G_OBJECT(t), "pid", GINT_TO_POINTER((int)p)); return; }
    vte_terminal_feed(t, "\033[31mCould not start: ", -1); vte_terminal_feed(t, e->message, -1); vte_terminal_feed(t, "\033[0m\r\n", -1);
}
static void name_it(VteTerminal *t) { const char *s = vte_terminal_get_window_title(t); if (!s || !*s) s = T("Terminal"); (gtk_label_set_text)(GTK_LABEL(g_object_get_data(G_OBJECT(t), "label")), s); if (t == now_()) (gtk_window_set_title)(GTK_WINDOW(win), s); }
static void on_title(VteTerminal *t, gpointer w) { (void)w; name_it(t); }
static void on_page(GtkNotebook *b, GtkWidget *s, guint n, gpointer u) { (void)b; (void)n; (void)u; VteTerminal *t = VTE_TERMINAL(gtk_bin_get_child(GTK_BIN(s))); const char *c = vte_terminal_get_window_title(t); (gtk_window_set_title)(GTK_WINDOW(win), c && *c ? c : T("Terminal")); }
static void zoom(VteTerminal *t, double by) { double z = vte_terminal_get_font_scale(t) * by; if (z > .4 && z < 5) vte_terminal_set_font_scale(t, z); }
static gboolean on_key(GtkWidget *t, GdkEventKey *e, gpointer w) {
    (void)w; guint k = gdk_keyval_to_lower(e->keyval); int n = gtk_notebook_get_n_pages(GTK_NOTEBOOK(book)), at = gtk_notebook_get_current_page(GTK_NOTEBOOK(book));
    if (g_object_get_data(G_OBJECT(t), "over") && (k == GDK_KEY_Return || k == GDK_KEY_KP_Enter)) { shut(t); return TRUE; }
    if (e->state & GDK_MOD1_MASK && k >= GDK_KEY_1 && k <= GDK_KEY_9 && n > 1) { gtk_notebook_set_current_page(GTK_NOTEBOOK(book), (int)(k - GDK_KEY_1)); return TRUE; }
    if (!(e->state & GDK_CONTROL_MASK)) return FALSE;
    if (k == GDK_KEY_Tab || k == GDK_KEY_ISO_Left_Tab) { gtk_notebook_set_current_page(GTK_NOTEBOOK(book), (at + (e->state & GDK_SHIFT_MASK ? n - 1 : 1)) % n); gtk_widget_grab_focus(GTK_WIDGET(now_())); return TRUE; }
    if (e->state & GDK_SHIFT_MASK) switch (k) {
        case GDK_KEY_c: vte_terminal_copy_clipboard_format(VTE_TERMINAL(t), VTE_FORMAT_TEXT); return TRUE;
        case GDK_KEY_v: vte_terminal_paste_clipboard(VTE_TERMINAL(t)); return TRUE;
        case GDK_KEY_t: add_tab(NULL); return TRUE; case GDK_KEY_w: shut(t); return TRUE;
        case GDK_KEY_n: g_spawn_command_line_async("krox-term", NULL); return TRUE;
        default: break; }
    if (e->keyval == GDK_KEY_plus || e->keyval == GDK_KEY_equal || e->keyval == GDK_KEY_KP_Add) { zoom(VTE_TERMINAL(t), 1.1); return TRUE; }
    if (e->keyval == GDK_KEY_minus || e->keyval == GDK_KEY_KP_Subtract) { zoom(VTE_TERMINAL(t), 1 / 1.1); return TRUE; }
    return FALSE;
}
/* The colours of the look that is chosen, also when it changes while we run. */
static void paint(VteTerminal *v) {
    const Theme *t = krox_look().t; static const char *dark[16] = { "#22252d", "#ff5a5f", "#7fc97f", "#e6b450", "#6d9fe0", "#c586c0", "#5fc4c0", "#d5d8de", "#7a808c", "#ff7f84", "#a2dca2", "#f2cb77", "#93bcf0", "#dba6d7", "#8bdcd8", "#f4f6fa" }, *lite[16] = { "#2a2d34", "#c9302c", "#2e7d32", "#9a6700", "#1f5fbf", "#8e3a88", "#0f766e", "#5b606b", "#7a808c", "#e0443f", "#3a9440", "#b57d00", "#2f74dd", "#a94aa2", "#12908a", "#1a1c21" };
    GdkRGBA c[16], fg, bg, cur; char h[10]; for (int i = 0; i < 16; i++) gdk_rgba_parse(&c[i], t->light ? lite[i] : dark[i]); snprintf(h, sizeof h, "#%06x", t->text); gdk_rgba_parse(&fg, h); snprintf(h, sizeof h, "#%06x", t->base); gdk_rgba_parse(&bg, h); snprintf(h, sizeof h, "#%06x", t->accent); gdk_rgba_parse(&cur, h); vte_terminal_set_colors(v, &fg, &bg, c, 16); vte_terminal_set_color_cursor(v, &cur);
}
static gboolean repaint(gpointer u) { (void)u; for (int i = 0; i < gtk_notebook_get_n_pages(GTK_NOTEBOOK(book)); i++) paint(VTE_TERMINAL(gtk_bin_get_child(GTK_BIN(gtk_notebook_get_nth_page(GTK_NOTEBOOK(book), i))))); return FALSE; }
static void on_look(GFileMonitor *m, GFile *a, GFile *b, GFileMonitorEvent e, gpointer u) { (void)m; (void)a; (void)b; (void)e; (void)u; g_timeout_add(80, repaint, NULL); }
static void on_x(GtkButton *b, gpointer t) { (void)b; shut(t); }
static GtkWidget *add_tab(char **cmd) {
    static char *sh[] = { "/bin/bash", "--rcfile", "/usr/share/krox/bashrc", "-i", NULL }, *plain[] = { NULL, NULL }; plain[0] = g_strdup(g_getenv("SHELL") ? g_getenv("SHELL") : "/bin/sh"); VteTerminal *old = now_(); char dir[4096] = ""; if (old) { char p[64]; snprintf(p, sizeof p, "/proc/%d/cwd", GPOINTER_TO_INT(g_object_get_data(G_OBJECT(old), "pid"))); ssize_t n = readlink(p, dir, sizeof dir - 1); dir[n > 0 ? n : 0] = 0; }      /* a new tab starts where this one stands */
    GtkWidget *t = vte_terminal_new(), *s = gtk_scrolled_window_new(NULL, NULL), *h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6), *l = gtk_label_new("Terminal"), *x = krox_cls(gtk_button_new_from_icon_name("window-close-symbolic", GTK_ICON_SIZE_MENU), "flat"); VteTerminal *v = VTE_TERMINAL(t);
    gtk_label_set_ellipsize(GTK_LABEL(l), PANGO_ELLIPSIZE_END); gtk_label_set_width_chars(GTK_LABEL(l), 16); gtk_box_pack_start(GTK_BOX(h), l, TRUE, TRUE, 4); gtk_box_pack_start(GTK_BOX(h), x, FALSE, FALSE, 0); gtk_widget_show_all(h); g_object_set_data(G_OBJECT(t), "label", l); g_signal_connect(x, "clicked", G_CALLBACK(on_x), t);
    paint(v); vte_terminal_set_scrollback_lines(v, 20000); PangoFontDescription *f = pango_font_description_from_string("JetBrains Mono 11"); vte_terminal_set_font(v, f); pango_font_description_free(f); if (old) vte_terminal_set_font_scale(v, vte_terminal_get_font_scale(old));
    g_signal_connect(t, "child-exited", G_CALLBACK(on_exit_), NULL); g_signal_connect(t, "window-title-changed", G_CALLBACK(on_title), NULL); g_signal_connect(t, "key-press-event", G_CALLBACK(on_key), NULL);
    gtk_container_add(GTK_CONTAINER(s), t); gtk_widget_show_all(s); int i = gtk_notebook_append_page(GTK_NOTEBOOK(book), s, h); gtk_notebook_set_tab_reorderable(GTK_NOTEBOOK(book), s, TRUE); gtk_notebook_set_current_page(GTK_NOTEBOOK(book), i); tabs();
    vte_terminal_spawn_async(v, VTE_PTY_DEFAULT, *dir ? dir : NULL, cmd ? cmd : !access(sh[2], R_OK) ? sh : plain, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, -1, NULL, on_spawn, NULL); gtk_widget_grab_focus(t); nterm++; return t;
}
int main(int argc, char **argv) {
    char **cmd = NULL, *line[] = { "/bin/sh", "-c", NULL, NULL };
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--keep")) keep = TRUE;
        else if (!strcmp(argv[i], "-e") && i + 1 < argc) { line[2] = argv[++i]; cmd = line; }
        else if (!strcmp(argv[i], "-x") && i + 1 < argc) { cmd = argv + i + 1; break; }
    }
    int one = 1; gtk_init(&one, &argv); krox_theme(); win = gtk_window_new(GTK_WINDOW_TOPLEVEL); book = gtk_notebook_new(); gtk_notebook_set_show_border(GTK_NOTEBOOK(book), FALSE); gtk_notebook_set_scrollable(GTK_NOTEBOOK(book), TRUE); gtk_window_set_title(GTK_WINDOW(win), "Terminal"); gtk_window_set_default_size(GTK_WINDOW(win), 860, 520); gtk_window_set_icon_name(GTK_WINDOW(win), "krox-term");
    gtk_container_add(GTK_CONTAINER(win), book); g_signal_connect(win, "destroy", G_CALLBACK(gtk_main_quit), NULL); g_signal_connect(book, "switch-page", G_CALLBACK(on_page), NULL); char p[600]; krox_look_path(p, sizeof p); GFile *f = g_file_new_for_path(p); GFileMonitor *m = g_file_monitor_file(f, G_FILE_MONITOR_NONE, NULL, NULL); if (m) g_signal_connect(m, "changed", G_CALLBACK(on_look), NULL); g_object_unref(f);
    add_tab(cmd); gtk_widget_show_all(win); gtk_widget_grab_focus(GTK_WIDGET(now_())); gtk_main(); return 0;
}
