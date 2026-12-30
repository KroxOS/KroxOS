/* kanka-shot: saves the whole screen into Pictures. */
#include <gtk/gtk.h>
int main(int argc, char **argv) {
    gtk_init(&argc, &argv); GdkWindow *r = gdk_get_default_root_window(); int w = gdk_window_get_width(r), h = gdk_window_get_height(r);
    GdkPixbuf *p = gdk_pixbuf_get_from_window(r, 0, 0, w, h); char *d = g_build_filename(g_get_home_dir(), "Pictures", NULL); g_mkdir_with_parents(d, 0755);
    GDateTime *t = g_date_time_new_now_local(); char *n = g_date_time_format(t, "Screen %Y-%m-%d %H.%M.%S.png"), *f = g_build_filename(d, n, NULL);
    return p && gdk_pixbuf_save(p, f, "png", NULL, NULL) ? 0 : 1;
}
