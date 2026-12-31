/* krox-bar: wallpaper, bar, launcher and power menu. Knows windows only through EWMH. */
#define _GNU_SOURCE
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/XKBlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/Xrandr.h>
#include <X11/extensions/shape.h>
#include <X11/keysym.h>
#include <sys/inotify.h>
#include <stdint.h>
#include <cairo-xlib.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <locale.h>
#include <math.h>
#include <poll.h>
#include <sys/utsname.h>
#include <sys/resource.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "../common/ui.h"
#include "../common/box.h"

enum { BARH = 44, LW = 460, ROW = 48, MAXWIN = 64, MAXAPP = 256, MAXDESK = 60, DW = 104, DH = 104 };
typedef struct { Window w; char title[200]; bool hidden, urgent; double x0, x1; cairo_surface_t *icon; long geo; } Win;
typedef struct { char name[96], exec[256], hint[96], key[96], icon[200], file[96]; bool term; } App;
typedef struct { char name[120], exec[700], icon[200]; } Desk;
typedef struct { double x0, x1; int id; } Cell;
enum { C_NONE, C_LAUNCH, C_LAYOUT, C_RAM, C_VOL, C_NET, C_BAT, C_CLOCK, C_UPD, C_PIN = 50, C_ID_WIN = 100 };

static Display *d; static int scr, rr_base, xkb_base; static Window root, bar, menu, desk; static Pixmap wall;
static const char *pins[] = { "krox-files.desktop", "brave-browser.desktop", "krox-term.desktop" }; enum { NPIN = 3 };
static const char *deskpins[] = { "krox-files.desktop", "brave-browser.desktop", "krox-npp.desktop", "krox-top.desktop", "krox-settings.desktop" };
static Desk items[MAXDESK]; static int nitem, dsel = -1, dhover = -1; static bool hint = true;
static int mx, my, mw, mh;               /* the main monitor */
static Win wins[MAXWIN]; static int nwin; static Window active;
static App apps[MAXAPP]; static int napp, shown[MAXAPP], nshown, sel, scroll;
static Cell cells[16]; static int ncell; static int hover;
static bool open_; static char query[64]; static int lh;
static bool sound; static int volume = -1, volfd = -1; static pid_t volpid; static char volbuf[128]; static size_t vollen; static bool muted;
static char confirm_; static volatile sig_atomic_t quit;
static Atom a_list, a_active, a_name, a_utf8, a_state, a_hidden, a_attn, a_skip, a_launch, a_close, a_type, a_dock, a_strut, a_strutp, a_change, a_look, a_geo, a_icon, a_desktop, a_xroot;

static int on_xerror(Display *p, XErrorEvent *e) { (void)p; (void)e; return 0; }
static void on_term(int s) { (void)s; quit = 1; }

static void spawn(const char *cmd) {
    if (fork() == 0) {
        close(ConnectionNumber(d)); setsid(); box_new_app(); signal(SIGCHLD, SIG_DFL); signal(SIGPIPE, SIG_DFL); setpriority(PRIO_PROCESS, 0, 0);
        const char *home = getenv("HOME"); if (home && chdir(home)) {}
        execl("/bin/sh", "sh", "-c", cmd, (char *)NULL); _exit(127);
    }
}
static unsigned char *prop(Window w, Atom p, Atom t, int fmt, unsigned long *n) {
    Atom rt; int rf; unsigned long left; unsigned char *v = NULL; *n = 0;
    if (XGetWindowProperty(d, w, p, 0, 4096, False, t, &rt, &rf, n, &left, &v) != Success) return NULL;
    if (!v || rf != fmt || !*n) { if (v) XFree(v); *n = 0; return NULL; }
    return v;
}
static void utf8_fix(char *s) { const char *e; if (!g_utf8_validate(s, -1, &e)) s[e - s] = 0; }

/* ---- icons ---- */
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

/* ---- facts about the machine ---- */
static int ram_mb(void) {
    FILE *f = fopen("/proc/meminfo", "r"); char l[128]; long tot = 0, av = 0;
    if (!f) return 0;
    while (fgets(l, sizeof l, f)) { sscanf(l, "MemTotal: %ld", &tot); sscanf(l, "MemAvailable: %ld", &av); }
    fclose(f); return (int)((tot - av) / 1024);
}
static bool read_line(const char *p, char *b, size_t n) {
    FILE *f = fopen(p, "r"); if (!f) return false;
    bool ok = fgets(b, (int)n, f) != NULL; fclose(f); if (ok) b[strcspn(b, "\n")] = 0; return ok;
}
static int battery(void) {
    DIR *q = opendir("/sys/class/power_supply"); struct dirent *e; char p[400], b[32]; int r = -1;
    while (q && (e = readdir(q))) if (!strncmp(e->d_name, "BAT", 3)) {
        snprintf(p, sizeof p, "/sys/class/power_supply/%s/capacity", e->d_name); if (read_line(p, b, sizeof b)) r = atoi(b);
    }
    if (q) closedir(q);
    return r;
}
static int net_state(void) { /* 0 off, 1 cable, 2 wifi */
    DIR *q = opendir("/sys/class/net"); struct dirent *e; char p[400], b[32]; int r = 0;
    while (q && (e = readdir(q))) {
        if (e->d_name[0] == '.' || !strcmp(e->d_name, "lo")) continue;
        snprintf(p, sizeof p, "/sys/class/net/%s/operstate", e->d_name);
        if (!read_line(p, b, sizeof b) || strcmp(b, "up")) continue;
        snprintf(p, sizeof p, "/sys/class/net/%s/wireless", e->d_name); r = access(p, F_OK) ? 1 : r ? r : 2;
    }
    if (q) closedir(q);
    return r;
}
/* The volume is read without waiting, so a stuck sound server cannot stop the bar. */
static void vol_ask(void) {
    int p[2]; if (volfd >= 0 || pipe2(p, O_CLOEXEC | O_NONBLOCK)) return;
    volpid = fork();
    if (volpid == 0) { dup2(p[1], 1); setpriority(PRIO_PROCESS, 0, 0); alarm(3); execlp("wpctl", "wpctl", "get-volume", "@DEFAULT_AUDIO_SINK@", (char *)NULL); _exit(127); }
    close(p[1]); volfd = p[0]; vollen = 0;
}
static bool vol_read(void) {
    ssize_t n;
    while ((n = read(volfd, volbuf + vollen, sizeof volbuf - 1 - vollen)) > 0) vollen += (size_t)n;
    if (n < 0) return false;
    close(volfd); volfd = -1; volbuf[vollen] = 0;
    char *v = strstr(volbuf, "Volume: "); int nv = -1; bool nm = strstr(volbuf, "MUTED") != NULL;
    if (v) { char *q = v + 8; int whole = 0, frac = 0; if (sscanf(q, "%d.%2d", &whole, &frac) >= 1) nv = whole * 100 + frac; }
    bool ch = nv != volume || nm != muted; volume = nv; muted = nm; return ch;
}

