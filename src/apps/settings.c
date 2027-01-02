#define _GNU_SOURCE
#include <stdbool.h>
/* krox-settings [PAGE] : look screen sound wifi bluetooth windows touch keyboard keys power security rights apps storage time date update about */
#include <sys/utsname.h>
#include <math.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include "theme.h"
#include "../common/box.h"
static GtkWidget *win, *stack, *wifi_list, *wifi_note, *vol, *vol_note, *mute, *modes, *ramv; static gboolean quiet;
typedef void (*Done)(gboolean, const char *, gpointer); typedef struct { Done f; gpointer u; } Call;
static void ran(GObject *o, GAsyncResult *r, gpointer p) {
    Call *c = p; char *out = NULL, *err = NULL; gboolean ok = g_subprocess_communicate_utf8_finish(G_SUBPROCESS(o), r, &out, &err, NULL) && g_subprocess_get_successful(G_SUBPROCESS(o));
    if (c->f) c->f(ok, ok || !err || !*err ? out ? out : "" : err, c->u);
    g_free(out); g_free(err); g_free(c); g_object_unref(o);
}
static void run(Done f, gpointer u, const char *const *argv) {
    GSubprocess *s = g_subprocess_newv(argv, G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_PIPE, NULL); if (!s) { if (f) f(FALSE, "", u); return; }
    Call *c = g_new(Call, 1); c->f = f; c->u = u; g_subprocess_communicate_utf8_async(s, NULL, NULL, ran, c);
}
#define RUN(f, u, ...) do { const char *a_[] = { __VA_ARGS__, NULL }; run(f, u, a_); } while (0)
static GtkWidget *text(const char *t, const char *cls) { GtkWidget *l = gtk_label_new(t); gtk_label_set_xalign(GTK_LABEL(l), 0); gtk_label_set_line_wrap(GTK_LABEL(l), TRUE); if (cls) krox_cls(l, cls); return l; }
static GtkWidget *page(const char *id, const char *title) { GtkWidget *b = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14), *w = gtk_scrolled_window_new(NULL, NULL); gtk_container_set_border_width(GTK_CONTAINER(b), 26); gtk_box_pack_start(GTK_BOX(b), text(title, "huge2"), FALSE, FALSE, 0); gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(w), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC); gtk_container_add(GTK_CONTAINER(w), b); gtk_stack_add_titled(GTK_STACK(stack), w, id, title); return b; }
static void clear(GtkWidget *c) { GList *k = gtk_container_get_children(GTK_CONTAINER(c)); for (GList *l = k; l; l = l->next) gtk_widget_destroy(l->data); g_list_free(k); }

/* screen */
static char *out_name, *old_mode; static int keep_left; static GtkWidget *keep_dlg;
static void ask_modes(void);
static gboolean keep_tick(gpointer l) { if (!keep_dlg) return FALSE; if (--keep_left <= 0) { gtk_dialog_response(GTK_DIALOG(keep_dlg), GTK_RESPONSE_CANCEL); return FALSE; } char *t = g_strdup_printf(T("Going back in %d seconds."), keep_left); gtk_label_set_text(GTK_LABEL(l), t); g_free(t); return TRUE; }
static void mode_set(gboolean ok, const char *o, gpointer u) {
    (void)o; (void)u; if (!ok) { krox_say(GTK_WINDOW(win), "The screen refused that size", "Nothing was changed.", "OK", NULL); ask_modes(); return; }
    /* a black screen fixes itself */
    keep_dlg = gtk_dialog_new_with_buttons(T("Keep this size?"), GTK_WINDOW(win), GTK_DIALOG_MODAL, T("Go back"), GTK_RESPONSE_CANCEL, NULL); krox_cls(gtk_dialog_add_button(GTK_DIALOG(keep_dlg), "Keep", GTK_RESPONSE_OK), "go");
    GtkWidget *b = gtk_dialog_get_content_area(GTK_DIALOG(keep_dlg)), *l = text("Going back in 12 seconds.", NULL); gtk_container_set_border_width(GTK_CONTAINER(b), 20); gtk_box_pack_start(GTK_BOX(b), l, FALSE, FALSE, 10); gtk_widget_show_all(keep_dlg);
    keep_left = 12; guint id = g_timeout_add_seconds(1, keep_tick, l); int r = gtk_dialog_run(GTK_DIALOG(keep_dlg)); if (keep_left > 0) g_source_remove(id); gtk_widget_destroy(keep_dlg); keep_dlg = NULL;
    if (r != GTK_RESPONSE_OK && old_mode) RUN(NULL, NULL, "xrandr", "--output", out_name, "--mode", old_mode);
    g_timeout_add(600, (GSourceFunc)(void (*)(void))ask_modes, NULL);
}
static void on_mode(GtkComboBox *c, gpointer u) { (void)u; if (quiet) return; char *m = gtk_combo_box_text_get_active_text(GTK_COMBO_BOX_TEXT(c)); if (m && out_name && g_strcmp0(m, old_mode)) RUN(mode_set, NULL, "xrandr", "--output", out_name, "--mode", m); g_free(m); }
static void got_modes(gboolean ok, const char *o, gpointer u) {
    (void)u; if (!ok) return;
    quiet = TRUE; gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(modes)); char **l = g_strsplit(o, "\n", -1); gboolean in = FALSE; int n = 0; char *last = NULL; g_clear_pointer(&out_name, g_free);
    for (int i = 0; l[i]; i++) {
        if (l[i][0] != ' ') { if (out_name) in = FALSE; else if (strstr(l[i], " connected")) { in = TRUE; out_name = g_strndup(l[i], strcspn(l[i], " ")); } continue; }
        if (!in) continue;
        char *t = g_strstrip(g_strdup(l[i])), *m = g_strndup(t, strcspn(t, " ")); if (strchr(m, 'x') && g_strcmp0(m, last)) { gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(modes), m); if (strchr(t, '*')) { gtk_combo_box_set_active(GTK_COMBO_BOX(modes), n); g_free(old_mode); old_mode = g_strdup(m); } n++; g_free(last); last = g_strdup(m); }
        g_free(m); g_free(t);
    }
    g_free(last); g_strfreev(l); quiet = FALSE;
}
static void ask_modes(void) { RUN(got_modes, NULL, "xrandr", "--query"); }

