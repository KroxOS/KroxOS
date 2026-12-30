/* kanka-bar: wallpaper, bar, launcher and power menu. Knows windows only through EWMH. */
#define _GNU_SOURCE
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/XKBlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/Xrandr.h>
#include <X11/extensions/shape.h>
#include <X11/keysym.h>
#include <cairo-xlib.h>
#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <locale.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "../common/ui.h"

enum { BARH = 42, LW = 460, ROW = 46, MAXWIN = 64, MAXAPP = 256 };
typedef struct { Window w; char title[200]; bool hidden, urgent; double x0, x1; } Win;
typedef struct { char name[96], exec[256], hint[96], key[96]; bool term; } App;
typedef struct { double x0, x1; int id; } Cell;
enum { C_NONE, C_LAUNCH, C_LAYOUT, C_RAM, C_VOL, C_NET, C_BAT, C_CLOCK, C_ID_WIN = 100 };

static Display *d; static int scr, rr_base, xkb_base; static Window root, bar, menu; static Pixmap wall;
static int mx, my, mw, mh;               /* the main monitor */
static Win wins[MAXWIN]; static int nwin; static Window active;
static App apps[MAXAPP]; static int napp, shown[MAXAPP], nshown, sel, scroll;
static Cell cells[16]; static int ncell; static int hover;
static bool open_; static char query[64]; static int lh;
static int volume = -1, volfd = -1; static pid_t volpid; static char volbuf[128]; static size_t vollen; static bool muted;
static char confirm_; static volatile sig_atomic_t quit;
static Atom a_list, a_active, a_name, a_utf8, a_state, a_hidden, a_attn, a_skip, a_launch, a_close, a_type, a_dock, a_strut, a_strutp, a_change;

static int on_xerror(Display *p, XErrorEvent *e) { (void)p; (void)e; return 0; }
static void on_term(int s) { (void)s; quit = 1; }