/* ---- windows ---- */
static void read_wins(void) {
    static Win old[MAXWIN]; int nold = nwin; memcpy(old, wins, sizeof old);
    unsigned long n; Window *v = (Window *)prop(root, a_list, XA_WINDOW, 32, &n); nwin = 0;
    for (unsigned long i = 0; i < n && nwin < MAXWIN; i++) {
        unsigned long k; bool skip = false; Win *w = &wins[nwin]; memset(w, 0, sizeof *w); w->w = v[i];
        Atom *s = (Atom *)prop(v[i], a_state, XA_ATOM, 32, &k);
        for (unsigned long j = 0; j < k; j++) { skip |= s[j] == a_skip; w->hidden |= s[j] == a_hidden; w->urgent |= s[j] == a_attn; }
        if (s) XFree(s);
        if (skip) continue;
        bool had = false; for (int j = 0; j < nold; j++) if (old[j].w == v[i]) { w->icon = old[j].icon; w->geo = old[j].geo; old[j].icon = NULL; had = true; }
        if (!had) { XSelectInput(d, v[i], PropertyChangeMask); w->icon = win_icon(v[i]); }
        char *t = (char *)prop(v[i], a_name, a_utf8, 8, &k);
        if (t) { snprintf(w->title, sizeof w->title, "%s", t); XFree(t); }
        else {
            XTextProperty tp; char **l = NULL; int c = 0;
            if (XGetWMName(d, v[i], &tp) && tp.value) {
                if (Xutf8TextPropertyToTextList(d, &tp, &l, &c) >= 0 && c > 0 && l) snprintf(w->title, sizeof w->title, "%s", l[0]);
                if (l) XFreeStringList(l);
                XFree(tp.value);
            }
        }
        utf8_fix(w->title); if (!w->title[0]) strcpy(w->title, "Untitled");
        nwin++;
    }
    for (int j = 0; j < nold; j++) if (old[j].icon) cairo_surface_destroy(old[j].icon);
    if (v) XFree(v);
    Window *a = (Window *)prop(root, a_active, XA_WINDOW, 32, &n); active = a ? *a : None; if (a) XFree(a);
}
static void tell(Window w, Atom type, long a0, long a1) {
    XEvent e; memset(&e, 0, sizeof e);
    e.xclient.type = ClientMessage; e.xclient.window = w; e.xclient.message_type = type; e.xclient.format = 32;
    e.xclient.data.l[0] = a0; e.xclient.data.l[1] = a1;
    XSendEvent(d, root, False, SubstructureRedirectMask | SubstructureNotifyMask, &e);
}