/* sound */
static void got_vol(gboolean ok, const char *o, gpointer u) {
    (void)u; const char *v = ok ? strstr(o, "Volume: ") : NULL; quiet = TRUE; gtk_widget_set_sensitive(vol, v != NULL); gtk_widget_set_sensitive(mute, v != NULL);
    if (v) { gtk_range_set_value(GTK_RANGE(vol), round(g_ascii_strtod(v + 8, NULL) * 100)); gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(mute), strstr(o, "MUTED") != NULL); }
    gtk_label_set_text(GTK_LABEL(vol_note), v ? "You can also scroll on the sound part of the bar." : "No speakers or headphones were found."); quiet = FALSE;
}
static void on_vol(GtkRange *r, gpointer u) { (void)u; if (quiet) return; char *t = g_strdup_printf("%d%%", (int)gtk_range_get_value(r)); RUN(NULL, NULL, "wpctl", "set-volume", "@DEFAULT_AUDIO_SINK@", t); g_free(t); }
static void tone_end(gboolean ok, const char *o, gpointer u) { (void)o; (void)u; if (!ok) gtk_label_set_text(GTK_LABEL(vol_note), "The sound could not be played."); }
static void on_tone(GtkWidget *w, gpointer u) { (void)w; (void)u; RUN(tone_end, NULL, "krox-tone"); }
static void on_mute(GtkToggleButton *b, gpointer u) { (void)u; if (!quiet) RUN(NULL, NULL, "wpctl", "set-mute", "@DEFAULT_AUDIO_SINK@", gtk_toggle_button_get_active(b) ? "1" : "0"); }

