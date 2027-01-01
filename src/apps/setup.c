/* krox-setup [--auto] : asks for language, name, colours, then lets krox-install put KroxOS on the virtual disk.
   --auto: at the start of the session; says nothing when there is no disk to install on. KROX_INSTALL: another installer, for tests. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "theme.h"
static GtkWidget *win, *stack, *back, *next, *steps, *name_e, *kb, *disk_h, *disk_t, *disk_ok, *bar, *work_t, *end_h, *end_t;
static char state[64]; static gboolean tr = TRUE, busy, done, failed, update; static const char *theme = "obsidian"; static int at;
enum { P_LANG, P_NAME, P_LOOK, P_DISK, P_WORK, P_END, NPAGE };
static const char *const ids[NPAGE] = { "lang", "name", "look", "disk", "work", "end" };
static const char *const step_names[] = { "Language", "You", "Colours", "Disk", "Install" };
static char *user_name(void) { char *s = g_strstrip(g_strdup(gtk_entry_get_text(GTK_ENTRY(name_e)))); return s; }

/* The look file is the one the whole desktop reads, so a choice shows at once. */
static void save_look(void) {
    char p[600]; krox_look_path(p, sizeof p); char *dir = g_path_get_dirname(p); g_mkdir_with_parents(dir, 0755); g_free(dir);
    char *t = g_strdup_printf("theme=%s\nwall=%s\nanim=%d\nlang=%s\n", theme, krox_look().wall, krox_look().anim, tr ? "tr" : "en"); g_file_set_contents(p, t, -1, NULL); g_free(t); krox_lang_load(); krox_theme_load();
    glong stamp = (gint32)g_get_monotonic_time(); gdk_property_change(gdk_get_default_root_window(), gdk_atom_intern("_KROX_LOOK", FALSE), gdk_atom_intern("CARDINAL", FALSE), 32, GDK_PROP_MODE_REPLACE, (guchar *)&stamp, 1); gdk_display_flush(gdk_display_get_default());
}
static void build(void);
static void go(int p);
static const char *installer(void) { const char *t = g_getenv("KROX_INSTALL"); return t ? t : "/usr/sbin/krox-install"; }
static void ask_state(void) {
    char *out = NULL, *a[] = { (char *)"sudo", (char *)"-n", (char *)installer(), (char *)"check", NULL };
    snprintf(state, sizeof state, "none"); if (g_spawn_sync(NULL, a, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, &out, NULL, NULL, NULL) && out && *out) snprintf(state, sizeof state, "%s", g_strstrip(out));
    g_free(out); update = g_str_has_prefix(state, "installed");
}

