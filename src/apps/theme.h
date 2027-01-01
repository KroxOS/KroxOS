/* The look of the GTK apps, the same colours as src/common/ui.h. */
#ifndef KROX_THEME_H
#define KROX_THEME_H
#include <gtk/gtk.h>
#include "../common/tr.h"
/* everything written on a widget passes through the word list */
#define gtk_label_new(s) gtk_label_new(T(s))
#define gtk_label_set_text(l, s) gtk_label_set_text(l, T(s))
#define gtk_button_new_with_label(s) gtk_button_new_with_label(T(s))
#define gtk_check_button_new_with_label(s) gtk_check_button_new_with_label(T(s))
#define gtk_menu_item_new_with_label(s) gtk_menu_item_new_with_label(T(s))
#define gtk_window_set_title(w, s) gtk_window_set_title(w, T(s))
#define gtk_dialog_add_button(d, s, r) gtk_dialog_add_button(d, T(s), r)
#define gtk_stack_add_titled(k, w, i, s) gtk_stack_add_titled(k, w, i, T(s))
#define gtk_widget_set_tooltip_text(w, s) gtk_widget_set_tooltip_text(w, T(s))
#define gtk_combo_box_text_append(c, i, s) gtk_combo_box_text_append(c, i, T(s))
static const char krox_css[] =
"* { font-family: 'Barlow Semi Condensed'; font-size: 14.5px; outline-style: none; -gtk-icon-style: symbolic; }"
"window, dialog, .background { background: @base; color: @fg; }"
"label { color: @fg; } progressbar trough { background: @line; border: none; border-radius: 4px; min-height: 8px; } progressbar progress { background: @accent; border: none; border-radius: 4px; min-height: 8px; } switch { background: @line; border: none; border-radius: 0; } switch:checked { background: @accent; } switch slider { background: @fg; border: none; border-radius: 0; box-shadow: none; } .swatch { padding: 0; } .swatch:checked { border-color: @fg; } .muted, .muted label { color: @muted; } .big { font-size: 26px; font-weight: 700; } .huge { font-size: 44px; font-weight: 700; }"
"label:disabled { color: @muted; } .code { font-family: 'JetBrains Mono'; font-size: 10.5px; }"
"button { background: @raised; color: @fg; border: 1px solid @line; border-radius: 9px; box-shadow: none; text-shadow: none; padding: 6px 14px; font-weight: 600; min-height: 22px; }"
"button:hover { background: @line; } button:active, button:checked, button.go { background: @accent; border-color: @accent; color: @on; } button.go:hover { background: @accenthi; }"
"button:disabled { color: @muted; background: @panel; } button:focus { border-color: @accenthi; }"
"button.flat { background: none; border-color: transparent; padding: 6px 9px; } button.flat:hover { background: @line; }"
"entry { background: @panel; color: @fg; border: 1px solid @line; border-radius: 9px; box-shadow: none; caret-color: @accenthi; padding: 5px 10px; min-height: 22px; } entry:focus { border-color: @accent; }"
"entry selection, label selection { background: @accent; color: @on; }"
"list, treeview.view, scrolledwindow, viewport { background: @base; color: @fg; border: none; }"
"treeview.view:hover { background: @panel; } treeview.view:selected, list row:selected { background: @accent; color: @on; }"
"treeview.view header button { background: @base; border: none; border-bottom: 1px solid @line; color: @muted; padding: 4px 8px; }"
".side, .side list { background: @panel; } .side row { padding: 8px 12px; margin: 1px 8px; border-radius: 9px; } .side row:hover { background: @raised; } .side row:selected, .side row:selected label, .side row:selected image { background: @accent; color: @on; } button:checked label, button.go label, button:active label { color: @on; }"
".side row.head { padding: 16px 14px 4px 14px; } .bar { background: @panel; padding: 8px; border-bottom: 1px solid @line; } .foot { background: @panel; padding: 6px 14px; }"
"menu { background: @panel; border: 1px solid @line; padding: 6px; } menuitem { border-radius: 7px; } menuitem { padding: 7px 16px; color: @fg; } menuitem:hover, menuitem:hover label { background: @accent; color: @on; } menuitem:disabled { color: @muted; }"
"button.go:disabled, button.go:disabled label { background: @panel; color: @muted; border-color: @line; }"
"switch { border-radius: 13px; min-width: 46px; min-height: 24px; } switch slider { border-radius: 12px; min-width: 20px; min-height: 20px; margin: 2px; background: @fg; border: none; box-shadow: none; } switch:checked slider { background: @on; } switch image { color: transparent; }"
"radio, check { background: @panel; border: 2px solid @muted; box-shadow: none; min-width: 14px; min-height: 14px; color: transparent; } check { border-radius: 5px; } radio:checked, check:checked { background: @accent; border-color: @accent; color: @on; }"
"scrollbar { background: transparent; border: none; } scrollbar slider { background: @line; border-radius: 4px; min-width: 6px; min-height: 30px; } scrollbar slider:hover { background: @accent; }"
"scrollbar.horizontal slider { min-height: 6px; min-width: 30px; } .huge { font-size: 54px; font-weight: 700; } .huge2 { font-size: 26px; font-weight: 700; }"
"scale trough { background: @line; border: none; border-radius: 3px; min-height: 6px; } scale highlight { background: @accent; border: none; border-radius: 3px; } scale slider { background: @fg; border: none; border-radius: 9px; min-width: 18px; min-height: 18px; box-shadow: none; }"
"notebook, notebook > stack { background: @base; } notebook > header { background: @panel; border-bottom: 1px solid @line; padding: 4px 6px; } notebook > header tab { background: none; border: none; border-radius: 9px; padding: 3px 6px; margin: 0 2px; min-height: 24px; color: @muted; } notebook > header tab:checked { background: @raised; box-shadow: none; } notebook > header tab:checked label { color: @fg; } notebook > header tab label { color: @muted; } notebook > header tab button { padding: 0 3px; min-height: 18px; }"
"textview.code2, textview.code2 text { background: @base; color: @fg; font-family: 'JetBrains Mono'; font-size: 13.5px; caret-color: @accenthi; } textview.code2 text selection { background: alpha(@accent, .45); color: @fg; }"
"combobox button { padding: 4px 12px; } separator { background: @line; } infobar, infobar > revealer > box { background: @raised; border: none; } tooltip { background: @raised; border-radius: 8px; }";