/* wifi */
static void scan(gboolean fresh);
static void joined(gboolean ok, const char *o, gpointer u) {
    if (ok) { char *t = g_strdup_printf(T("Connected to %s"), (char *)u); gtk_label_set_text(GTK_LABEL(wifi_note), t); g_free(t); }
    else { gtk_label_set_text(GTK_LABEL(wifi_note), "Not connected"); char *why = NULL; if (g_str_has_prefix(o, "krox:") && !strstr(o, "password is wrong")) { why = g_strdup(o + 5); g_strchomp(why); } krox_say(GTK_WINDOW(win), "Could not connect", why && *why ? T(why) : strstr(o, "password is wrong") || strstr(o, "ecrets") || strstr(o, "property is invalid") ? "The password is wrong. Check capital letters and the TR/US layout on the bar." : "The network did not answer. Move closer or try again.", "OK", NULL); g_free(why); RUN(NULL, NULL, "nmcli", "connection", "delete", "id", (char *)u); }
    g_free(u); scan(FALSE);
}
static void join(GtkWidget *b, gpointer u) {
    (void)u; const char *ssid = g_object_get_data(G_OBJECT(b), "ssid"); gboolean open = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(b), "open")); char *pw = NULL;
    if (!open) {
        GtkWidget *dl = gtk_dialog_new_with_buttons(ssid, GTK_WINDOW(win), GTK_DIALOG_MODAL, T("Cancel"), GTK_RESPONSE_CANCEL, NULL), *e = gtk_entry_new(), *bx = gtk_dialog_get_content_area(GTK_DIALOG(dl)), *sh = gtk_check_button_new_with_label("Show password");
        krox_cls(gtk_dialog_add_button(GTK_DIALOG(dl), "Connect", GTK_RESPONSE_OK), "go"); gtk_dialog_set_default_response(GTK_DIALOG(dl), GTK_RESPONSE_OK); gtk_entry_set_visibility(GTK_ENTRY(e), FALSE); gtk_entry_set_activates_default(GTK_ENTRY(e), TRUE); gtk_entry_set_width_chars(GTK_ENTRY(e), 32);
        g_object_bind_property(sh, "active", e, "visibility", G_BINDING_DEFAULT); gtk_container_set_border_width(GTK_CONTAINER(bx), 18); gtk_box_set_spacing(GTK_BOX(bx), 12); gtk_box_pack_start(GTK_BOX(bx), text("Wi-Fi password", NULL), FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(bx), e, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(bx), sh, FALSE, FALSE, 0); gtk_widget_show_all(dl);
        if (gtk_dialog_run(GTK_DIALOG(dl)) == GTK_RESPONSE_OK) pw = g_strdup(gtk_entry_get_text(GTK_ENTRY(e))); gtk_widget_destroy(dl); if (!pw) return;
    }
    char *t = g_strdup_printf(T("Connecting to %s..."), ssid), *id = g_strdup(ssid); gtk_label_set_text(GTK_LABEL(wifi_note), t); g_free(t);
    if (pw) RUN(joined, id, "nmcli", "device", "wifi", "connect", ssid, "password", pw); else RUN(joined, id, "nmcli", "device", "wifi", "connect", ssid);
    g_free(pw);
}
static void got_wifi(gboolean ok, const char *o, gpointer u) {
    (void)u; clear(wifi_list); int n = 0; GHashTable *seen = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL); char **l = g_strsplit(ok ? o : "", "\n", -1);
    for (int i = 0; l[i]; i++) { /* IN-USE:SIGNAL:SECURITY:SSID, with \: inside names */
        char *f[4] = { l[i], NULL, NULL, NULL }; int k = 1; for (char *c = l[i]; *c && k < 4; c++) { if (*c == '\\' && c[1]) c++; else if (*c == ':') { *c = 0; f[k++] = c + 1; } }
        if (!f[3] || !*f[3]) continue;
        char *s = g_strcompress(f[3]), *vs = g_utf8_make_valid(s, -1); if (!g_hash_table_add(seen, g_strdup(s))) { g_free(s); g_free(vs); continue; }
        GtkWidget *b = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12), *nm = text(vs, NULL); gboolean on = f[0][0] == '*', op = !*f[2]; int sig = atoi(f[1]);
        char *d = g_strdup_printf("%s, %s", T(sig > 66 ? "strong" : sig > 33 ? "fine" : "weak"), T(op ? "open" : "password")); GtkWidget *bt = gtk_button_new_with_label(on ? "Connected" : "Connect"); gtk_widget_set_sensitive(bt, !on);
        g_object_set_data_full(G_OBJECT(bt), "ssid", s, g_free); g_object_set_data(G_OBJECT(bt), "open", GINT_TO_POINTER(op)); g_signal_connect(bt, "clicked", G_CALLBACK(join), NULL);
        gtk_box_pack_start(GTK_BOX(b), nm, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(b), text(d, "muted"), TRUE, TRUE, 0); gtk_box_pack_start(GTK_BOX(b), bt, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(wifi_list), b, FALSE, FALSE, 0); g_free(d); g_free(vs); n++;
    }
    if (!n) gtk_label_set_text(GTK_LABEL(wifi_note), "No Wi-Fi networks found. A network cable works without any setup.");
    else if (g_str_has_prefix(gtk_label_get_text(GTK_LABEL(wifi_note)), "Looking") || g_str_has_prefix(gtk_label_get_text(GTK_LABEL(wifi_note)), "No ")) gtk_label_set_text(GTK_LABEL(wifi_note), "");
    g_hash_table_destroy(seen); g_strfreev(l); gtk_widget_show_all(wifi_list);
}
static void scan(gboolean fresh) { if (fresh) gtk_label_set_text(GTK_LABEL(wifi_note), "Looking for networks..."); RUN(got_wifi, NULL, "nmcli", "-t", "-f", "IN-USE,SIGNAL,SECURITY,SSID", "device", "wifi", "list", "--rescan", fresh ? "yes" : "auto"); }
static void rescan(void) { scan(TRUE); }