/* ---- the desktop: wallpaper and icons ---- */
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
static void desk_xy(int i, int *x, int *y) { int per = (mh - BARH - 24) / DH; if (per < 1) per = 1; *x = mx + 16 + i / per * DW; *y = my + 16 + i % per * DH; }
static Pixmap bg; static bool photo; static int wsw, wsh;
static cairo_t *on_pix(Pixmap p) { cairo_surface_t *s = cairo_xlib_surface_create(d, p, DefaultVisual(d, scr), wsw, wsh); cairo_t *k = cairo_create(s); cairo_surface_destroy(s); return k; }
static void draw_item(cairo_t *k, int i) {
    int x, y; desk_xy(i, &x, &y); if (x + DW > mx + mw) return;
    if (i == dsel || i == dhover) { ui_cola(k, i == dsel ? C_RED : C_RAISED, i == dsel ? .75 : .8); cairo_rectangle(k, x, y, DW - 6, DH - 6); cairo_fill(k); }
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
    if (hint) { /* until the menu was opened once */
        static char hi[256]; const char *t = T("Every app is here. Click, or press the Windows key"); { char np[600], nm[80] = ""; snprintf(np, sizeof np, "%s/.config/krox/name", getenv("HOME") ? getenv("HOME") : ""); FILE *nf = fopen(np, "r"); if (nf) { if (fgets(nm, sizeof nm, nf)) nm[strcspn(nm, "\n")] = 0; fclose(nf); utf8_fix(nm); } if (nm[0]) { snprintf(hi, sizeof hi, T("Welcome, %s!  %s"), nm, t); t = hi; } } double y = my + mh - BARH - 58, w = ui_text(k, t, -4000, -4000, 0, 17, 600, C_ON) + 40;
        ui_col(k, C_RED); cairo_rectangle(k, mx + 14, y, w, 38); cairo_fill(k); cairo_move_to(k, mx + 32, y + 38); cairo_line_to(k, mx + 50, y + 38); cairo_line_to(k, mx + 36, y + 52); cairo_close_path(k); cairo_fill(k); ui_text(k, t, mx + 34, y + 19, 0, 17, 600, C_ON);
    }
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
    if (!photo && strcmp(ui_look.wall, "plain")) {
        double H = mh, u = H / 100, x = mw * 0.60; cairo_translate(k, mx, my); cairo_pattern_t *g = cairo_pattern_create_linear(0, 0, 0, H);
        cairo_pattern_add_color_stop_rgb(g, 0, C_RED.r, C_RED.g, C_RED.b); cairo_pattern_add_color_stop_rgb(g, 1, C_RED.r * .36, C_RED.g * .36, C_RED.b * .36);
        ui_slab(k, x - 30 * u, 0, 22 * u, H); ui_col(k, C_PANEL); cairo_fill(k);
        ui_slab(k, x - 6 * u, 0, 26 * u, H); cairo_set_source(k, g); cairo_fill(k); ui_slab(k, x + 22.5 * u, 0, 2.4 * u, H); cairo_set_source(k, g); cairo_fill(k); ui_slab(k, x + 27 * u, 0, 0.7 * u, H); cairo_set_source(k, g); cairo_fill(k);
        cairo_pattern_destroy(g);
    }
    cairo_restore(k); cairo_destroy(k); XSync(d, False);
    XSetWindowBackgroundPixmap(d, desk, wall); XSetWindowBackgroundPixmap(d, root, wall); paint_wall();
    XChangeProperty(d, root, a_xroot, XA_PIXMAP, 32, PropModeReplace, (unsigned char *)&wall, 1); XSync(d, False);
    if (ow) XFreePixmap(d, ow);
    if (ob) XFreePixmap(d, ob);
}
static int desk_at(int px, int py) { for (int i = 0; i < nitem; i++) { int x, y; desk_xy(i, &x, &y); if (px >= x && px < x + DW - 6 && py >= y && py < y + DH - 6) return i; } return -1; }

/* ---- bar ---- */
static void add_cell(double x0, double x1, int id) { if (ncell < 16) cells[ncell++] = (Cell){ x0, x1, id }; }
static double cell(cairo_t *k, double right, const char *big, const char *small, Col c, int id) {
    double tw, bw; cairo_text_extents_t dummy; (void)dummy;
    /* measure by drawing off screen */
    bw = ui_text(k, big, -4000, -4000, 0, 16, 600, c); tw = small ? ui_text(k, small, -4000, -4000, 0, 13, 500, C_MUTED) + 6 : 0;
    double w = bw + tw + 26, x = right - w;
    if (hover == id) { ui_slab(k, x - 4, 1, w - 8, BARH - 1); ui_col(k, C_RAISED); cairo_fill(k); }
    ui_slab(k, x - 6, 13, 1, BARH - 26); ui_col(k, C_LINE); cairo_fill(k);
    if (small) ui_text(k, small, x + 13, BARH / 2.0 + 1, 0, 13, 500, C_MUTED);
    ui_text(k, big, x + 13 + tw, BARH / 2.0, 0, 16, 600, c);
    add_cell(x, right, id); return x;
}
/* What the bar tells about the machine. It is read now and then, and the bar is drawn again only when something in it changed. */
static struct { char clock[64], day[32]; int bat, net, ram; bool upd; } fact;
static bool look_around(void) {
    __typeof__(fact) n = { 0 }; time_t t = time(NULL); struct tm tm; localtime_r(&t, &tm); strftime(n.clock, sizeof n.clock, "%H:%M", &tm); strftime(n.day, sizeof n.day, "%a %d %b", &tm);
    if (krox_lang) { static const char *gn[] = { "Paz", "Pzt", "Sal", "Çar", "Per", "Cum", "Cmt" }, *ay[] = { "Oca", "Şub", "Mar", "Nis", "May", "Haz", "Tem", "Ağu", "Eyl", "Eki", "Kas", "Ara" }; snprintf(n.day, sizeof n.day, "%d %s %s", tm.tm_mday, ay[tm.tm_mon], gn[tm.tm_wday]); }
    n.bat = battery(); n.net = net_state(); n.ram = ram_mb(); if (abs(n.ram - fact.ram) < 3) n.ram = fact.ram;
    char un[64]; snprintf(un, sizeof un, "/tmp/krox-update.%d", (int)getuid()); n.upd = !access(un, F_OK);
    bool same = !strcmp(n.clock, fact.clock) && !strcmp(n.day, fact.day) && n.bat == fact.bat && n.net == fact.net && n.ram == fact.ram && n.upd == fact.upd; if (!same) fact = n;
    return !same;
}
static void draw_bar(void) {
    cairo_surface_t *s = cairo_xlib_surface_create(d, bar, DefaultVisual(d, scr), mw, BARH); cairo_t *k = cairo_create(s);
    char b[64]; ncell = 0;
    cairo_push_group(k);
    ui_col(k, C_BASE); cairo_paint(k); ui_col(k, C_LINE); cairo_rectangle(k, 0, 0, mw, 1); cairo_fill(k);
    /* launcher */
    ui_slab(k, -BARH, 0, 78 + BARH, BARH); ui_col(k, open_ || hover == C_LAUNCH ? C_REDHI : C_RED); cairo_fill(k);
    ui_slab(k, 83, 0, 4, BARH); ui_cola(k, C_RED, .5); cairo_fill(k);
    ui_mark(k, 27, 12, 20); ui_col(k, C_ON); cairo_fill(k); add_cell(0, 86, C_LAUNCH);
    /* facts, right to left */
    double r = mw - 6; r = cell(k, r, fact.clock, fact.day, C_TEXT, C_CLOCK);
    int bt = fact.bat; if (bt >= 0) { snprintf(b, sizeof b, "%d%%", bt); r = cell(k, r, b, "Battery", bt < 15 ? C_REDHI : C_TEXT, C_BAT); }
    int ns = fact.net; r = cell(k, r, ns == 2 ? "Wi-Fi" : ns ? "Online" : "Offline", NULL, ns ? C_TEXT : C_MUTED, C_NET);
    /* the sound server starts with the first sound, or when a hand comes near the bar; until then there is no number to show */
    if (volume < 0 && sound) r = cell(k, r, T("Sound"), "", C_MUTED, C_VOL);
    if (volume >= 0) { snprintf(b, sizeof b, muted ? "Muted" : "%d%%", volume); r = cell(k, r, b, "Sound", muted ? C_MUTED : C_TEXT, C_VOL); }
    snprintf(b, sizeof b, "%d MB", fact.ram); r = cell(k, r, b, "RAM", C_TEXT, C_RAM);
    XkbStateRec st; memset(&st, 0, sizeof st); XkbGetState(d, XkbUseCoreKbd, &st);
    r = cell(k, r, st.group ? "US" : "TR", NULL, C_TEXT, C_LAYOUT);
    if (fact.upd) r = cell(k, r, "Update ready", NULL, C_REDHI, C_UPD);
    /* always there: files, web, terminal */
    double x = 100; for (int i = 0; i < NPIN; i++) { App *a = app_file(pins[i]); if (!a) continue; if (hover == C_PIN + i) { ui_slab(k, x - 7, 1, 44, BARH - 1); ui_col(k, C_RAISED); cairo_fill(k); } put_icon(k, icon(a->icon, 26), x + 9, BARH / 2.0, 1); add_cell(x, x + 44, C_PIN + i); x += 44; }
    ui_slab(k, x + 4, 11, 1, BARH - 22); ui_col(k, C_LINE); cairo_fill(k); x += 10;
    /* windows */
    double avail = r - x - 24, each = nwin ? fmin(200, avail / nwin) : 0;
    for (int i = 0; i < nwin; i++) {
        Win *w = &wins[i]; w->x0 = x; w->x1 = x + each; bool on = w->w == active && !w->hidden;
        if (each < 18) { w->x0 = w->x1 = 0; continue; }
        ui_slab(k, x, 1, each - 5, BARH - 1);
        ui_col(k, on ? C_RAISED : hover == C_ID_WIN + i ? C_LINE : C_PANEL); cairo_fill(k);
        if (on || w->urgent) { ui_slab(k, x, BARH - 3, each - 5, 3); ui_col(k, w->urgent ? C_REDHI : C_RED); cairo_fill(k); }
        if (each > 34) put_icon(k, w->icon ? w->icon : icon("krox-exe", 22), x + 17, BARH / 2.0, w->hidden ? .5 : 1);
        long gx = (long)x + mx, key = gx * 10000 + (long)each; if (key != w->geo) { long g[4] = { gx, my + mh - BARH, (long)each, BARH }; w->geo = key; XChangeProperty(d, w->w, a_geo, XA_CARDINAL, 32, PropModeReplace, (unsigned char *)g, 4); }
        if (each > 76) ui_text(k, w->title, x + 46, BARH / 2.0, each - 62, 15, on ? 600 : 500, on ? C_TEXT : C_MUTED);
        x += each;
    }
    cairo_pop_group_to_source(k); cairo_paint(k); cairo_destroy(k); cairo_surface_destroy(s); XFlush(d);
}

