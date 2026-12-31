/* The look, in one place: black, red, and one diagonal. */
#ifndef KROX_UI_H
#define KROX_UI_H
#include <cairo.h>
#include <pango/pangocairo.h>
#include <stdbool.h>

#include "theme_data.h"
#include "tr.h"

typedef struct { double r, g, b; } Col;
static Col C_BASE, C_PANEL, C_RAISED, C_LINE, C_TEXT, C_MUTED, C_RED, C_REDHI, C_ON; /* C_RED is the accent, whatever its colour */
static Look ui_look;
static inline Col ui_hex(unsigned h) { return (Col){ ((h >> 16) & 255) / 255.0, ((h >> 8) & 255) / 255.0, (h & 255) / 255.0 }; }
static inline void ui_load(void) {
    krox_lang_load(); ui_look = krox_look(); const Theme *t = ui_look.t;
    C_BASE = ui_hex(t->base); C_PANEL = ui_hex(t->panel); C_RAISED = ui_hex(t->raised); C_LINE = ui_hex(t->line);
    C_TEXT = ui_hex(t->text); C_MUTED = ui_hex(t->muted); C_RED = ui_hex(t->accent); C_REDHI = ui_hex(t->accenthi); C_ON = ui_hex(t->on);
}

#define SLANT 0.36              /* horizontal run per unit of height */
#define FONT "Barlow Semi Condensed"

static inline void ui_col(cairo_t *c, Col k) { cairo_set_source_rgb(c, k.r, k.g, k.b); }
static inline void ui_cola(cairo_t *c, Col k, double a) { cairo_set_source_rgba(c, k.r, k.g, k.b, a); }

/* A cell cut on the diagonal: leans right, top edge shifted by h*SLANT. */
static inline void ui_slab(cairo_t *c, double x, double y, double w, double h) {
    double s = h * SLANT;
    cairo_move_to(c, x + s, y);
    cairo_line_to(c, x + w + s, y);
    cairo_line_to(c, x + w, y + h);
    cairo_line_to(c, x, y + h);
    cairo_close_path(c);
}

/* Draws text centred on cy, cut with "..." at maxw (<=0: no limit). Returns its width. */
static inline double ui_text(cairo_t *c, const char *s, double x, double cy, double maxw, double px,
                             int weight, Col k) {
    PangoLayout *l = pango_cairo_create_layout(c);
    PangoFontDescription *f = pango_font_description_new();
    pango_font_description_set_family(f, FONT); /* "Semi Condensed" is part of the name */
    pango_font_description_set_absolute_size(f, px * PANGO_SCALE);
    pango_font_description_set_weight(f, (PangoWeight)weight);
    pango_layout_set_font_description(l, f);
    pango_layout_set_single_paragraph_mode(l, TRUE);
    if (maxw > 0) {
        pango_layout_set_width(l, (int)(maxw * PANGO_SCALE));
        pango_layout_set_ellipsize(l, PANGO_ELLIPSIZE_END);
    }
    pango_layout_set_text(l, T(s), -1);
    int w, h;
    pango_layout_get_pixel_size(l, &w, &h);
    ui_col(c, k);
    cairo_move_to(c, x, cy - h / 2.0);
    pango_cairo_show_layout(c, l);
    pango_font_description_free(f);
    g_object_unref(l);
    return w;
}

/* The K mark in a box of side s: a slab and two cuts. */
static inline void ui_mark(cairo_t *c, double x, double y, double s) {
    double t = s * 0.24, sl = s * SLANT;
    cairo_move_to(c, x + sl, y); cairo_line_to(c, x + sl + t, y);
    cairo_line_to(c, x + t, y + s); cairo_line_to(c, x, y + s); cairo_close_path(c);
    cairo_move_to(c, x + s * 0.98, y); cairo_line_to(c, x + s * 1.30, y);
    cairo_line_to(c, x + s * 0.76, y + s * 0.5); cairo_line_to(c, x + s * 0.96, y + s);
    cairo_line_to(c, x + s * 0.66, y + s); cairo_line_to(c, x + s * 0.44, y + s * 0.5);
    cairo_close_path(c);
}
#endif