/* look */
static void save_look(const char *theme, const char *wall, int anim) {
    Look l = krox_look(); char p[600]; krox_look_path(p, sizeof p); char *dir = g_path_get_dirname(p); g_mkdir_with_parents(dir, 0755); g_free(dir);
    char *t = g_strdup_printf("theme=%s\nwall=%s\nanim=%d\nlang=%s\n", theme ? theme : l.t->id, wall ? wall : l.wall, anim < 0 ? l.anim : anim, l.tr ? "tr" : "en"); g_file_set_contents(p, t, -1, NULL); g_free(t);
    gint32 stamp = (gint32)g_get_monotonic_time(); gdk_property_change(gdk_get_default_root_window(), gdk_atom_intern("_KROX_LOOK", FALSE), gdk_atom_intern("CARDINAL", FALSE), 32, GDK_PROP_MODE_REPLACE, (guchar *)(glong[]){ stamp }, 1); gdk_display_flush(gdk_display_get_default());
    krox_theme_load(); gtk_widget_queue_draw(win ? win : NULL);
}
static void on_lang(GtkToggleButton *b, gpointer tr) {
    if (!gtk_toggle_button_get_active(b) || krox_look().tr == !!tr) return;
    char p[600], *s = NULL; krox_look_path(p, sizeof p); save_look(NULL, NULL, -1); if (!g_file_get_contents(p, &s, NULL, NULL)) return; char *l = strstr(s, "\nlang="); if (l) *l = 0;
    char *t = g_strdup_printf("%s\nlang=%s\n", s, tr ? "tr" : "en"); g_file_set_contents(p, t, -1, NULL); g_free(t); g_free(s); save_look(NULL, NULL, -1);
    execlp("krox-settings", "krox-settings", "look", (char *)NULL);          /* the window comes back in the other language */
}
static void on_theme(GtkToggleButton *b, gpointer id) { if (gtk_toggle_button_get_active(b)) save_look(id, NULL, -1); }
static gboolean paint_swatch(GtkWidget *w, cairo_t *c, gpointer u) {
    const Theme *t = u; int W = gtk_widget_get_allocated_width(w), H = gtk_widget_get_allocated_height(w); unsigned k[] = { t->base, t->panel, t->accent, t->accent }; double x[] = { 0, .30, .52, .86 }, wd[] = { 2, .16, .28, .03 };
    for (int i = 0; i < 4; i++) { double s = i ? H * .36 : 0; cairo_set_source_rgb(c, ((k[i] >> 16) & 255) / 255., ((k[i] >> 8) & 255) / 255., (k[i] & 255) / 255.); cairo_move_to(c, x[i] * W + s, 0); cairo_line_to(c, (x[i] + wd[i]) * W + s, 0); cairo_line_to(c, (x[i] + wd[i]) * W, H); cairo_line_to(c, x[i] * W, H); cairo_fill(c); }
    return TRUE;
}
static void pick_wall(void) {
    GtkWidget *f = gtk_file_chooser_dialog_new(T("Pick a picture"), GTK_WINDOW(win), GTK_FILE_CHOOSER_ACTION_OPEN, T("Cancel"), GTK_RESPONSE_CANCEL, T("Use it"), GTK_RESPONSE_OK, NULL); GtkFileFilter *ff = gtk_file_filter_new(); gtk_file_filter_add_pixbuf_formats(ff); gtk_file_chooser_set_filter(GTK_FILE_CHOOSER(f), ff); gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(f), g_get_home_dir());
    if (gtk_dialog_run(GTK_DIALOG(f)) == GTK_RESPONSE_OK) { char *p = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(f)); if (p) save_look(NULL, p, -1); g_free(p); } gtk_widget_destroy(f);
}
static void wall_lines(void) { save_look(NULL, "", -1); }
static void wall_plain(void) { save_look(NULL, "plain", -1); }
static gboolean on_anim(GtkSwitch *s, gboolean on, gpointer u) { (void)s; (void)u; save_look(NULL, NULL, on); return FALSE; }
static void look_page(GtkWidget *b) {
    GtkWidget *g = gtk_grid_new(), *first = NULL, *h; Look l = krox_look(); gtk_grid_set_row_spacing(GTK_GRID(g), 10); gtk_grid_set_column_spacing(GTK_GRID(g), 10);
    gtk_box_pack_start(GTK_BOX(b), text("Colours", "muted"), FALSE, FALSE, 0);
    for (int i = 0; i < KROX_NTHEMES; i++) {
        const Theme *t = &krox_themes[i]; GtkWidget *r = gtk_radio_button_new_from_widget(GTK_RADIO_BUTTON(first)), *v = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0), *a = gtk_drawing_area_new(), *n = gtk_label_new(t->name); if (!first) first = r;
        gtk_toggle_button_set_mode(GTK_TOGGLE_BUTTON(r), FALSE); krox_cls(r, "swatch"); gtk_widget_set_size_request(a, 150, 76); g_signal_connect(a, "draw", G_CALLBACK(paint_swatch), (gpointer)t); gtk_widget_set_margin_top(n, 6); gtk_widget_set_margin_bottom(n, 6);
        gtk_box_pack_start(GTK_BOX(v), a, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(v), n, FALSE, FALSE, 0); gtk_container_add(GTK_CONTAINER(r), v); if (t == l.t) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(r), TRUE);
        g_signal_connect(r, "toggled", G_CALLBACK(on_theme), (gpointer)t->id); gtk_grid_attach(GTK_GRID(g), r, i % 3, i / 3, 1, 1);
    }
    gtk_box_pack_start(GTK_BOX(b), g, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(b), text("Wallpaper", "muted"), FALSE, FALSE, 0); h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    static const struct { const char *n; void (*f)(void); } w[] = { { "Krox lines", wall_lines }, { "Plain", wall_plain }, { "Your picture...", pick_wall } }; for (int i = 0; i < 3; i++) { GtkWidget *q = gtk_button_new_with_label(w[i].n); g_signal_connect_swapped(q, "clicked", G_CALLBACK(w[i].f), NULL); gtk_box_pack_start(GTK_BOX(h), q, FALSE, FALSE, 0); }
    gtk_box_pack_start(GTK_BOX(b), h, FALSE, FALSE, 0); h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 14); GtkWidget *s = gtk_switch_new(); gtk_switch_set_active(GTK_SWITCH(s), l.anim); g_signal_connect(s, "state-set", G_CALLBACK(on_anim), NULL);
    gtk_box_pack_start(GTK_BOX(h), text("Moving windows", NULL), FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(h), s, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(b), h, FALSE, FALSE, 0);
    h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 14); gtk_box_pack_start(GTK_BOX(h), text("Language", NULL), FALSE, FALSE, 0); GtkWidget *q = NULL;
    for (int i = 0; i < 2; i++) { GtkWidget *r = gtk_radio_button_new_with_label_from_widget(GTK_RADIO_BUTTON(q), i ? "English" : "Türkçe"); if (!q) q = r; if (l.tr == !i) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(r), TRUE); g_signal_connect(r, "toggled", G_CALLBACK(on_lang), GINT_TO_POINTER(!i)); gtk_box_pack_start(GTK_BOX(h), r, FALSE, FALSE, 0); }
    gtk_box_pack_start(GTK_BOX(b), h, FALSE, FALSE, 0);
}