static void spawn(const char *cmd) {
    if (fork() == 0) {
        close(ConnectionNumber(d)); setsid(); signal(SIGCHLD, SIG_DFL); signal(SIGPIPE, SIG_DFL);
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
    if (volpid == 0) { dup2(p[1], 1); execlp("timeout", "timeout", "3", "wpctl", "get-volume", "@DEFAULT_AUDIO_SINK@", (char *)NULL); _exit(127); }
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
    unsigned long n; Window *v = (Window *)prop(root, a_list, XA_WINDOW, 32, &n); nwin = 0;
    for (unsigned long i = 0; i < n && nwin < MAXWIN; i++) {
        unsigned long k; bool skip = false; Win *w = &wins[nwin]; memset(w, 0, sizeof *w); w->w = v[i];
        Atom *s = (Atom *)prop(v[i], a_state, XA_ATOM, 32, &k);
        for (unsigned long j = 0; j < k; j++) { skip |= s[j] == a_skip; w->hidden |= s[j] == a_hidden; w->urgent |= s[j] == a_attn; }
        if (s) XFree(s);
        if (skip) continue;
        XSelectInput(d, v[i], PropertyChangeMask);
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
    if (v) XFree(v);
    Window *a = (Window *)prop(root, a_active, XA_WINDOW, 32, &n); active = a ? *a : None; if (a) XFree(a);
}
static void tell(Window w, Atom type, long a0, long a1) {
    XEvent e; memset(&e, 0, sizeof e);
    e.xclient.type = ClientMessage; e.xclient.window = w; e.xclient.message_type = type; e.xclient.format = 32;
    e.xclient.data.l[0] = a0; e.xclient.data.l[1] = a1;
    XSendEvent(d, root, False, SubstructureRedirectMask | SubstructureNotifyMask, &e);
}

/* ---- wallpaper ---- */
static void paint_wall(void) {
    int sw = DisplayWidth(d, scr), sh = DisplayHeight(d, scr);
    Pixmap p = XCreatePixmap(d, root, (unsigned)sw, (unsigned)sh, (unsigned)DefaultDepth(d, scr));
    cairo_surface_t *s = cairo_xlib_surface_create(d, p, DefaultVisual(d, scr), sw, sh); cairo_t *k = cairo_create(s);
    ui_col(k, C_BASE); cairo_paint(k);
    double H = mh, u = H / 100;
    cairo_translate(k, mx, my);
    cairo_pattern_t *g = cairo_pattern_create_linear(0, 0, 0, H);
    cairo_pattern_add_color_stop_rgb(g, 0, 0.84, 0.07, 0.165); cairo_pattern_add_color_stop_rgb(g, 1, 0.30, 0.02, 0.06);
    double x = mw * 0.60;
    ui_slab(k, x - 30 * u, 0, 22 * u, H); ui_col(k, C_PANEL); cairo_fill(k);
    ui_slab(k, x - 6 * u, 0, 26 * u, H); cairo_set_source(k, g); cairo_fill(k);
    ui_slab(k, x + 22.5 * u, 0, 2.4 * u, H); cairo_set_source(k, g); cairo_fill(k);
    ui_slab(k, x + 27 * u, 0, 0.7 * u, H); cairo_set_source(k, g); cairo_fill(k);
    cairo_pattern_destroy(g);
    cairo_destroy(k); cairo_surface_destroy(s);
    XSetWindowBackgroundPixmap(d, root, p); XClearWindow(d, root);
    if (wall) XFreePixmap(d, wall);
    wall = p;
}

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
static void draw_bar(void) {
    cairo_surface_t *s = cairo_xlib_surface_create(d, bar, DefaultVisual(d, scr), mw, BARH); cairo_t *k = cairo_create(s);
    char b[64], b2[32]; ncell = 0;
    cairo_push_group(k);
    ui_col(k, C_BASE); cairo_paint(k); ui_col(k, C_LINE); cairo_rectangle(k, 0, 0, mw, 1); cairo_fill(k);
    /* launcher */
    ui_slab(k, -BARH, 0, 78 + BARH, BARH); ui_col(k, open_ || hover == C_LAUNCH ? C_REDHI : C_RED); cairo_fill(k);
    ui_slab(k, 83, 0, 4, BARH); ui_cola(k, C_RED, .5); cairo_fill(k);
    ui_mark(k, 27, 11, 20); ui_col(k, C_TEXT); cairo_fill(k); add_cell(0, 86, C_LAUNCH);
    /* facts, right to left */
    double r = mw - 6; time_t t = time(NULL); struct tm tm; localtime_r(&t, &tm);
    strftime(b, sizeof b, "%H:%M", &tm); strftime(b2, sizeof b2, "%a %d %b", &tm); r = cell(k, r, b, b2, C_TEXT, C_CLOCK);
    int bt = battery(); if (bt >= 0) { snprintf(b, sizeof b, "%d%%", bt); r = cell(k, r, b, "Battery", bt < 15 ? C_REDHI : C_TEXT, C_BAT); }
    int ns = net_state(); r = cell(k, r, ns == 2 ? "Wi-Fi" : ns ? "Online" : "Offline", NULL, ns ? C_TEXT : C_MUTED, C_NET);
    if (volume >= 0) { snprintf(b, sizeof b, muted ? "Muted" : "%d%%", volume); r = cell(k, r, b, "Sound", muted ? C_MUTED : C_TEXT, C_VOL); }
    snprintf(b, sizeof b, "%d MB", ram_mb()); r = cell(k, r, b, "RAM", C_TEXT, C_RAM);
    XkbStateRec st; memset(&st, 0, sizeof st); XkbGetState(d, XkbUseCoreKbd, &st);
    r = cell(k, r, st.group ? "US" : "TR", NULL, C_TEXT, C_LAYOUT);
    /* windows */
    double x = 98, avail = r - x - 24, each = nwin ? fmin(210, avail / nwin) : 0;
    for (int i = 0; i < nwin; i++) {
        Win *w = &wins[i]; w->x0 = x; w->x1 = x + each; bool on = w->w == active && !w->hidden;
        if (each < 18) { w->x0 = w->x1 = 0; continue; }
        ui_slab(k, x, 1, each - 5, BARH - 1);
        ui_col(k, on ? C_RAISED : hover == C_ID_WIN + i ? C_LINE : C_PANEL); cairo_fill(k);
        if (on || w->urgent) { ui_slab(k, x, BARH - 3, each - 5, 3); ui_col(k, w->urgent ? C_REDHI : C_RED); cairo_fill(k); }
        if (each > 44) ui_text(k, w->title, x + 20, BARH / 2.0, each - 36, 15, on ? 600 : 500, on ? C_TEXT : w->hidden ? HEX(0x776c6d) : C_MUTED);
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
        fclose(f); utf8_fix(a.name); utf8_fix(a.hint);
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
    const char *sys = getenv("KANKA_APPS"); load_dir(sys ? sys : "/usr/share/applications");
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
        double nw = ui_text(k, a->name, 24, cy, 220, 18, 600, C_TEXT);
        if (a->hint[0]) ui_text(k, a->hint, 24 + nw + 12, cy + 1, LW - nw - 76, 14, 500, on ? C_TEXT : C_MUTED);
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
    if (a.term) { char c[400]; char *q = g_shell_quote(a.exec); snprintf(c, sizeof c, "exec kanka-term -e %s", q); g_free(q); spawn(c); } else spawn(a.exec);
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
    switch (id) {
    case C_LAUNCH: open_menu(); break;
    case C_LAYOUT: { XkbStateRec s; if (XkbGetState(d, XkbUseCoreKbd, &s) == Success) XkbLockGroup(d, XkbUseCoreKbd, s.locked_group ? 0 : 1); break; }
    case C_VOL: spawn("exec kanka-settings sound"); break;
    case C_NET: spawn("exec kanka-settings wifi"); break;
    case C_RAM: spawn("exec kanka-settings about"); break;
    default: break;
    }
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
    paint_wall();
}

int main(void) {
    setlocale(LC_ALL, "");
    if (!(d = XOpenDisplay(NULL))) { fputs("kanka-bar: no display\n", stderr); return 1; }
    fcntl(ConnectionNumber(d), F_SETFD, FD_CLOEXEC);
    XSetErrorHandler(on_xerror); signal(SIGCHLD, SIG_IGN); signal(SIGPIPE, SIG_IGN);
    struct sigaction sa = { .sa_handler = on_term }; sigaction(SIGTERM, &sa, NULL);
    scr = DefaultScreen(d); root = RootWindow(d, scr);
#define AT(v, n) v = XInternAtom(d, n, False)
    AT(a_list, "_NET_CLIENT_LIST"); AT(a_active, "_NET_ACTIVE_WINDOW"); AT(a_name, "_NET_WM_NAME"); AT(a_utf8, "UTF8_STRING");
    AT(a_state, "_NET_WM_STATE"); AT(a_hidden, "_NET_WM_STATE_HIDDEN"); AT(a_attn, "_NET_WM_STATE_DEMANDS_ATTENTION");
    AT(a_skip, "_NET_WM_STATE_SKIP_TASKBAR"); AT(a_launch, "_KANKA_LAUNCHER"); AT(a_close, "_NET_CLOSE_WINDOW"); AT(a_type, "_NET_WM_WINDOW_TYPE");
    AT(a_dock, "_NET_WM_WINDOW_TYPE_DOCK"); AT(a_strut, "_NET_WM_STRUT"); AT(a_strutp, "_NET_WM_STRUT_PARTIAL"); AT(a_change, "WM_CHANGE_STATE");
    XSelectInput(d, root, PropertyChangeMask | StructureNotifyMask);
    int e1; if (!XRRQueryExtension(d, &rr_base, &e1)) rr_base = -1000; else XRRSelectInput(d, root, RRScreenChangeNotifyMask);
    int op, er, ma = 1, mi = 0; if (!XkbQueryExtension(d, &op, &xkb_base, &er, &ma, &mi)) xkb_base = -1000; else XkbSelectEventDetails(d, XkbUseCoreKbd, XkbStateNotify, XkbGroupStateMask, XkbGroupStateMask);
    bar = XCreateSimpleWindow(d, root, 0, 0, 100, BARH, 0, 0, 0x0c0a0b); menu = XCreateSimpleWindow(d, root, 0, 0, 100, 100, 0, 0, 0x161213);
    XSetWindowAttributes a = { .override_redirect = True }; XChangeWindowAttributes(d, menu, CWOverrideRedirect, &a);
    XSelectInput(d, bar, ExposureMask | ButtonPressMask | PointerMotionMask | LeaveWindowMask); XSelectInput(d, menu, ExposureMask | ButtonPressMask | PointerMotionMask | KeyPressMask);
    XChangeProperty(d, bar, a_type, XA_ATOM, 32, PropModeReplace, (unsigned char *)&a_dock, 1);
    XStoreName(d, bar, "KankaBar"); arrange(); XMapWindow(d, bar); read_wins(); vol_ask();
    long tick = 0; bool dirty = true;
    while (!quit) {
        while (XPending(d)) {
            XEvent e; XNextEvent(d, &e);
            if (e.type == Expose) { if (e.xexpose.window == menu) { if (open_) draw_menu(); } else dirty = true; }
            else if (e.type == PropertyNotify) {
                Atom p = e.xproperty.atom;
                if (p == a_list || p == a_active || p == a_state || p == a_name || p == XA_WM_NAME) { read_wins(); dirty = true; }
            } else if (e.type == ButtonPress) { if (open_) menu_click(&e.xbutton); else if (e.xbutton.window == bar) bar_click(&e.xbutton); }
            else if (e.type == MotionNotify) {
                if (open_) menu_move(&e.xmotion); else if (e.xmotion.window == bar) { int h = at(e.xmotion.x, e.xmotion.y); if (h != hover) { hover = h; dirty = true; } }
            } else if (e.type == LeaveNotify) { if (hover) { hover = 0; dirty = true; } }
            else if (e.type == KeyPress) { if (open_) menu_key(&e.xkey); }
            else if (e.type == ClientMessage) { if (e.xclient.message_type == a_launch) open_menu(); }
            else if (e.type == MappingNotify) XRefreshKeyboardMapping(&e.xmapping);
            else if (e.type == rr_base + RRScreenChangeNotify) { XRRUpdateConfiguration(&e); close_menu(); arrange(); dirty = true; }
            else if (e.type == xkb_base) dirty = true;
        }
        if (dirty) { draw_bar(); dirty = false; }
        XFlush(d);
        if (XPending(d)) continue;
        struct pollfd f[2] = { { ConnectionNumber(d), POLLIN, 0 }, { volfd, POLLIN, 0 } };
        int r = poll(f, 2, 2000);
        if (volfd >= 0 && f[1].revents && vol_read()) dirty = true;
        if (r > 0 && (f[0].revents & (POLLHUP | POLLERR))) break;
        static time_t last; time_t now = time(NULL);
        if (now - last >= 2) { last = now; dirty = true; if (++tick % 5 == 0) vol_ask(); }
    }
    XCloseDisplay(d); return 0;
}