static GtkCssProvider *krox_prov;
static inline void krox_theme_load(void) {
    const Theme *t = krox_look().t;
    char *d = g_strdup_printf("@define-color base #%06x;@define-color panel #%06x;@define-color raised #%06x;@define-color line #%06x;@define-color fg #%06x;@define-color muted #%06x;@define-color accent #%06x;@define-color accenthi #%06x;@define-color on #%06x;%s",
        t->base, t->panel, t->raised, t->line, t->text, t->muted, t->accent, t->accenthi, t->on, krox_css);
    gtk_css_provider_load_from_data(krox_prov, d, -1, NULL); g_free(d);
}
static void krox_theme_changed(GFileMonitor *m, GFile *a, GFile *b, GFileMonitorEvent e, gpointer u) { (void)m; (void)a; (void)b; (void)u; if (e == G_FILE_MONITOR_EVENT_CHANGES_DONE_HINT || e == G_FILE_MONITOR_EVENT_CREATED || e == G_FILE_MONITOR_EVENT_RENAMED) krox_theme_load(); }
static inline void krox_theme(void) {
    krox_prov = gtk_css_provider_new(); krox_theme_load();
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(krox_prov), GTK_STYLE_PROVIDER_PRIORITY_USER);
    g_object_set(gtk_settings_get_default(), "gtk-application-prefer-dark-theme", TRUE, "gtk-enable-animations", TRUE, NULL);
    char p[600]; krox_look_path(p, sizeof p); GFile *f = g_file_new_for_path(p); GFileMonitor *m = g_file_monitor_file(f, G_FILE_MONITOR_NONE, NULL, NULL);
    if (m) g_signal_connect(m, "changed", G_CALLBACK(krox_theme_changed), NULL); /* lives as long as the program */
    g_object_unref(f);
}
static inline GtkWidget *krox_cls(GtkWidget *w, const char *c) { gtk_style_context_add_class(gtk_widget_get_style_context(w), c); return w; }
/* A plain message: what happened, and what to do. Returns the button pressed. */
static inline int krox_say(GtkWindow *parent, const char *head, const char *text, const char *yes, const char *no) {
    GtkWidget *dl = gtk_dialog_new(), *box = gtk_dialog_get_content_area(GTK_DIALOG(dl)), *a = krox_cls(gtk_label_new(head), "big"), *b = gtk_label_new(text);
    gtk_window_set_title(GTK_WINDOW(dl), head); gtk_window_set_resizable(GTK_WINDOW(dl), FALSE);
    if (parent) { gtk_window_set_transient_for(GTK_WINDOW(dl), parent); gtk_window_set_modal(GTK_WINDOW(dl), TRUE); }
    gtk_widget_set_halign(a, GTK_ALIGN_START); gtk_widget_set_halign(b, GTK_ALIGN_START);
    gtk_label_set_line_wrap(GTK_LABEL(a), TRUE); gtk_label_set_line_wrap(GTK_LABEL(b), TRUE); gtk_label_set_max_width_chars(GTK_LABEL(a), 32);
    gtk_label_set_line_wrap_mode(GTK_LABEL(b), PANGO_WRAP_WORD_CHAR); gtk_label_set_line_wrap_mode(GTK_LABEL(a), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_max_width_chars(GTK_LABEL(b), 52); gtk_label_set_xalign(GTK_LABEL(a), 0); gtk_label_set_xalign(GTK_LABEL(b), 0); gtk_label_set_selectable(GTK_LABEL(b), TRUE); gtk_widget_set_can_focus(b, FALSE);
    gtk_container_set_border_width(GTK_CONTAINER(box), 20); gtk_box_set_spacing(GTK_BOX(box), 12);
    gtk_box_pack_start(GTK_BOX(box), a, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(box), b, FALSE, FALSE, 0);
    if (no) gtk_dialog_add_button(GTK_DIALOG(dl), no, GTK_RESPONSE_CANCEL);
    krox_cls(gtk_dialog_add_button(GTK_DIALOG(dl), yes, GTK_RESPONSE_OK), "go");
    gtk_dialog_set_default_response(GTK_DIALOG(dl), GTK_RESPONSE_OK);
    gtk_widget_show_all(dl); int r = gtk_dialog_run(GTK_DIALOG(dl)); gtk_widget_destroy(dl); return r;
}
#endif