/* network: says what is true before it lists anything */
static GtkWidget *net_note;
static gboolean net_card; static void got_net(gboolean ok, const char *o, gpointer u);
static gboolean net_again(gpointer u) { (void)u; static int n; if (net_card || n++ > 40) return FALSE; RUN(got_net, NULL, "nmcli", "-t", "-f", "TYPE,STATE,CONNECTION", "device"); return TRUE; }      /* a card takes some seconds to wake: who opens this early still gets to see it */
static void got_net(gboolean ok, const char *o, gpointer u) {
    gboolean waking = ok && strstr(o, "wifi:waking:") != NULL;
    (void)u; gboolean card = FALSE; char *wired = NULL, *wifi = NULL, **l = g_strsplit(ok ? o : "", "\n", -1);
    for (int i = 0; l[i]; i++) { char **f = g_strsplit(l[i], ":", 4); if (g_strv_length(f) >= 3) { gboolean on = g_str_has_prefix(f[1], "connected"); if (!strcmp(f[0], "wifi") && strcmp(f[1], "waking")) { card = TRUE; if (on) { g_free(wifi); wifi = g_strdup(f[2]); } } else if (!strcmp(f[0], "ethernet") && on) { g_free(wired); wired = g_strdup(f[2]); } } g_strfreev(f); }
    g_strfreev(l); char *t = wired ? g_strdup("You are online through a cable.") : wifi ? g_strdup_printf(T("You are online through %s."), wifi) : g_strdup("You are not online.");
    gtk_label_set_text(GTK_LABEL(net_note), t); g_free(t); g_free(wired); g_free(wifi);
    gtk_widget_set_visible(gtk_widget_get_parent(gtk_widget_get_parent(wifi_list)), card); GtkWidget *again = g_object_get_data(G_OBJECT(wifi_list), "again"); if (again) gtk_widget_set_visible(again, card);
    net_card = card; if (card) scan(TRUE); else gtk_label_set_text(GTK_LABEL(wifi_note), waking ? "The Wi-Fi card is waking up..." : g_file_test("/run/krox/wifi.failed", G_FILE_TEST_EXISTS) ? "The Wi-Fi card is here, but it did not start. What went wrong is written in /run/krox/wifi.log" : "This computer has no Wi-Fi card that KroxOS can use. In a virtual machine that is normal: it shares the internet of the computer it runs on, and sees it as a cable.");
}

/* keyboard */
static void on_layout(GtkComboBox *c, gpointer u) { (void)u; const char *id = gtk_combo_box_get_active_id(c); if (id) RUN(NULL, NULL, "setxkbmap", "-layout", id); if (id) { char *p = g_build_filename(g_get_home_dir(), ".config/krox/keyboard", NULL); g_file_set_contents(p, id, -1, NULL); g_free(p); } }