/* ---- launcher ---- */
static void fold(char *out, const char *in, size_t n) { /* lower case, Turkish letters as their plain ones */
    size_t j = 0;
    for (const char *p = in; *p && j + 1 < n; p = g_utf8_next_char(p)) {
        gunichar c = g_unichar_tolower(g_utf8_get_char(p));
        switch (c) { case 0x131: c = 'i'; break; case 0x11f: c = 'g'; break; case 0xfc: c = 'u'; break; case 0x15f: c = 's'; break;
                     case 0xf6: c = 'o'; break; case 0xe7: c = 'c'; break; case 0x307: continue; default: break; }
        char u[6]; int l = g_unichar_to_utf8(c, u); if (j + (size_t)l >= n) break;
        memcpy(out + j, u, (size_t)l); j += (size_t)l;
    }
    out[j] = 0;
}
static void load_dir(const char *dir) {
    DIR *q = opendir(dir); struct dirent *e;
    while (q && (e = readdir(q)) && napp < MAXAPP) {
        size_t l = strlen(e->d_name); if (l < 9 || strcmp(e->d_name + l - 8, ".desktop")) continue;
        char p[700], line[1024]; snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        FILE *f = fopen(p, "r"); if (!f) continue;
        App a; memset(&a, 0, sizeof a); bool in = false, hide = false, app = false;
        while (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            if (line[0] == '[') { in = !strcmp(line, "[Desktop Entry]"); continue; }
            if (!in) continue;
            if (!strncmp(line, "Name=", 5)) snprintf(a.name, sizeof a.name, "%.90s", line + 5);
            else if (!strncmp(line, "Comment=", 8)) snprintf(a.hint, sizeof a.hint, "%.90s", line + 8);
            else if (!strncmp(line, "Icon=", 5)) snprintf(a.icon, sizeof a.icon, "%.190s", line + 5);
            else if (!strncmp(line, "Exec=", 5)) {
                size_t j = 0; bool cut = false; /* drop %f, %U and the like */
                for (char *c = line + 5; *c; c++) {
                    if (j + 1 >= sizeof a.exec) { cut = true; break; }
                    if (*c == '%' && c[1]) { if (c[1] == '%') a.exec[j++] = '%'; c++; continue; }
                    a.exec[j++] = *c;
                }
                a.exec[j] = 0; if (cut) a.exec[0] = 0; /* never run half a command */
            } else if (!strcmp(line, "NoDisplay=true") || !strcmp(line, "Hidden=true")) hide = true;
            else if (!strcmp(line, "Terminal=true")) a.term = true;
            else if (!strcmp(line, "Type=Application")) app = true;
        }
        fclose(f); utf8_fix(a.name); utf8_fix(a.hint); { char q[2][96]; snprintf(q[0], 96, "%s", T(a.name)); snprintf(q[1], 96, "%s", T(a.hint)); snprintf(a.name, sizeof a.name, "%s", q[0]); snprintf(a.hint, sizeof a.hint, "%s", q[1]); }
        snprintf(a.file, sizeof a.file, "%.90s", e->d_name);
        if (!app || hide || !a.name[0] || !a.exec[0]) continue;
        fold(a.key, a.name, sizeof a.key); bool dup = false;
        for (int i = 0; i < napp; i++) dup |= !strcmp(apps[i].name, a.name);
        if (!dup) apps[napp++] = a;
    }
    if (q) closedir(q);
}
static int by_name(const void *a, const void *b) { return strcmp(((const App *)a)->key, ((const App *)b)->key); }
static void load_apps(void) {
    const char *h = getenv("HOME"); char p[600]; napp = 0;
    if (h) { snprintf(p, sizeof p, "%s/.local/share/applications", h); load_dir(p);
             snprintf(p, sizeof p, "%s/.local/share/applications/wine/Programs", h); load_dir(p); 
             DIR *q = opendir(p); struct dirent *e; char s[900]; /* each installed Windows program has a folder */
             while (q && (e = readdir(q))) if (e->d_name[0] != '.' && e->d_type == DT_DIR) { snprintf(s, sizeof s, "%s/%s", p, e->d_name); load_dir(s); }
             if (q) closedir(q); }
    const char *sys = getenv("KROX_APPS"); load_dir(sys ? sys : "/usr/share/applications");
    qsort(apps, (size_t)napp, sizeof *apps, by_name);
}
static int rows(void) { return (lh - 62 - 56) / ROW; }
static void filter(void) {
    char q[96]; fold(q, query, sizeof q); nshown = 0;
    for (int pass = 0; pass < 2; pass++)    /* names that start with it come first */
        for (int i = 0; i < napp; i++) {
            char *at = strstr(apps[i].key, q);
            if (at && (at == apps[i].key) == (pass == 0)) shown[nshown++] = i;
        }
    sel = scroll = 0;
}
static double cut_at(double y) { return LW + (lh - y) * SLANT * 0.35; } /* the right edge leans too */
static void draw_menu(void) {
    int W = LW + (int)(lh * SLANT * 0.35) + 1;
    cairo_surface_t *s = cairo_xlib_surface_create(d, menu, DefaultVisual(d, scr), W, lh); cairo_t *k = cairo_create(s);
    cairo_push_group(k); ui_col(k, C_PANEL); cairo_paint(k);
    /* search */
    ui_col(k, C_RAISED); cairo_rectangle(k, 0, 0, W, 62); cairo_fill(k); ui_col(k, C_RED); cairo_rectangle(k, 0, 0, 5, 62); cairo_fill(k);
    double w = ui_text(k, query[0] ? query : "Type to find an app", 24, 31, LW - 40, 22, 600, query[0] ? C_TEXT : C_MUTED);
    ui_col(k, C_REDHI); cairo_rectangle(k, query[0] ? 26 + w : 20, 19, 2, 24); cairo_fill(k);
    int R = rows();
    for (int i = 0; i < R && i + scroll < nshown; i++) {
        App *a = &apps[shown[i + scroll]]; double y = 62 + i * ROW, cy = y + ROW / 2.0; bool on = i + scroll == sel;
        if (on) { ui_slab(k, -ROW, y, LW + ROW - 14, ROW); ui_col(k, C_RED); cairo_fill(k); }
        put_icon(k, icon(a->icon, 30), 22, cy, 1); double nw = ui_text(k, a->name, 66, cy, 200, 18, 600, on ? C_ON : C_TEXT);
        if (a->hint[0]) ui_text(k, a->hint, 66 + nw + 12, cy + 1, LW - nw - 118, 14, 500, on ? C_ON : C_MUTED);
    }
    if (!nshown) ui_text(k, "No app with that name", 24, 62 + ROW / 2.0, 0, 17, 500, C_MUTED);
    if (nshown > R) { double t = lh - 118; ui_col(k, C_LINE); cairo_rectangle(k, LW - 4, 62 + t * scroll / nshown, 3, t * R / nshown); cairo_fill(k); }
    /* power: the first press asks, the second does it */
    ui_col(k, C_LINE); cairo_rectangle(k, 0, lh - 56, W, 1); cairo_fill(k);
    const char *n[2] = { confirm_ == 'o' ? "Click again to shut down" : "Shut down", confirm_ == 'r' ? "Click again to restart" : "Restart" };
    ui_text(k, n[0], 24, lh - 28, 0, 16, 600, confirm_ == 'o' ? C_REDHI : C_TEXT);
    ui_text(k, n[1], LW / 2.0 + 10, lh - 28, 0, 16, 600, confirm_ == 'r' ? C_REDHI : C_TEXT);
    cairo_pop_group_to_source(k); cairo_paint(k); cairo_destroy(k); cairo_surface_destroy(s); XFlush(d);
}
static void close_menu(void) {
    if (!open_) return;
    open_ = false; XUngrabKeyboard(d, CurrentTime); XUngrabPointer(d, CurrentTime); XUnmapWindow(d, menu); draw_bar();
}
static void open_menu(void) {
    if (open_) { close_menu(); return; }
    if (hint) { hint = false; paint_wall(); }
    load_apps(); query[0] = 0; confirm_ = 0; lh = mh - BARH < 640 ? mh - BARH : 640; filter();
    int W = LW + (int)(lh * SLANT * 0.35) + 1;
    XMoveResizeWindow(d, menu, mx, my + mh - BARH - lh, (unsigned)W, (unsigned)lh);
    XPoint p[4] = { { 0, 0 }, { (short)cut_at(0), 0 }, { (short)cut_at(lh), (short)lh }, { 0, (short)lh } };
    Region r = XPolygonRegion(p, 4, WindingRule); XShapeCombineRegion(d, menu, ShapeBounding, 0, 0, r, ShapeSet); XDestroyRegion(r);
    XMapRaised(d, menu); XSync(d, False);
    bool got = false;
    for (int i = 0; i < 40 && !got; i++) {  /* the Super key may still hold the keyboard for a moment */
        got = XGrabKeyboard(d, menu, True, GrabModeAsync, GrabModeAsync, CurrentTime) == GrabSuccess; if (!got) usleep(10000);
    }
    XGrabPointer(d, menu, True, ButtonPressMask | ButtonReleaseMask | PointerMotionMask, GrabModeAsync, GrabModeAsync, None, None, CurrentTime);
    open_ = true; draw_menu(); draw_bar();
}
static void launch(int i) {
    if (i < 0 || i >= nshown) return;
    App a = apps[shown[i]]; close_menu();
    if (a.term) { char c[400]; char *q = g_shell_quote(a.exec); snprintf(c, sizeof c, "exec krox-term -e %s", q); g_free(q); spawn(c); } else spawn(a.exec);
}
static void power(char w) {
    if (confirm_ != w) { confirm_ = w; draw_menu(); return; }
    close_menu(); spawn(w == 'o' ? "exec systemctl poweroff" : "exec systemctl reboot");
}
static void menu_key(XKeyEvent *e) {
    char b[32]; KeySym k; int n = XLookupString(e, b, sizeof b - 1, &k, NULL); size_t l = strlen(query); int R = rows();
    confirm_ = 0;
    if (k == XK_Escape || k == XK_Super_L || k == XK_Super_R) { close_menu(); return; }
    if (k == XK_Return || k == XK_KP_Enter) { launch(sel); return; }
    if (k == XK_BackSpace) { if (l) { *g_utf8_find_prev_char(query, query + l) = 0; filter(); } }
    else if (k == XK_Down) { if (sel + 1 < nshown) sel++; } else if (k == XK_Up) { if (sel) sel--; }
    else if (k == XK_Next) sel = sel + R < nshown ? sel + R : nshown ? nshown - 1 : 0;
    else if (k == XK_Prior) sel = sel > R ? sel - R : 0;
    else {
        char u[8] = { 0 }; long c = k >= 0x1000000 ? (long)(k & 0xffffff) : 0;
        /* letters outside Latin-1 come as key names, not text */
        switch (k) { case XK_idotless: c = 0x131; break; case XK_gbreve: c = 0x11f; break; case XK_scedilla: c = 0x15f; break;
                     case XK_Iabovedot: c = 'i'; break; case XK_Gbreve: c = 0x11f; break; case XK_Scedilla: c = 0x15f; break; default: break; }
        if (!c && n > 0 && (unsigned char)b[0] >= 32 && b[0] != 127) c = (unsigned char)b[0];
        if (c && !(e->state & (ControlMask | Mod1Mask))) { u[g_unichar_to_utf8((gunichar)c, u)] = 0; if (l + strlen(u) < sizeof query - 1) { strcat(query, u); filter(); } }
    }
    if (sel < scroll) scroll = sel;
    if (sel >= scroll + R) scroll = sel - R + 1;
    draw_menu();
}
static void menu_click(XButtonEvent *e) {
    double x = e->x, y = e->y; int R = rows();
    if (x < 0 || y < 0 || y >= lh || x > cut_at(y)) {
        bool on_mark = e->x_root >= mx && e->x_root < mx + 86 && e->y_root >= my + mh - BARH; (void)on_mark; close_menu(); return;
    }
    if (e->button == 4) { if (scroll) scroll--; draw_menu(); return; }
    if (e->button == 5) { if (scroll + R < nshown) scroll++; draw_menu(); return; }
    if (e->button != 1) return;
    if (y >= 62 && y < lh - 56) { confirm_ = 0; launch(scroll + (int)((y - 62) / ROW)); }
    else if (y >= lh - 56) power(x < LW / 2.0 ? 'o' : 'r');
}
static void menu_move(XMotionEvent *e) {
    if (e->x < 0 || e->x > LW || e->y < 62 || e->y >= lh - 56) return;
    int i = scroll + (e->y - 62) / ROW; if (i < nshown && i != sel && i < scroll + rows()) { sel = i; draw_menu(); }
}

