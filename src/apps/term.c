/* kanka-term [--keep] [-e COMMAND | -x PROGRAM ARGS...] */
#include <string.h>
#include <vte/vte.h>
#include "theme.h"
static gboolean keep;
static void on_exit_(VteTerminal *t, int st, gpointer w) {
    if (!keep) { gtk_widget_destroy(w); return; }
    char *m = g_strdup_printf("\r\n\033[90mFinished%s. Press Enter to close.\033[0m\r\n", st ? " with an error" : "");
    vte_terminal_feed(t, m, -1); g_free(m); g_object_set_data(G_OBJECT(t), "over", GINT_TO_POINTER(1));
}
static void on_spawn(VteTerminal *t, GPid p, GError *e, gpointer u) {
    (void)p; (void)u; if (!e) return;
    vte_terminal_feed(t, "\033[31mCould not start: ", -1); vte_terminal_feed(t, e->message, -1); vte_terminal_feed(t, "\033[0m\r\n", -1);
}
static void on_title(VteTerminal *t, gpointer w) { const char *s = vte_terminal_get_window_title(t); gtk_window_set_title(w, s && *s ? s : "Terminal"); }
static void zoom(VteTerminal *t, double by) { double z = vte_terminal_get_font_scale(t) * by; if (z > .4 && z < 5) vte_terminal_set_font_scale(t, z); }
static gboolean on_key(GtkWidget *t, GdkEventKey *e, gpointer w) {
    if (g_object_get_data(G_OBJECT(t), "over") && (e->keyval == GDK_KEY_Return || e->keyval == GDK_KEY_KP_Enter)) { gtk_widget_destroy(w); return TRUE; }
    if (!(e->state & GDK_CONTROL_MASK)) return FALSE;
    if (e->state & GDK_SHIFT_MASK) switch (gdk_keyval_to_lower(e->keyval)) {
        case GDK_KEY_c: vte_terminal_copy_clipboard_format(VTE_TERMINAL(t), VTE_FORMAT_TEXT); return TRUE;
        case GDK_KEY_v: vte_terminal_paste_clipboard(VTE_TERMINAL(t)); return TRUE;
        case GDK_KEY_n: case GDK_KEY_t: g_spawn_command_line_async("kanka-term", NULL); return TRUE;
        default: break; }
    if (e->keyval == GDK_KEY_plus || e->keyval == GDK_KEY_equal || e->keyval == GDK_KEY_KP_Add) { zoom(VTE_TERMINAL(t), 1.1); return TRUE; }
    if (e->keyval == GDK_KEY_minus || e->keyval == GDK_KEY_KP_Subtract) { zoom(VTE_TERMINAL(t), 1 / 1.1); return TRUE; }
    return FALSE;
}
int main(int argc, char **argv) {
    char **cmd = NULL, *sh[] = { g_strdup(g_getenv("SHELL") ? g_getenv("SHELL") : "/bin/bash"), NULL }, *line[] = { "/bin/sh", "-c", NULL, NULL };
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--keep")) keep = TRUE;
        else if (!strcmp(argv[i], "-e") && i + 1 < argc) { line[2] = argv[++i]; cmd = line; }
        else if (!strcmp(argv[i], "-x") && i + 1 < argc) { cmd = argv + i + 1; break; }
    }
    int one = 1; gtk_init(&one, &argv); kanka_theme();
    GtkWidget *w = gtk_window_new(GTK_WINDOW_TOPLEVEL), *t = vte_terminal_new(), *s = gtk_scrolled_window_new(NULL, NULL); VteTerminal *v = VTE_TERMINAL(t);
    gtk_window_set_title(GTK_WINDOW(w), "Terminal"); gtk_window_set_default_size(GTK_WINDOW(w), 860, 520); gtk_window_set_icon_name(GTK_WINDOW(w), "utilities-terminal");
    static const char *pal[16] = { "#231c1e", "#f0283f", "#8fbf6b", "#e6b450", "#6d9fe0", "#c586c0", "#5fc4c0", "#d9d0ce", "#776c6d", "#ff6b7d", "#a9d68a", "#f2cb77", "#93bcf0", "#dba6d7", "#8bdcd8", "#f2ecea" };
    GdkRGBA c[16], fg, bg, cur; for (int i = 0; i < 16; i++) gdk_rgba_parse(&c[i], pal[i]);
    gdk_rgba_parse(&fg, "#f2ecea"); gdk_rgba_parse(&bg, "#0c0a0b"); gdk_rgba_parse(&cur, "#f0283f");
    vte_terminal_set_colors(v, &fg, &bg, c, 16); vte_terminal_set_color_cursor(v, &cur); vte_terminal_set_scrollback_lines(v, 5000);
    PangoFontDescription *f = pango_font_description_from_string("JetBrains Mono 11"); vte_terminal_set_font(v, f); pango_font_description_free(f);
    g_signal_connect(t, "child-exited", G_CALLBACK(on_exit_), w); g_signal_connect(t, "window-title-changed", G_CALLBACK(on_title), w);
    g_signal_connect(t, "key-press-event", G_CALLBACK(on_key), w); g_signal_connect(w, "destroy", G_CALLBACK(gtk_main_quit), NULL);
    gtk_container_add(GTK_CONTAINER(s), t); gtk_container_add(GTK_CONTAINER(w), s);
    vte_terminal_spawn_async(v, VTE_PTY_DEFAULT, NULL, cmd ? cmd : sh, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, -1, NULL, on_spawn, NULL);
    gtk_widget_show_all(w); gtk_widget_grab_focus(t); gtk_main(); return 0;
}