/* updates: krox-update does the work, this shows it */
static GtkWidget *up_h, *up_t, *up_go, *up_back, *up_bar; static int up_do;       /* what the button does: 0 looks, 1 installs, 2 restarts */
static void up_set(const char *h, const char *t, const char *b, int what) { gtk_label_set_text(GTK_LABEL(up_h), h); gtk_label_set_text(GTK_LABEL(up_t), t); up_do = what; gtk_widget_set_visible(up_go, b != NULL); if (b) gtk_button_set_label(GTK_BUTTON(up_go), T(b)); gtk_widget_set_sensitive(up_go, TRUE); }
static void got_up(gboolean ok, const char *o, gpointer u) {
    (void)ok; (void)u; char **l = g_strsplit(o ? o : "", "\n", -1); const char *s = l[0] ? l[0] : "", *notes = ""; for (int i = 1; l[0] && l[i]; i++) if (g_str_has_prefix(l[i], krox_lang ? "tr " : "en ")) notes = l[i] + 3;
    if (g_str_has_prefix(s, "new ")) { char **f = g_strsplit(s, " ", 3); double kb = f[1] && f[2] ? g_ascii_strtod(f[2], NULL) / 1024 : 0; char *h = g_strdup_printf(T("KroxOS %s is out"), f[1] ? f[1] : ""), *t = g_strdup_printf("%s\n\n%.0f KB", notes, kb); up_set(h, t, "Update", 1); g_free(h); g_free(t); g_strfreev(f); }
    else if (g_str_has_prefix(s, "ready ")) up_set(box_krox() ? "The update is here" : "The update is installed", box_krox() ? "Restart and let the daily KroxOS start once: it installs it for both kernels." : "It starts working after a restart.", "Restart", 2);
    else if (!strcmp(s, "none")) up_set("KroxOS is up to date", "", "Look again", 0);
    else if (!strcmp(s, "live") && g_file_test("/run/krox/cd/live/initrd-krox.img", G_FILE_TEST_EXISTS)) up_set("This stick does not keep anything yet", "Updates need a place to stay. Under Storage, press \"Keep my things on this stick\" first.", NULL, 0);
    else if (!strcmp(s, "live")) up_set("KroxOS is not installed yet", "Updates need a place to stay. Install KroxOS from the apps menu first.", NULL, 0);
    else if (!strcmp(s, "own")) up_set("Updates need a place to stay", "Nothing is saved on this start. Open the daily KroxOS once; it makes the space our own kernel saves in.", NULL, 0);
    else if (strcmp(s, "E signature")) up_set("The update page did not answer", "Check the internet and try again.", "Look again", 0);
    else up_set("The update was not taken", "It does not carry our signature, so nothing was installed.", "Look again", 0);
    g_strfreev(l);
}
static void up_look(void) { up_set("Looking for updates...", "", NULL, 0); RUN(got_up, NULL, "krox-update", "check"); }
static void up_line(GObject *o, GAsyncResult *r, gpointer u) {
    static char err[40]; static gboolean end; char *l = g_data_input_stream_read_line_finish_utf8(G_DATA_INPUT_STREAM(o), r, NULL, NULL); (void)u;
    if (!l) {
        g_object_unref(o); gtk_widget_hide(up_bar);
        if (end && !err[0]) up_set(box_krox() ? "The update is here" : "The update is installed", box_krox() ? "Restart and let the daily KroxOS start once: it installs it for both kernels." : "It starts working after a restart.", "Restart", 2);
        else up_set("The update was not installed", !strcmp(err, "room") ? "There is no room left on the disk." : !strcmp(err, "signature") ? "It does not carry our signature, so nothing was installed." : !strcmp(err, "base") ? "This one needs a newer disc. Download KroxOS anew; your files stay." : "Check the internet and try again. Nothing was changed.", "Look again", 0);
        err[0] = 0; end = FALSE; return;
    }
    if (l[0] == 'P') gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(up_bar), CLAMP(atoi(l + 2), 0, 100) / 100.); else if (l[0] == 'S') end = TRUE; else if (l[0] == 'E') snprintf(err, sizeof err, "%.38s", l + 2);
    g_free(l); g_data_input_stream_read_line_async(G_DATA_INPUT_STREAM(o), G_PRIORITY_DEFAULT, NULL, up_line, NULL);
}
static void on_up(void) {
    if (up_do == 0) { up_look(); return; } if (up_do == 2) { RUN(NULL, NULL, "systemctl", "reboot"); return; }
    const char *a[] = { "krox-update", "install", NULL }; GSubprocess *s = g_subprocess_newv(a, G_SUBPROCESS_FLAGS_STDOUT_PIPE, NULL); if (!s) return;
    gtk_label_set_text(GTK_LABEL(up_h), "Updating..."); gtk_widget_set_sensitive(up_go, FALSE); gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(up_bar), 0); gtk_widget_show(up_bar);
    GDataInputStream *in = g_data_input_stream_new(g_subprocess_get_stdout_pipe(s)); g_object_set_data_full(G_OBJECT(in), "s", s, g_object_unref); g_data_input_stream_read_line_async(in, G_PRIORITY_DEFAULT, NULL, up_line, NULL);
}
static void on_back_up(void) { if (krox_say(GTK_WINDOW(win), "Go back to the version before?", "Your files stay. It happens at the next start.", "Go back", "Keep") != GTK_RESPONSE_OK) return; RUN(NULL, NULL, "krox-update", "back"); up_set("The version before comes back", "It starts working after a restart.", "Restart", 2); gtk_widget_hide(up_back); }

