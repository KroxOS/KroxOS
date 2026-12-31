/* Pictures of apps and windows. */
static cairo_surface_t *from_pixbuf(GdkPixbuf *p) {
    int w = gdk_pixbuf_get_width(p), h = gdk_pixbuf_get_height(p), n = gdk_pixbuf_get_n_channels(p), rs = gdk_pixbuf_get_rowstride(p); const guchar *px = gdk_pixbuf_read_pixels(p);
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h); unsigned char *o = cairo_image_surface_get_data(s); int st = cairo_image_surface_get_stride(s);
    for (int y = 0; o && y < h; y++) for (int x = 0; x < w; x++) {
        const guchar *q = px + y * rs + x * n; unsigned a = n == 4 ? q[3] : 255; ((uint32_t *)(void *)(o + y * st))[x] = a << 24 | (q[0] * a / 255) << 16 | (q[1] * a / 255) << 8 | q[2] * a / 255;
    }
    cairo_surface_mark_dirty(s); return s;
}
/* Finds an icon by name and keeps it at the size asked. A miss is kept too, so it is looked for once. */
static cairo_surface_t *icon(const char *name, int px) {
    static struct { char n[200]; int px; cairo_surface_t *s; } mem[96]; static int used, next; if (!name[0]) return NULL;
    for (int i = 0; i < used; i++) if (mem[i].px == px && !strcmp(mem[i].n, name)) return mem[i].s;
    char p[600], home[300]; const char *h = getenv("HOME"); GdkPixbuf *b = NULL; snprintf(home, sizeof home, "%s/.local/share/icons", h ? h : "");
    if (name[0] == '/') b = gdk_pixbuf_new_from_file_at_size(name, px, px, NULL);
    const char *own = getenv("KROX_ICONS"), *base[] = { own ? own : "/usr/share/icons", "/usr/share/icons", home }, *size[] = { "scalable", "256x256", "128x128", "64x64", "48x48", "32x32" };
    for (int i = 0; i < 3 && !b; i++) for (int j = 0; j < 6 && !b; j++) { snprintf(p, sizeof p, "%s/hicolor/%s/apps/%s.%s", base[i], size[j], name, j ? "png" : "svg"); if (!access(p, R_OK)) b = gdk_pixbuf_new_from_file_at_size(p, px, px, NULL); }
    if (!b) { snprintf(p, sizeof p, "/usr/share/pixmaps/%s.png", name); if (!access(p, R_OK)) b = gdk_pixbuf_new_from_file_at_size(p, px, px, NULL); }
    int i = used < 96 ? used++ : next++ % 96; if (mem[i].s) cairo_surface_destroy(mem[i].s);
    snprintf(mem[i].n, sizeof mem[i].n, "%s", name); mem[i].px = px; mem[i].s = b ? from_pixbuf(b) : NULL; if (b) g_object_unref(b); return mem[i].s;
}
static void put_icon(cairo_t *k, cairo_surface_t *s, double x, double cy, double alpha) { if (!s) return; cairo_set_source_surface(k, s, floor(x), floor(cy - cairo_image_surface_get_height(s) / 2.0)); cairo_paint_with_alpha(k, alpha); }
static cairo_surface_t *win_icon(Window w) { /* the program's own picture, nearest to 22 pixels from above */
    Atom t; int f; unsigned long n, left; unsigned char *v = NULL; if (XGetWindowProperty(d, w, a_icon, 0, 400000, False, XA_CARDINAL, &t, &f, &n, &left, &v) != Success || !v) return NULL;
    long *q = (long *)(void *)v; unsigned long at_ = 0, best = 0; long bw = 0; if (f != 32) n = 0;
    for (unsigned long i = 0; i + 2 < n;) { long iw = q[i], ih = q[i + 1]; if (iw < 1 || ih < 1 || iw > 1024 || ih > 1024 || i + 2 + (unsigned long)(iw * ih) > n) break; if (!bw || (bw < 22 ? iw > bw : iw >= 22 && iw < bw)) { bw = iw; best = i; } i += 2 + (unsigned long)(iw * ih); at_ = i; }
    cairo_surface_t *r = NULL; (void)at_;
    if (bw) { long iw = q[best], ih = q[best + 1]; GdkPixbuf *b = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, (int)iw, (int)ih); guchar *o = gdk_pixbuf_get_pixels(b); int rs = gdk_pixbuf_get_rowstride(b);
        for (long i = 0; i < iw * ih; i++) { unsigned long c = (unsigned long)q[best + 2 + (unsigned long)i]; guchar *z = o + i / iw * rs + i % iw * 4; z[0] = (guchar)(c >> 16); z[1] = (guchar)(c >> 8); z[2] = (guchar)c; z[3] = (guchar)(c >> 24); }
        GdkPixbuf *s2 = gdk_pixbuf_scale_simple(b, 22, 22, GDK_INTERP_BILINEAR); if (s2) { r = from_pixbuf(s2); g_object_unref(s2); } g_object_unref(b); }
    XFree(v); return r;
}