/* ---- widgets ---- */
static GtkWidget *text(const char *t, const char *cls) { GtkWidget *l = gtk_label_new(t); gtk_label_set_xalign(GTK_LABEL(l), 0); gtk_label_set_line_wrap(GTK_LABEL(l), TRUE); gtk_label_set_max_width_chars(GTK_LABEL(l), 58); if (cls) krox_cls(l, cls); return l; }
static GtkWidget *page(int p, const char *title, const char *sub) { GtkWidget *b = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14); gtk_container_set_border_width(GTK_CONTAINER(b), 34); gtk_box_pack_start(GTK_BOX(b), text(title, "huge"), FALSE, FALSE, 0); if (sub) gtk_box_pack_start(GTK_BOX(b), text(sub, "muted"), FALSE, FALSE, 0); gtk_stack_add_named(GTK_STACK(stack), b, ids[p]); return b; }
static void rgb(cairo_t *c, unsigned k) { cairo_set_source_rgb(c, ((k >> 16) & 255) / 255., ((k >> 8) & 255) / 255., (k & 255) / 255.); }
static gboolean paint_steps(GtkWidget *w, cairo_t *c, gpointer u) { /* the left side: the mark, and where we are */
    (void)u; const Theme *t = krox_look().t; int W = gtk_widget_get_allocated_width(w), H = gtk_widget_get_allocated_height(w); rgb(c, t->panel); cairo_paint(c);
    rgb(c, t->accent); cairo_move_to(c, 0, 0); cairo_line_to(c, W, 0); cairo_line_to(c, W - 96 * .36, 96); cairo_line_to(c, 0, 96); cairo_fill(c);
    double s = 44, x = 30, y = 26, d = s * .24, sl = s * .36; rgb(c, t->on);
    cairo_move_to(c, x + sl, y); cairo_line_to(c, x + sl + d, y); cairo_line_to(c, x + d, y + s); cairo_line_to(c, x, y + s); cairo_close_path(c);
    cairo_move_to(c, x + s * .98, y); cairo_line_to(c, x + s * 1.3, y); cairo_line_to(c, x + s * .76, y + s * .5); cairo_line_to(c, x + s * .96, y + s); cairo_line_to(c, x + s * .66, y + s); cairo_line_to(c, x + s * .44, y + s * .5); cairo_close_path(c); cairo_fill(c);
    int now = at >= P_WORK ? 4 : at;
    for (int i = 0; i < 5; i++) {
        double cy = 140 + i * 42; PangoLayout *l = gtk_widget_create_pango_layout(w, T(step_names[i])); PangoFontDescription *f = pango_font_description_new(); pango_font_description_set_family(f, "Barlow Semi Condensed"); pango_font_description_set_absolute_size(f, 17 * PANGO_SCALE); pango_font_description_set_weight(f, i == now ? 700 : 500); pango_layout_set_font_description(l, f); int lh; pango_layout_get_pixel_size(l, NULL, &lh);
        if (i == now) { rgb(c, t->accent); cairo_move_to(c, 6, cy - 15); cairo_line_to(c, 12, cy - 15); cairo_line_to(c, 6 - 4, cy + 15); cairo_line_to(c, 0, cy + 15); cairo_line_to(c, 0, cy - 15); cairo_fill(c); }
        rgb(c, i == now ? t->text : t->muted); cairo_move_to(c, 30, cy - lh / 2.); pango_cairo_show_layout(c, l); if (i < now || done) { cairo_set_line_width(c, 2.4); rgb(c, t->accent); cairo_move_to(c, W - 40, cy); cairo_line_to(c, W - 35, cy + 5); cairo_line_to(c, W - 26, cy - 6); cairo_stroke(c); }
        pango_font_description_free(f); g_object_unref(l);
    }
    (void)H; return TRUE;
}
static gboolean paint_swatch(GtkWidget *w, cairo_t *c, gpointer u) {
    const Theme *t = u; int W = gtk_widget_get_allocated_width(w), H = gtk_widget_get_allocated_height(w); unsigned k[] = { t->base, t->panel, t->accent, t->accent }; double x[] = { 0, .30, .52, .86 }, wd[] = { 2, .16, .28, .03 };
    for (int i = 0; i < 4; i++) { double s = i ? H * .36 : 0; rgb(c, k[i]); cairo_move_to(c, x[i] * W + s, 0); cairo_line_to(c, (x[i] + wd[i]) * W + s, 0); cairo_line_to(c, (x[i] + wd[i]) * W, H); cairo_line_to(c, x[i] * W, H); cairo_fill(c); }
    return TRUE;
}