/* about */
static gboolean ram(gpointer u) {
    (void)u; char *s = NULL; long t = 0, a = 0; if (!g_file_get_contents("/proc/meminfo", &s, NULL, NULL)) return FALSE;
    char *p = strstr(s, "MemTotal:"); if (p) t = strtol(p + 9, NULL, 10); p = strstr(s, "MemAvailable:"); if (p) a = strtol(p + 13, NULL, 10); g_free(s);
    char *o = g_strdup_printf(T("%ld MB of %ld MB in use"), (t - a) / 1024, t / 1024); gtk_label_set_text(GTK_LABEL(ramv), o); g_free(o); return TRUE;
}
static char *field(const char *f, const char *k) { char *s = NULL, *r = NULL; if (g_file_get_contents(f, &s, NULL, NULL)) { char *p = strstr(s, k); if (p && (p = strchr(p, ':'))) r = g_strstrip(g_strndup(p + 1, strcspn(p + 1, "\n"))); } g_free(s); return r ? r : g_strdup("Unknown"); }
static void row(GtkWidget *g, int y, const char *k, GtkWidget *v) { gtk_grid_attach(GTK_GRID(g), text(k, "muted"), 0, y, 1, 1); gtk_grid_attach(GTK_GRID(g), v, 1, y, 1, 1); }

