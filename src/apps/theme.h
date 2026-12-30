/* The look of the GTK apps, the same colours as src/common/ui.h. */
#ifndef KANKA_THEME_H
#define KANKA_THEME_H
#include <gtk/gtk.h>
static const char kanka_css[] =
"* { font-family: 'Barlow Semi Condensed'; font-size: 15px; outline-style: none; -gtk-icon-style: symbolic; }"
"window, dialog, .background { background: #0c0a0b; color: #f2ecea; }"
"label { color: #f2ecea; } .muted, .muted label { color: #a89b9b; } .big { font-size: 26px; font-weight: 700; } .huge { font-size: 44px; font-weight: 700; }"
"label:disabled { color: #776c6d; }"
"button { background: #231c1e; color: #f2ecea; border: 1px solid #3a2e31; border-radius: 0; box-shadow: none; text-shadow: none; padding: 6px 14px; font-weight: 600; min-height: 22px; }"
"button:hover { background: #3a2e31; } button:active, button:checked, button.go { background: #d5122a; border-color: #d5122a; } button.go:hover { background: #f0283f; }"
"button:disabled { color: #776c6d; background: #161213; } button:focus { border-color: #f0283f; }"
"button.flat { background: none; border-color: transparent; padding: 6px 9px; } button.flat:hover { background: #3a2e31; }"
"entry { background: #161213; color: #f2ecea; border: 1px solid #3a2e31; border-radius: 0; box-shadow: none; caret-color: #f0283f; padding: 5px 10px; min-height: 22px; } entry:focus { border-color: #d5122a; }"
"entry selection, label selection { background: #d5122a; color: #f2ecea; }"
"list, treeview.view, scrolledwindow, viewport { background: #0c0a0b; color: #f2ecea; border: none; }"
"treeview.view:hover { background: #161213; } treeview.view:selected, list row:selected { background: #d5122a; color: #f2ecea; }"
"treeview.view header button { background: #0c0a0b; border: none; border-bottom: 1px solid #3a2e31; color: #a89b9b; padding: 4px 8px; }"
".side, .side list { background: #161213; } .side row { padding: 8px 14px; } .side row:hover { background: #231c1e; } .side row:selected { background: #d5122a; }"
".side row.head { padding: 16px 14px 4px 14px; } .bar { background: #161213; padding: 8px; border-bottom: 1px solid #3a2e31; } .foot { background: #161213; padding: 6px 14px; }"
"menu { background: #161213; border: 1px solid #3a2e31; padding: 4px 0; } menuitem { padding: 7px 16px; color: #f2ecea; } menuitem:hover { background: #d5122a; } menuitem:disabled { color: #776c6d; }"
"scrollbar { background: transparent; border: none; } scrollbar slider { background: #3a2e31; border-radius: 0; min-width: 6px; min-height: 30px; } scrollbar slider:hover { background: #d5122a; }"
"scale trough { background: #3a2e31; border: none; border-radius: 0; min-height: 6px; } scale highlight { background: #d5122a; border: none; border-radius: 0; } scale slider { background: #f2ecea; border: none; border-radius: 0; min-width: 12px; min-height: 20px; box-shadow: none; }"
"combobox button { padding: 4px 12px; } separator { background: #3a2e31; } infobar, infobar > revealer > box { background: #231c1e; border: none; } tooltip { background: #231c1e; border-radius: 0; }";

static inline void kanka_theme(void) {
    GtkCssProvider *p = gtk_css_provider_new();
    gtk_css_provider_load_from_data(p, kanka_css, -1, NULL);
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(p), GTK_STYLE_PROVIDER_PRIORITY_USER);
    g_object_unref(p);
    g_object_set(gtk_settings_get_default(), "gtk-application-prefer-dark-theme", TRUE, "gtk-enable-animations", FALSE, NULL);
}
static inline GtkWidget *kanka_cls(GtkWidget *w, const char *c) { gtk_style_context_add_class(gtk_widget_get_style_context(w), c); return w; }
/* A plain message: what happened, and what to do. Returns the button pressed. */
static inline int kanka_say(GtkWindow *parent, const char *head, const char *text, const char *yes, const char *no) {
    GtkWidget *dl = gtk_dialog_new(), *box = gtk_dialog_get_content_area(GTK_DIALOG(dl)), *a = kanka_cls(gtk_label_new(head), "big"), *b = gtk_label_new(text);
    gtk_window_set_title(GTK_WINDOW(dl), head); gtk_window_set_resizable(GTK_WINDOW(dl), FALSE);
    if (parent) { gtk_window_set_transient_for(GTK_WINDOW(dl), parent); gtk_window_set_modal(GTK_WINDOW(dl), TRUE); }
    gtk_widget_set_halign(a, GTK_ALIGN_START); gtk_widget_set_halign(b, GTK_ALIGN_START);
    gtk_label_set_line_wrap(GTK_LABEL(a), TRUE); gtk_label_set_line_wrap(GTK_LABEL(b), TRUE); gtk_label_set_max_width_chars(GTK_LABEL(a), 32);
    gtk_label_set_line_wrap_mode(GTK_LABEL(b), PANGO_WRAP_WORD_CHAR); gtk_label_set_line_wrap_mode(GTK_LABEL(a), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_max_width_chars(GTK_LABEL(b), 52); gtk_label_set_xalign(GTK_LABEL(a), 0); gtk_label_set_xalign(GTK_LABEL(b), 0); gtk_label_set_selectable(GTK_LABEL(b), TRUE); gtk_widget_set_can_focus(b, FALSE);
    gtk_container_set_border_width(GTK_CONTAINER(box), 20); gtk_box_set_spacing(GTK_BOX(box), 12);
    gtk_box_pack_start(GTK_BOX(box), a, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(box), b, FALSE, FALSE, 0);
    if (no) gtk_dialog_add_button(GTK_DIALOG(dl), no, GTK_RESPONSE_CANCEL);
    kanka_cls(gtk_dialog_add_button(GTK_DIALOG(dl), yes, GTK_RESPONSE_OK), "go");
    gtk_dialog_set_default_response(GTK_DIALOG(dl), GTK_RESPONSE_OK);
    gtk_widget_show_all(dl); int r = gtk_dialog_run(GTK_DIALOG(dl)); gtk_widget_destroy(dl); return r;
}
#endif
