/* The desktop: wallpaper and icons. */
static App *app_file(const char *f) { for (int i = 0; i < napp; i++) if (!strcmp(apps[i].file, f)) return &apps[i]; return NULL; }
static void read_desk(void) {
    nitem = 0; for (size_t i = 0; i < sizeof deskpins / sizeof *deskpins; i++) { App *a = app_file(deskpins[i]); if (!a) continue; Desk *q = &items[nitem++]; snprintf(q->name, sizeof q->name, "%s", a->name); snprintf(q->exec, sizeof q->exec, "%s", a->exec); snprintf(q->icon, sizeof q->icon, "%s", a->icon); }
    const char *h = getenv("HOME"); char p[600]; snprintf(p, sizeof p, "%s/Desktop", h ? h : ""); GDir *g = g_dir_open(p, 0, NULL); const char *n;
    while (g && (n = g_dir_read_name(g)) && nitem < MAXDESK) {
        if (n[0] == '.') continue;
        Desk *q = &items[nitem++]; char *full = g_build_filename(p, n, NULL), *qt = g_shell_quote(full), *u = g_filename_display_name(n), *low = g_ascii_strdown(n, -1);
        snprintf(q->name, sizeof q->name, "%s", u); utf8_fix(q->name); if (strlen(qt) + 20 < sizeof q->exec) snprintf(q->exec, sizeof q->exec, "krox-files --open %s", qt); else q->exec[0] = 0;
        snprintf(q->icon, sizeof q->icon, "%s", g_file_test(full, G_FILE_TEST_IS_DIR) ? "krox-files" : g_str_has_suffix(low, ".exe") || g_str_has_suffix(low, ".msi") ? "krox-exe" : "krox-doc"); g_free(full); g_free(qt); g_free(u); g_free(low);
    }
    if (g) g_dir_close(g);
}
static void desk_xy(int i, int *x, int *y) { int per = (mh - TOPH - DOCKH - 24) / DH; if (per < 1) per = 1; *x = mx + 16 + i / per * DW; *y = my + TOPH + 12 + i % per * DH; }
static Pixmap bg; static bool photo; static int wsw, wsh;
static cairo_t *on_pix(Pixmap p) { cairo_surface_t *s = cairo_xlib_surface_create(d, p, DefaultVisual(d, scr), wsw, wsh); cairo_t *k = cairo_create(s); cairo_surface_destroy(s); return k; }
static void draw_item(cairo_t *k, int i) {
    int x, y; desk_xy(i, &x, &y); if (x + DW > mx + mw) return;
    if (i == dsel || i == dhover) { ui_cola(k, i == dsel ? C_RED : C_TEXT, i == dsel ? .85 : .09); ui_round(k, x, y, DW - 6, DH - 6, 10); cairo_fill(k); }
    put_icon(k, icon(items[i].icon, 48), x + (DW - 6 - 48) / 2.0, y + 36, 1);
    double w = ui_text(k, items[i].name, -4000, -4000, DW - 14, 15, 600, C_TEXT); if (w > DW - 14) w = DW - 14;
    double tx = x + (DW - 6 - w) / 2; if (photo) ui_text(k, items[i].name, tx + 1, y + 81, DW - 14, 15, 600, ui_hex(0)); /* readable on any picture */
    ui_text(k, items[i].name, tx, y + 80, DW - 14, 15, 600, i == dsel ? C_ON : photo ? ui_hex(0xffffff) : C_TEXT);
}
/* One icon changed: only its square is drawn again. */
static void touch_item(int i) {
    int x, y; if (i < 0 || i >= nitem) return;
    desk_xy(i, &x, &y); GC g = XCreateGC(d, wall, 0, NULL); XCopyArea(d, bg, wall, g, x, y, DW, DH, x, y); XFreeGC(d, g);
    cairo_t *k = on_pix(wall); draw_item(k, i); cairo_destroy(k); XSync(d, False); XClearArea(d, desk, x, y, DW, DH, False);
}
static void paint_wall(void) {
    if (!bg || !wall) return;
    GC g = XCreateGC(d, wall, 0, NULL); XCopyArea(d, bg, wall, g, 0, 0, (unsigned)wsw, (unsigned)wsh, 0, 0); XFreeGC(d, g); cairo_t *k = on_pix(wall);
    for (int i = 0; i < nitem; i++) draw_item(k, i);
    cairo_destroy(k); XSync(d, False); XClearWindow(d, desk); XFlush(d);
}
static void paint_bg(void) {
    int sw = wsw = DisplayWidth(d, scr), sh = wsh = DisplayHeight(d, scr); unsigned dep = (unsigned)DefaultDepth(d, scr);
    Pixmap ow = wall, ob = bg; bg = XCreatePixmap(d, root, (unsigned)sw, (unsigned)sh, dep); wall = XCreatePixmap(d, root, (unsigned)sw, (unsigned)sh, dep); cairo_t *k = on_pix(bg); photo = false;
    ui_col(k, C_BASE); cairo_paint(k); cairo_save(k);
    if (ui_look.wall[0] == '/') { /* a picture, cut to fill the screen */
        int iw, ih; if (gdk_pixbuf_get_file_info(ui_look.wall, &iw, &ih) && iw > 0 && ih > 0) { double z = fmax((double)sw / iw, (double)sh / ih); GdkPixbuf *b = gdk_pixbuf_new_from_file_at_scale(ui_look.wall, (int)ceil(iw * z), (int)ceil(ih * z), FALSE, NULL);
            if (b) { cairo_surface_t *i = from_pixbuf(b); cairo_set_source_surface(k, i, (sw - gdk_pixbuf_get_width(b)) / 2, (sh - gdk_pixbuf_get_height(b)) / 2); cairo_paint(k); cairo_surface_destroy(i); g_object_unref(b); photo = true; } }
    }
    if (!photo && strcmp(ui_look.wall, "plain")) { /* slow hills of light: a few wide bands, one in the accent colour */
        const Theme *t = ui_look.t; Col a = ui_hex(t->wall0), b = ui_hex(t->wall1), c = ui_hex(t->wall2); double W = sw, H = sh; cairo_pattern_t *g = cairo_pattern_create_linear(0, 0, W * .3, H); cairo_pattern_add_color_stop_rgb(g, 0, a.r, a.g, a.b); cairo_pattern_add_color_stop_rgb(g, 1, (a.r + b.r) / 2, (a.g + b.g) / 2, (a.b + b.b) / 2); cairo_set_source(k, g); cairo_paint(k); cairo_pattern_destroy(g);
        for (int i = 0; i < 5; i++) { double y = H * (.52 + i * .11), h = H * (.20 - i * .02), z = i / 4.; Col q = { b.r + (c.r - b.r) * z * z * .9, b.g + (c.g - b.g) * z * z * .9, b.b + (c.b - b.b) * z * z * .9 };
            cairo_move_to(k, 0, H); cairo_line_to(k, 0, y + h * .5); cairo_curve_to(k, W * (.18 + i * .05), y - h * (1 + z), W * (.42 + i * .03), y + h * 1.3, W * (.62 + i * .02), y + h * .1); cairo_curve_to(k, W * (.76 + i * .02), y - h * .8, W * .92, y - h * .2, W, y - h * (.9 - z)); cairo_line_to(k, W, H); cairo_close_path(k);
            g = cairo_pattern_create_linear(0, y - h, W * .25, H); cairo_pattern_add_color_stop_rgba(g, 0, q.r, q.g, q.b, t->light ? .55 : .50); cairo_pattern_add_color_stop_rgba(g, .75, a.r, a.g, a.b, t->light ? .35 : .75); cairo_pattern_add_color_stop_rgba(g, 1, a.r, a.g, a.b, .9); cairo_set_source(k, g); cairo_fill(k); cairo_pattern_destroy(g); }
    }
    cairo_restore(k); cairo_destroy(k); XSync(d, False);
    XSetWindowBackgroundPixmap(d, desk, wall); XSetWindowBackgroundPixmap(d, root, wall); paint_wall();
    XChangeProperty(d, root, a_xroot, XA_PIXMAP, 32, PropModeReplace, (unsigned char *)&wall, 1); XSync(d, False);
    if (ow) XFreePixmap(d, ow);
    if (ob) XFreePixmap(d, ob);
}
static int desk_at(int px, int py) { for (int i = 0; i < nitem; i++) { int x, y; desk_xy(i, &x, &y); if (px >= x && px < x + DW - 6 && py >= y && py < y + DH - 6) return i; } return -1; }