#include "pages.h"
int main(int argc, char **argv) {
    { struct utsname u0; own = !uname(&u0) && !strcmp(u0.sysname, "Krox"); }
    char ver[60] = "KroxOS"; { char *v = NULL; if (g_file_get_contents("/usr/share/krox/version", &v, NULL, NULL)) snprintf(ver, sizeof ver, "KroxOS %.40s", g_strstrip(v)); g_free(v); }
    gtk_init(&argc, &argv); if (argc == 3 && !strcmp(argv[1], "--wall")) { krox_theme(); win = gtk_window_new(GTK_WINDOW_TOPLEVEL); char *f = g_canonicalize_filename(argv[2], NULL); save_look(NULL, f, -1); return 0; }
    krox_theme(); win = gtk_window_new(GTK_WINDOW_TOPLEVEL); gtk_window_set_title(GTK_WINDOW(win), "Settings"); gtk_window_set_default_size(GTK_WINDOW(win), 980, 690); gtk_window_set_icon_name(GTK_WINDOW(win), "krox-settings");
    GtkWidget *h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0), *b, *w, *g; stack = gtk_stack_new();
    look_page(page("look", "Look")); page_later("windows", "Windows", windows_page);
    b = page("screen", "Screen"); gtk_box_pack_start(GTK_BOX(b), text("Size", "muted"), FALSE, FALSE, 0); modes = gtk_combo_box_text_new(); gtk_widget_set_halign(modes, GTK_ALIGN_START); gtk_box_pack_start(GTK_BOX(b), modes, FALSE, FALSE, 0); g_signal_connect(modes, "changed", G_CALLBACK(on_mode), NULL);
    b = page("sound", "Sound"); gtk_box_pack_start(GTK_BOX(b), text("Volume", "muted"), FALSE, FALSE, 0); vol = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0, 100, 1); gtk_box_pack_start(GTK_BOX(b), vol, FALSE, FALSE, 0); mute = gtk_check_button_new_with_label("Mute"); gtk_box_pack_start(GTK_BOX(b), mute, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(b), btn("Play three notes", G_CALLBACK(on_tone), NULL), FALSE, FALSE, 0); vol_note = text("", "muted"); gtk_box_pack_start(GTK_BOX(b), vol_note, FALSE, FALSE, 0);
    g_signal_connect(vol, "value-changed", G_CALLBACK(on_vol), NULL); g_signal_connect(mute, "toggled", G_CALLBACK(on_mute), NULL);
    g_object_set_data(G_OBJECT(vol), "box", b); sound_more();
    b = page("wifi", "Internet"); net_note = text("", NULL); gtk_box_pack_start(GTK_BOX(b), net_note, FALSE, FALSE, 0); wifi_note = text("", "muted"); gtk_box_pack_start(GTK_BOX(b), wifi_note, FALSE, FALSE, 0); w = gtk_scrolled_window_new(NULL, NULL); wifi_list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8); gtk_widget_set_size_request(w, -1, 320); gtk_container_add(GTK_CONTAINER(w), wifi_list); gtk_box_pack_start(GTK_BOX(b), w, TRUE, TRUE, 0);
    w = gtk_button_new_with_label("Look again"); g_object_set_data(G_OBJECT(wifi_list), "again", w); gtk_widget_set_halign(w, GTK_ALIGN_START); g_signal_connect_swapped(w, "clicked", G_CALLBACK(rescan), NULL); gtk_box_pack_start(GTK_BOX(b), w, FALSE, FALSE, 0);
    b = page("keyboard", "Keyboard"); gtk_box_pack_start(GTK_BOX(b), text("Layouts", "muted"), FALSE, FALSE, 0); w = gtk_combo_box_text_new(); gtk_widget_set_halign(w, GTK_ALIGN_START); gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(w), "tr,us", "Turkish Q, then US"); gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(w), "tr(f),us", "Turkish F, then US"); gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(w), "us,tr", "US, then Turkish Q");
    gtk_combo_box_set_active(GTK_COMBO_BOX(w), 0); g_signal_connect(w, "changed", G_CALLBACK(on_layout), NULL); gtk_box_pack_start(GTK_BOX(b), w, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(b), text("Switch between the two with Super + Space, or click TR on the bar.", "muted"), FALSE, FALSE, 0);
    if (!own) { page_later("touch", "Mouse and touchpad", touch_page); page_later("bluetooth", "Bluetooth", bluetooth_page); page_later("date", "Date and time", date_page); } page_later("keys", "Shortcuts", keys_page); page_later("power", "Power and battery", power_page); page_later("security", "Antivirus", security_page); page_later("rights", "Permissions", rights_page); page_later("apps", "Apps", apps_page); page_later("storage", "Storage", storage_page); page_later("time", "Time machine", time_page);
    b = page("update", "Updates"); up_h = text("", NULL); up_t = text("", "muted"); up_bar = gtk_progress_bar_new(); up_go = krox_cls(gtk_button_new_with_label("Look again"), "go"); up_back = gtk_button_new_with_label("Go back to the version before");
    g_signal_connect_swapped(up_go, "clicked", G_CALLBACK(on_up), NULL); g_signal_connect_swapped(up_back, "clicked", G_CALLBACK(on_back_up), NULL); gtk_box_pack_start(GTK_BOX(b), up_h, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(b), up_t, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(b), up_bar, FALSE, FALSE, 0); w = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8); gtk_box_pack_start(GTK_BOX(w), up_go, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(w), up_back, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(b), w, FALSE, FALSE, 6);
    b = page("about", "About"); gtk_box_pack_start(GTK_BOX(b), text(ver, "huge"), FALSE, FALSE, 0); g = gtk_grid_new(); gtk_grid_set_column_spacing(GTK_GRID(g), 24); gtk_grid_set_row_spacing(GTK_GRID(g), 10); ramv = text("", NULL); row(g, 0, "RAM", ramv);
    char *c = field("/proc/cpuinfo", "model name"), *kv = NULL; row(g, 1, "Processor", text(c, NULL)); if (!g_file_get_contents("/proc/sys/kernel/osrelease", &kv, NULL, NULL)) kv = g_strdup("Unknown"); g_strstrip(kv); char *kt = own ? g_strdup("Krox, our own") : g_strconcat("Linux ", kv, NULL); row(g, 2, "Kernel", text(kt, NULL)); row(g, 3, "Built on", text("Ubuntu 24.04 packages, Wine", NULL)); gtk_box_pack_start(GTK_BOX(b), g, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(b), text(g_file_test("/run/krox/disk/krox/installed", G_FILE_TEST_EXISTS) ? "KroxOS is installed. Your files stay after a restart." : g_file_test("/run/krox/cd/live/initrd-krox.img", G_FILE_TEST_EXISTS) ? "KroxOS runs from a USB stick, and what you save is gone after a restart. Under Storage you can make it stay." : "KroxOS is running from its disc. What you save is gone after a restart. Install it from the apps menu to keep your files.", "muted"), FALSE, FALSE, 10);
    gtk_box_pack_start(GTK_BOX(h), side_make(), FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(h), stack, TRUE, TRUE, 0); gtk_container_add(GTK_CONTAINER(win), h);
    ram(NULL); g_timeout_add_seconds(2, ram, NULL); ask_modes(); RUN(got_vol, NULL, "wpctl", "get-volume", "@DEFAULT_AUDIO_SINK@");
    g_signal_connect(win, "destroy", G_CALLBACK(gtk_main_quit), NULL); gtk_widget_show_all(win); gtk_widget_hide(up_bar); gtk_window_set_focus(GTK_WINDOW(win), NULL); gtk_widget_set_visible(up_back, g_file_test("/run/krox/disk/updates/current", G_FILE_TEST_EXISTS)); up_look(); RUN(got_net, NULL, "nmcli", "-t", "-f", "TYPE,STATE,CONNECTION", "device"); g_timeout_add_seconds(3, net_again, NULL); go_place(argc > 1 && gtk_stack_get_child_by_name(GTK_STACK(stack), argv[1]) ? argv[1] : "wifi");
    gtk_main(); return 0;
}