/* ---- bar input ---- */
static int at(double x, double y) {
    x -= (BARH - y) * SLANT * 0.5;
    for (int i = 0; i < ncell; i++) if (x >= cells[i].x0 && x < cells[i].x1) return cells[i].id;
    for (int i = 0; i < nwin; i++) if (x >= wins[i].x0 && x < wins[i].x1) return C_ID_WIN + i;
    return C_NONE;
}
static void bar_click(XButtonEvent *e) {
    int id = at(e->x, e->y);
    if (id >= C_ID_WIN) {
        Win *w = &wins[id - C_ID_WIN];
        if (e->button == 2) tell(w->w, a_close, CurrentTime, 2);
        else if (e->button == 1) { if (w->w == active && !w->hidden) tell(w->w, a_change, IconicState, 0); else tell(w->w, a_active, 2, (long)e->time); }
        return;
    }
    if (id == C_VOL && (e->button == 4 || e->button == 5)) {
        spawn(e->button == 4 ? "wpctl set-volume -l 1.0 @DEFAULT_AUDIO_SINK@ 5%+" : "wpctl set-volume @DEFAULT_AUDIO_SINK@ 5%-");
        usleep(30000); vol_ask(); return;
    }
    if (e->button != 1) return;
    if (id >= C_PIN && id < C_PIN + NPIN) { App *a = app_file(pins[id - C_PIN]); if (a) spawn(a->exec); return; }
    switch (id) {
    case C_LAUNCH: open_menu(); break;
    case C_LAYOUT: { XkbStateRec s; if (XkbGetState(d, XkbUseCoreKbd, &s) == Success) XkbLockGroup(d, XkbUseCoreKbd, s.locked_group ? 0 : 1); break; }
    case C_VOL: spawn("exec krox-settings sound"); break;
    case C_NET: spawn("exec krox-settings wifi"); break;
    case C_RAM: spawn("exec krox-settings about"); break;
    case C_UPD: spawn("exec krox-settings update"); break;
    default: break;
    }
}