/* ---- the pages ---- */
static void on_lang(GtkButton *b, gpointer v) { (void)b; tr = GPOINTER_TO_INT(v); save_look(); build(); go(P_NAME); }
static void on_theme(GtkToggleButton *b, gpointer id) { if (gtk_toggle_button_get_active(b)) { theme = id; save_look(); gtk_widget_queue_draw(win); } }
static void fresh_buttons(void) {
    gboolean can = TRUE; if (at == P_NAME) { char *n = user_name(); can = *n != 0; g_free(n); } if (at == P_DISK) can = update || ((g_str_has_prefix(state, "empty") || !strcmp(state, "half")) && gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(disk_ok)));
    if (failed && at == P_END) can = TRUE;
    gtk_widget_set_sensitive(next, can); gtk_widget_set_visible(next, at != P_LANG && at != P_WORK); gtk_widget_set_visible(back, (at > P_LANG && at < P_WORK) || (at == P_END && !failed));
    gtk_button_set_label(GTK_BUTTON(next), T(at == P_DISK ? update ? "Update" : "Install it" : at == P_END ? failed ? "Close" : "Restart" : "Next")); gtk_button_set_label(GTK_BUTTON(back), T(at == P_END ? "Later" : "Back"));
}
static void show_disk(void) {
    char *h, *t; gboolean ask = FALSE;
    if (g_str_has_prefix(state, "empty ")) { double gb = g_ascii_strtod(state + 6, NULL) / 1e9; h = g_strdup_printf(T("Empty virtual disk, %.0f GB"), gb); t = g_strdup(T("KroxOS is copied to it, and what you save stays there. On your computer it is one file next to the start script; the file grows only as you fill it. The real disks of your computer are not touched.")); ask = TRUE; }
    else if (!strcmp(state, "half")) { h = g_strdup(T("An installation that was not finished")); t = g_strdup(T("The virtual disk was started on, but the copy did not end. It is made anew.")); ask = TRUE; }
    else if (update) { h = g_strdup_printf(T("KroxOS %s is on the virtual disk"), state + 10); t = g_strdup(T("The system is replaced by the one on this disc. Your files, programs and settings stay.")); }
    else if (!strcmp(state, "running")) { h = g_strdup(T("KroxOS is installed already")); t = g_strdup(T("You are using it right now.")); }
    else if (!strcmp(state, "nocd")) { h = g_strdup(T("The disc is not there")); t = g_strdup(T("The installer reads KroxOS from its disc. Start again with the first line of the menu.")); }
    else if (!strcmp(state, "small")) { h = g_strdup(T("The virtual disk is too small")); t = g_strdup(T("At least 12 GB are needed.")); }
    else if (!strcmp(state, "full")) { h = g_strdup(T("There is something on the virtual disk")); t = g_strdup(T("The installer only uses an empty disk, so nothing was touched.")); }
    else { h = g_strdup(T("There is no virtual disk")); t = g_strdup(T("The start script krox-ac.sh makes one. Real disks are never offered here.")); }
    gtk_label_set_text(GTK_LABEL(disk_h), h); gtk_label_set_text(GTK_LABEL(disk_t), t); gtk_widget_set_visible(disk_ok, ask); g_free(h); g_free(t);
}
static void finish(gboolean ok, const char *why) {
    busy = FALSE; failed = !ok; done = ok; char *n = user_name();
    if (ok) { char *h = g_strdup_printf(T("Ready, %s!"), *n ? n : "Krox"); gtk_label_set_text(GTK_LABEL(end_h), update ? "The update is done" : h); g_free(h); gtk_label_set_text(GTK_LABEL(end_t), "Every byte was read back and compared. Restart now: from then on KroxOS starts from its own disk and your files stay."); }
    else { gtk_label_set_text(GTK_LABEL(end_h), "It did not work"); gtk_label_set_text(GTK_LABEL(end_t), !strcmp(why, "verify") ? "What was written is not what was read. The disc file or the disk of your computer may be damaged." : !strcmp(why, "room") || !strcmp(why, "write") ? "The virtual disk could not be written. Is there room left on your computer? KroxOS needs about 4 GB." : "The virtual disk changed in the meantime. Start the installer again."); }
    g_free(n); go(P_END);
}
static void on_line(GObject *o, GAsyncResult *r, gpointer u) {
    (void)u; char *l = g_data_input_stream_read_line_finish_utf8(G_DATA_INPUT_STREAM(o), r, NULL, NULL); static char err[40]; static gboolean end;
    if (!l) { g_object_unref(o); gboolean ok = end && !err[0]; finish(ok, err[0] ? err : "write"); err[0] = 0; end = FALSE; return; }
    if (l[0] == 'P') gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(bar), CLAMP(atoi(l + 2), 0, 100) / 100.);
    else if (l[0] == 'E') snprintf(err, sizeof err, "%.38s", l + 2);
    else if (l[0] == 'S') { const char *s = l + 2; if (!strcmp(s, "done")) end = TRUE; gtk_label_set_text(GTK_LABEL(work_t), !strcmp(s, "disk") ? "Preparing the disk" : !strcmp(s, "copy") ? "Copying KroxOS" : !strcmp(s, "verify") ? "Checking every byte" : "Last touches"); }
    g_free(l); g_data_input_stream_read_line_async(G_DATA_INPUT_STREAM(o), G_PRIORITY_DEFAULT, NULL, on_line, NULL);
}
static void begin(void) {
    char *n = user_name(); const char *k = gtk_combo_box_get_active_id(GTK_COMBO_BOX(kb)); const char *a[] = { "sudo", "-n", installer(), update ? "update" : "install", n, theme, tr ? "tr" : "en", k ? k : "tr,us", NULL }; if (update) a[4] = NULL;
    busy = TRUE; go(P_WORK); GSubprocess *s = g_subprocess_newv(a, G_SUBPROCESS_FLAGS_STDOUT_PIPE, NULL); g_free(n); if (!s) { finish(FALSE, "write"); return; }
    GDataInputStream *in = g_data_input_stream_new(g_subprocess_get_stdout_pipe(s)); g_data_input_stream_read_line_async(in, G_PRIORITY_DEFAULT, NULL, on_line, NULL); g_object_set_data_full(G_OBJECT(in), "s", s, g_object_unref);
}
static void go(int p) { at = p; if (p == P_DISK) { ask_state(); show_disk(); } gtk_stack_set_visible_child_name(GTK_STACK(stack), ids[p]); if (p == P_NAME) gtk_widget_grab_focus(name_e); fresh_buttons(); gtk_widget_queue_draw(steps); }
static void on_next(void) {
    if (at == P_DISK) begin();
    else if (at == P_END) { if (failed) gtk_main_quit(); else { const char *a[] = { "systemctl", "reboot", NULL }; GSubprocess *s = g_subprocess_newv(a, 0, NULL); if (s) g_object_unref(s); } }
    else go(at + 1);
}
static void on_enter(void) { if (at == P_NAME && gtk_widget_get_sensitive(next)) go(P_LOOK); }
static void on_back(void) { if (at == P_END) gtk_main_quit(); else go(at - 1); }
static void on_kb(GtkComboBox *c, gpointer u) { (void)u; const char *a[] = { "setxkbmap", "-layout", gtk_combo_box_get_active_id(c), NULL }; if (!a[2]) return; GSubprocess *s = g_subprocess_newv(a, 0, NULL); if (s) g_object_unref(s); }
static gboolean on_close(GtkWidget *w, GdkEvent *e, gpointer u) { (void)w; (void)e; (void)u; return busy; }     /* not in the middle of writing */
static void build(void) {
    char *old = name_e ? user_name() : g_strdup(""); GList *k = gtk_container_get_children(GTK_CONTAINER(stack)); for (GList *l = k; l; l = l->next) gtk_widget_destroy(l->data); g_list_free(k); gtk_window_set_title(GTK_WINDOW(win), "Install KroxOS");
    GtkWidget *b = page(P_LANG, "KroxOS", NULL), *g, *w, *first = NULL; gtk_box_pack_start(GTK_BOX(b), text("Hangi dilde konuşalım?   Which language shall we use?", NULL), FALSE, FALSE, 0); g = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12); gtk_widget_set_margin_top(g, 16);
    for (int i = 0; i < 2; i++) { w = gtk_button_new_with_label(i ? "English" : "Türkçe"); if (tr == !i) krox_cls(w, "go"); gtk_widget_set_size_request(w, 190, 74); g_signal_connect(w, "clicked", G_CALLBACK(on_lang), GINT_TO_POINTER(!i)); gtk_box_pack_start(GTK_BOX(g), w, FALSE, FALSE, 0); } gtk_box_pack_start(GTK_BOX(b), g, FALSE, FALSE, 0);
    b = page(P_NAME, "What shall we call you?", "The computer gets this name too."); name_e = gtk_entry_new(); gtk_entry_set_max_length(GTK_ENTRY(name_e), 30); gtk_entry_set_text(GTK_ENTRY(name_e), old); g_free(old); g_signal_connect(name_e, "activate", G_CALLBACK(on_enter), NULL); gtk_widget_set_size_request(name_e, 320, -1); gtk_widget_set_halign(name_e, GTK_ALIGN_START); g_signal_connect(name_e, "changed", G_CALLBACK(fresh_buttons), NULL); gtk_box_pack_start(GTK_BOX(b), name_e, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(b), text("Keyboard", "muted"), FALSE, FALSE, 0); kb = gtk_combo_box_text_new(); gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(kb), "tr,us", "Turkish Q, then US"); gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(kb), "tr(f),us", "Turkish F, then US"); gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(kb), "us,tr", "US, then Turkish Q"); gtk_combo_box_set_active(GTK_COMBO_BOX(kb), 0); g_signal_connect(kb, "changed", G_CALLBACK(on_kb), NULL); gtk_widget_set_halign(kb, GTK_ALIGN_START); gtk_box_pack_start(GTK_BOX(b), kb, FALSE, FALSE, 0);
    b = page(P_LOOK, "Pick your colours", "It changes at once. You can change it later in Settings."); g = gtk_grid_new(); gtk_grid_set_row_spacing(GTK_GRID(g), 10); gtk_grid_set_column_spacing(GTK_GRID(g), 10);
    for (int i = 0; i < KROX_NTHEMES; i++) {
        const Theme *t = &krox_themes[i]; GtkWidget *r = gtk_radio_button_new_from_widget(GTK_RADIO_BUTTON(first)), *v = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0), *a = gtk_drawing_area_new(), *n = gtk_label_new(t->name); if (!first) first = r;
        gtk_toggle_button_set_mode(GTK_TOGGLE_BUTTON(r), FALSE); krox_cls(r, "swatch"); gtk_widget_set_size_request(a, 150, 76); g_signal_connect(a, "draw", G_CALLBACK(paint_swatch), (gpointer)t); gtk_widget_set_margin_top(n, 6); gtk_widget_set_margin_bottom(n, 6);
        gtk_box_pack_start(GTK_BOX(v), a, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(v), n, FALSE, FALSE, 0); gtk_container_add(GTK_CONTAINER(r), v); if (!strcmp(t->id, theme)) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(r), TRUE);
        g_signal_connect(r, "toggled", G_CALLBACK(on_theme), (gpointer)t->id); gtk_grid_attach(GTK_GRID(g), r, i % 3, i / 3, 1, 1);
    }
    gtk_box_pack_start(GTK_BOX(b), g, FALSE, FALSE, 0);
    b = page(P_DISK, "Where does it go?", NULL); disk_h = text("", "big"); disk_t = text("", NULL); gtk_box_pack_start(GTK_BOX(b), disk_h, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(b), disk_t, FALSE, FALSE, 0); disk_ok = gtk_check_button_new_with_label("Yes, install on this virtual disk"); g_signal_connect(disk_ok, "toggled", G_CALLBACK(fresh_buttons), NULL); gtk_box_pack_start(GTK_BOX(b), disk_ok, FALSE, FALSE, 8);
    b = page(P_WORK, "KroxOS is being installed", "Do not close the virtual machine until it is done."); work_t = text("", NULL); bar = gtk_progress_bar_new(); gtk_box_pack_start(GTK_BOX(b), work_t, FALSE, FALSE, 10); gtk_box_pack_start(GTK_BOX(b), bar, FALSE, FALSE, 0);
    b = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14); gtk_container_set_border_width(GTK_CONTAINER(b), 34); end_h = text("", "huge"); end_t = text("", NULL); gtk_box_pack_start(GTK_BOX(b), end_h, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(b), end_t, FALSE, FALSE, 0); gtk_stack_add_named(GTK_STACK(stack), b, ids[P_END]);
    gtk_widget_show_all(stack);
}
int main(int argc, char **argv) {
    gtk_init(&argc, &argv); ask_state(); if (argc > 1 && !strcmp(argv[1], "--auto") && !g_str_has_prefix(state, "empty") && !g_str_has_prefix(state, "installed") && strcmp(state, "half")) return 0;
    Look l = krox_look(); theme = l.t->id; tr = l.tr; krox_theme(); win = gtk_window_new(GTK_WINDOW_TOPLEVEL); gtk_window_set_default_size(GTK_WINDOW(win), 760, 480); gtk_window_set_icon_name(GTK_WINDOW(win), "krox-setup"); gtk_window_set_position(GTK_WINDOW(win), GTK_WIN_POS_CENTER);
    GtkWidget *h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0), *v = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0), *f = krox_cls(gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8), "bar"); gtk_widget_set_size_request(f, -1, 52); steps = gtk_drawing_area_new(); gtk_widget_set_size_request(steps, 190, -1); g_signal_connect(steps, "draw", G_CALLBACK(paint_steps), NULL); stack = gtk_stack_new();
    next = krox_cls(gtk_button_new_with_label("Next"), "go"); back = gtk_button_new_with_label("Back"); g_signal_connect_swapped(next, "clicked", G_CALLBACK(on_next), NULL); g_signal_connect_swapped(back, "clicked", G_CALLBACK(on_back), NULL); gtk_box_pack_end(GTK_BOX(f), next, FALSE, FALSE, 0); gtk_box_pack_end(GTK_BOX(f), back, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(v), stack, TRUE, TRUE, 0); gtk_box_pack_start(GTK_BOX(v), f, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(h), steps, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(h), v, TRUE, TRUE, 0); gtk_container_add(GTK_CONTAINER(win), h);
    gtk_widget_set_can_default(next, TRUE); gtk_window_set_default(GTK_WINDOW(win), next); build(); g_signal_connect(win, "delete-event", G_CALLBACK(on_close), NULL); g_signal_connect(win, "destroy", G_CALLBACK(gtk_main_quit), NULL); gtk_widget_show_all(win); go(update ? P_DISK : P_LANG); gtk_main(); return 0;
}