static void desk_click(XButtonEvent *e) {
    static Time last; static int which = -1; int i = desk_at(e->x_root, e->y_root);
    if (e->button == 3) { spawn("exec krox-settings look"); return; }
    if (e->button != 1) return;
    if (i >= 0 && i == which && e->time - last < 450) { last = 0; which = dsel = -1; touch_item(i); if (items[i].exec[0]) spawn(items[i].exec); return; }
    last = e->time; which = i; if (dsel != i) { int o = dsel; dsel = i; touch_item(o); touch_item(i); }
}

static void arrange(void) {
    int n = 0; mx = my = 0; mw = DisplayWidth(d, scr); mh = DisplayHeight(d, scr);
    XRRMonitorInfo *m = XRRGetMonitors(d, root, True, &n);
    if (m && n > 0 && m[0].width > 0) { int b = 0; for (int i = 0; i < n; i++) if (m[i].primary) b = i; mx = m[b].x; my = m[b].y; mw = m[b].width; mh = m[b].height; }
    if (m) XRRFreeMonitors(m);
    XMoveResizeWindow(d, bar, mx, my + mh - BARH, (unsigned)mw, BARH);
    long bottom = DisplayHeight(d, scr) - (my + mh) + BARH;
    long s[12] = { 0, 0, 0, bottom, 0, 0, 0, 0, 0, 0, mx, mx + mw - 1 };
    XChangeProperty(d, bar, a_strutp, XA_CARDINAL, 32, PropModeReplace, (unsigned char *)s, 12);
    XChangeProperty(d, bar, a_strut, XA_CARDINAL, 32, PropModeReplace, (unsigned char *)s, 4);
    XMoveResizeWindow(d, desk, 0, 0, (unsigned)DisplayWidth(d, scr), (unsigned)DisplayHeight(d, scr)); paint_bg();
}

int main(void) {
    setlocale(LC_ALL, ""); ui_load();
    if (!(d = XOpenDisplay(NULL))) { fputs("krox-bar: no display\n", stderr); return 1; }
    fcntl(ConnectionNumber(d), F_SETFD, FD_CLOEXEC);
    XSetErrorHandler(on_xerror); signal(SIGCHLD, SIG_IGN); signal(SIGPIPE, SIG_IGN); setpriority(PRIO_PROCESS, 0, -5);
    struct sigaction sa = { .sa_handler = on_term }; sigaction(SIGTERM, &sa, NULL);
    scr = DefaultScreen(d); root = RootWindow(d, scr);
#define AT(v, n) v = XInternAtom(d, n, False)
    AT(a_list, "_NET_CLIENT_LIST"); AT(a_active, "_NET_ACTIVE_WINDOW"); AT(a_name, "_NET_WM_NAME"); AT(a_utf8, "UTF8_STRING");
    AT(a_state, "_NET_WM_STATE"); AT(a_hidden, "_NET_WM_STATE_HIDDEN"); AT(a_attn, "_NET_WM_STATE_DEMANDS_ATTENTION");
    AT(a_skip, "_NET_WM_STATE_SKIP_TASKBAR"); AT(a_launch, "_KROX_LAUNCHER"); AT(a_close, "_NET_CLOSE_WINDOW"); AT(a_type, "_NET_WM_WINDOW_TYPE");
    AT(a_dock, "_NET_WM_WINDOW_TYPE_DOCK"); AT(a_strut, "_NET_WM_STRUT"); AT(a_strutp, "_NET_WM_STRUT_PARTIAL"); AT(a_change, "WM_CHANGE_STATE");
    AT(a_look, "_KROX_LOOK"); AT(a_geo, "_NET_WM_ICON_GEOMETRY"); AT(a_icon, "_NET_WM_ICON"); AT(a_desktop, "_NET_WM_WINDOW_TYPE_DESKTOP"); AT(a_xroot, "_XROOTPMAP_ID");
    XSelectInput(d, root, PropertyChangeMask | StructureNotifyMask);
    int e1; if (!XRRQueryExtension(d, &rr_base, &e1)) rr_base = -1000; else XRRSelectInput(d, root, RRScreenChangeNotifyMask);
    int op, er, ma = 1, mi = 0; if (!XkbQueryExtension(d, &op, &xkb_base, &er, &ma, &mi)) xkb_base = -1000; else XkbSelectEventDetails(d, XkbUseCoreKbd, XkbStateNotify, XkbGroupStateMask, XkbGroupStateMask);
    desk = XCreateSimpleWindow(d, root, 0, 0, 100, 100, 0, 0, 0); XSelectInput(d, desk, ButtonPressMask | PointerMotionMask | LeaveWindowMask); XStoreName(d, desk, "KroxDesk");
    XChangeProperty(d, desk, a_type, XA_ATOM, 32, PropModeReplace, (unsigned char *)&a_desktop, 1); load_apps(); read_desk();
    char dd[600]; snprintf(dd, sizeof dd, "%s/Desktop", getenv("HOME") ? getenv("HOME") : ""); int ino = inotify_init1(IN_NONBLOCK | IN_CLOEXEC); if (ino >= 0) inotify_add_watch(ino, dd, IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO);
    bar = XCreateSimpleWindow(d, root, 0, 0, 100, BARH, 0, 0, ui_look.t->base); menu = XCreateSimpleWindow(d, root, 0, 0, 100, 100, 0, 0, ui_look.t->panel);
    XSetWindowAttributes a = { .override_redirect = True }; XChangeWindowAttributes(d, menu, CWOverrideRedirect, &a);
    XSelectInput(d, bar, ExposureMask | ButtonPressMask | PointerMotionMask | LeaveWindowMask); XSelectInput(d, menu, ExposureMask | ButtonPressMask | PointerMotionMask | KeyPressMask);
    XChangeProperty(d, bar, a_type, XA_ATOM, 32, PropModeReplace, (unsigned char *)&a_dock, 1);
    XStoreName(d, bar, "KroxBar"); arrange(); XMapWindow(d, desk); XMapWindow(d, bar); read_wins(); look_around(); { struct utsname un; sound = !access("/usr/bin/wpctl", X_OK) && !uname(&un) && strcmp(un.sysname, "Krox"); }      /* our own kernel has no sound yet */
    long tick = 0; bool dirty = true;
    while (!quit) {
        while (XPending(d)) {
            XEvent e; XNextEvent(d, &e);
            if (e.type == Expose) { if (e.xexpose.window == menu) { if (open_) draw_menu(); } else dirty = true; }
            else if (e.type == PropertyNotify) {
                Atom p = e.xproperty.atom;
                if (p == a_look && e.xproperty.window == root) { ui_load(); load_apps(); fact.clock[0] = 0; look_around(); XSetWindowBackground(d, bar, ui_look.t->base); XSetWindowBackground(d, menu, ui_look.t->panel); paint_bg(); dirty = true; if (open_) draw_menu(); }
                if (p == a_icon) for (int i = 0; i < nwin; i++) if (wins[i].w == e.xproperty.window) { if (wins[i].icon) cairo_surface_destroy(wins[i].icon); wins[i].icon = win_icon(wins[i].w); dirty = true; }
                if (p == a_list || p == a_active || p == a_state || p == a_name || p == XA_WM_NAME) { read_wins(); dirty = true; }
            } else if (e.type == ButtonPress) { if (open_) menu_click(&e.xbutton); else if (e.xbutton.window == bar) bar_click(&e.xbutton); else if (e.xbutton.window == desk) desk_click(&e.xbutton); }
            else if (e.type == MotionNotify) {
                if (open_) menu_move(&e.xmotion); else if (e.xmotion.window == desk) { while (XCheckTypedWindowEvent(d, desk, MotionNotify, &e)) {} int i = desk_at(e.xmotion.x_root, e.xmotion.y_root); if (i != dhover) { int o = dhover; dhover = i; touch_item(o); touch_item(i); } } else if (e.xmotion.window == bar) { static time_t asked; if (time(NULL) - asked > 3) { asked = time(NULL); vol_ask(); }      /* the volume is fresh when a hand comes near */
                    int h = at(e.xmotion.x, e.xmotion.y); if (h != hover) { hover = h; dirty = true; } }
            } else if (e.type == LeaveNotify) { if (e.xcrossing.window == desk && dhover >= 0) { int o = dhover; dhover = -1; touch_item(o); } if (hover) { hover = 0; dirty = true; } }
            else if (e.type == KeyPress) { if (open_) menu_key(&e.xkey); }
            else if (e.type == ClientMessage) { if (e.xclient.message_type == a_launch) open_menu(); }
            else if (e.type == MappingNotify) XRefreshKeyboardMapping(&e.xmapping);
            else if (e.type == rr_base + RRScreenChangeNotify) { XRRUpdateConfiguration(&e); close_menu(); arrange(); dirty = true; }
            else if (e.type == xkb_base) dirty = true;
        }
        if (dirty) { draw_bar(); dirty = false; }
        XFlush(d);
        if (XPending(d)) continue;
        struct pollfd f[3] = { { ConnectionNumber(d), POLLIN, 0 }, { volfd, POLLIN, 0 }, { ino, POLLIN, 0 } };
        /* the next look: five seconds on, or right at the full minute for the clock */
        struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts); int left = 60000 - (int)((ts.tv_sec % 60) * 1000 + ts.tv_nsec / 1000000) + 5;
        int r = poll(f, 3, left < 5000 ? left : 5000);
        if (f[2].revents & POLLIN) { char junk[4096]; while (read(ino, junk, sizeof junk) > 0) {} read_desk(); dsel = dhover = -1; paint_wall(); }
        if (volfd >= 0 && f[1].revents && vol_read()) dirty = true;
        if (r > 0 && (f[0].revents & (POLLHUP | POLLERR))) break;
        static time_t last; time_t now = time(NULL);
        if (now - last >= 4 || now / 60 != last / 60) { last = now; dirty |= look_around(); if (++tick % 12 == 0 && volume >= 0) vol_ask(); }
    }
    XCloseDisplay(d); return 0;
}
