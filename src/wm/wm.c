/* krox-wm: the window manager of KroxOS. Talks to the bar only through EWMH. */
#define _GNU_SOURCE
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/XKBlib.h>
#include <X11/cursorfont.h>
#include <X11/extensions/Xrandr.h>
#include <X11/extensions/shape.h>
#include <X11/XF86keysym.h>
#include <X11/keysym.h>
#include <cairo-xlib.h>
#include <errno.h>
#include <poll.h>
#include <sys/resource.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <math.h>
#include "../common/ui.h"
#include "../common/box.h"

enum { BORDER = 4, TITLE = 36, BTN = 36, EDGE = 8, NDESK = 4 };
enum { T_NORMAL, T_DIALOG, T_DOCK, T_DESKTOP, T_PLAIN };
enum { M_NONE, M_FULL, M_LEFT, M_RIGHT, M_TL, M_TR, M_BL, M_BR };
enum { FLOAT, TILE, ZEN };                                 /* how windows are placed; changes at once, without a restart */
enum { H_NONE, H_TITLE, H_MIN, H_MAX, H_CLOSE, H_SIZE, H_ICE };

typedef struct { int x, y, w, h; } Rect;
typedef struct Client Client;
struct Client {
    Window win, frame;          /* frame is None for docks and the desktop */
    Rect g, old;                /* client area on the root; before maximizing */
    Rect laid; int laid_t, laid_b;   /* as it was put on the screen last */
    int type, max;
    bool full, iconic, above, deco, input, takefocus, candelete, canping, skip, hung, urgent, iced, ghost; int pid;
    int minw, minh, maxw, maxh, incw, inch, basew, baseh;
    Window trans;
    int strut[4];               /* left right top bottom */
    int hover; int desk; bool away, tiled, zen; long order;   /* away: on another desktop; order: place in the tiling */
    long long pinged;           /* ms when a close was asked, 0 if answered */
    char title[256];
    Client *next;               /* stacking order, top first */
    Client *mru;                /* focus order, last used first */
    unsigned long serial;       /* map order for _NET_CLIENT_LIST */
};

#define ATOMS(X) X(WM_PROTOCOLS) X(WM_DELETE_WINDOW) X(WM_TAKE_FOCUS) X(WM_STATE) X(WM_CHANGE_STATE) \
 X(UTF8_STRING) X(_MOTIF_WM_HINTS) X(_NET_SUPPORTED) X(_NET_SUPPORTING_WM_CHECK) X(_NET_WM_NAME) \
 X(_NET_CLIENT_LIST) X(_NET_CLIENT_LIST_STACKING) X(_NET_ACTIVE_WINDOW) X(_NET_CLOSE_WINDOW) \
 X(_NET_WORKAREA) X(_NET_NUMBER_OF_DESKTOPS) X(_NET_CURRENT_DESKTOP) X(_NET_WM_DESKTOP) \
 X(_NET_DESKTOP_GEOMETRY) X(_NET_DESKTOP_VIEWPORT) X(_NET_FRAME_EXTENTS) X(_NET_REQUEST_FRAME_EXTENTS) \
 X(_NET_WM_STATE) X(_NET_WM_STATE_FULLSCREEN) X(_NET_WM_STATE_MAXIMIZED_VERT) \
 X(_NET_WM_STATE_MAXIMIZED_HORZ) X(_NET_WM_STATE_HIDDEN) X(_NET_WM_STATE_ABOVE) \
 X(_NET_WM_STATE_SKIP_TASKBAR) X(_NET_WM_STATE_DEMANDS_ATTENTION) X(_NET_WM_STATE_FOCUSED) \
 X(_NET_WM_WINDOW_TYPE) X(_NET_WM_WINDOW_TYPE_DOCK) X(_NET_WM_WINDOW_TYPE_DESKTOP) \
 X(_NET_WM_WINDOW_TYPE_DIALOG) X(_NET_WM_WINDOW_TYPE_SPLASH) X(_NET_WM_WINDOW_TYPE_UTILITY) \
 X(_NET_WM_WINDOW_TYPE_NORMAL) X(_NET_WM_STRUT) X(_NET_WM_STRUT_PARTIAL) X(_NET_WM_PING) X(_NET_WM_PID) X(_KROX_BOX) X(_KROX_MODE) X(_KROX_DO) X(_KROX_EDGE) X(_KROX_SLIDE) X(_KROX_KEEP) \
 X(_NET_WM_MOVERESIZE) X(_NET_SHOWING_DESKTOP) X(_NET_WM_ALLOWED_ACTIONS) X(_KROX_LAUNCHER) X(_KROX_LOOK) X(_KROX_ICONIFY) X(_KROX_GLIDE) X(_NET_WM_ICON_GEOMETRY)
#define X(a) A##a,
enum { ATOMS(X) NATOMS };
#undef X
#define X(a) #a,
static const char *atom_names[] = { ATOMS(X) };
#undef X
static Atom A[NATOMS];

static Display *d;
static int scr, sw, sh, rr_base;
static Window root, check, osd;
static Client *stack, *mru, *focused;
static Time now_t = CurrentTime;
static unsigned long serial;
static volatile sig_atomic_t quit;
static Visual *argb_v; static Colormap argb_c;
static bool other_wm, super_alone, showing;
static Client *tab_sel; static int mode_, desk_; static double ratio = .55; static Window snap; static int snap_to;
static unsigned int numlock;

static struct { Client *c; int mode, edge, px, py; Rect g; bool moved, want; int x, y; long long t; } drag;     /* want: the hand is at x, y and the window is not there yet */
enum { ED_L = 1, ED_R = 2, ED_T = 4, ED_B = 8 };

static long long ms(void) {
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}
static int imax(int a, int b) { return a > b ? a : b; }
static int imin(int a, int b) { return a < b ? a : b; }
static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* A window may vanish at any moment, so errors about windows are normal and ignored. */
static int on_xerror(Display *dp, XErrorEvent *e) {
    (void)dp;
    if (e->error_code == BadAccess && e->request_code == 2) other_wm = true;
    return 0;
}
static int on_xio(Display *dp) { (void)dp; _exit(1); }
static void on_term(int s) { (void)s; quit = 1; }

static void spawn(const char *cmd) {
    if (fork() == 0) {
        close(ConnectionNumber(d));
        setsid(); box_new_app(cmd);
        signal(SIGCHLD, SIG_DFL); setpriority(PRIO_PROCESS, 0, 0);
        execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
        _exit(127);
    }
}

/* ---- properties ---- */
static unsigned char *prop(Window w, Atom p, Atom type, int fmt, unsigned long *n) {
    Atom rt; int rf; unsigned long left; unsigned char *v = NULL;
    *n = 0;
    if (XGetWindowProperty(d, w, p, 0, 4096, False, type, &rt, &rf, n, &left, &v) != Success) return NULL;
    if (!v || rf != fmt || *n == 0) { if (v) XFree(v); *n = 0; return NULL; }
    return v;
}
static void setprop(Window w, int a, Atom type, const long *v, int n) {
    XChangeProperty(d, w, A[a], type, 32, PropModeReplace, (const unsigned char *)v, n);
}
static bool has_atom(Window w, Atom p, Atom want) {
    unsigned long n; Atom *v = (Atom *)prop(w, p, XA_ATOM, 32, &n); bool r = false;
    for (unsigned long i = 0; i < n; i++) r |= v[i] == want;
    if (v) XFree(v);
    return r;
}

static Client *find(Window w) {
    if (w == None || w == root) return NULL;
    for (Client *c = stack; c; c = c->next) if (c->win == w || c->frame == w) return c;
    return NULL;
}
static bool managed(const Client *c) { return c->frame != None; }
static bool listed(const Client *c) { return managed(c); }

static bool seen(const Client *c) { return managed(c) && !c->iconic && !c->away; }
static int inset_b(const Client *c) { return c->deco && !c->full ? (c->max == M_FULL ? 0 : BORDER) : 0; }
static int inset_t(const Client *c) { return c->deco && !c->full ? (c->zen ? 0 : TITLE) : 0; }
static Rect frame_rect(const Client *c) {
    int b = inset_b(c), t = inset_t(c);
    return (Rect){ c->g.x - b, c->g.y - t, c->g.w + 2 * b, c->g.h + t + b };
}

static void read_title(Client *c) {
    unsigned long n; char *v = (char *)prop(c->win, A[A_NET_WM_NAME], A[AUTF8_STRING], 8, &n);
    c->title[0] = 0;
    if (v) { snprintf(c->title, sizeof c->title, "%s", v); XFree(v); }
    else {
        XTextProperty t; char **l = NULL; int cnt = 0;
        if (XGetWMName(d, c->win, &t) && t.value) {
            if (Xutf8TextPropertyToTextList(d, &t, &l, &cnt) >= 0 && cnt > 0 && l)
                snprintf(c->title, sizeof c->title, "%s", l[0]);
            if (l) XFreeStringList(l);
            XFree(t.value);
        }
    }
    const char *end; /* a cut in the middle of a letter is not valid UTF-8 */
    if (!g_utf8_validate(c->title, -1, &end)) c->title[end - c->title] = 0;
}
static void read_hints(Client *c) {
    XWMHints *h = XGetWMHints(d, c->win);
    c->input = true;
    if (h) { if (h->flags & InputHint) c->input = h->input; c->urgent = (h->flags & XUrgencyHint) != 0; XFree(h); }
}
static void read_protocols(Client *c) {
    Atom *p = NULL; int n = 0;
    c->candelete = c->takefocus = c->canping = false;
    if (XGetWMProtocols(d, c->win, &p, &n)) {
        for (int i = 0; i < n; i++) {
            if (p[i] == A[AWM_DELETE_WINDOW]) c->candelete = true;
            if (p[i] == A[AWM_TAKE_FOCUS]) c->takefocus = true;
            if (p[i] == A[A_NET_WM_PING]) c->canping = true;
        }
        if (p) XFree(p);
    }
}
static void read_size(Client *c, XSizeHints *out) {
    XSizeHints h; long sup; memset(&h, 0, sizeof h);
    if (!XGetWMNormalHints(d, c->win, &h, &sup)) h.flags = 0;
    c->minw = c->minh = 1; c->maxw = c->maxh = c->basew = c->baseh = 0; c->incw = c->inch = 1;
    if (h.flags & PMinSize) { c->minw = imax(1, h.min_width); c->minh = imax(1, h.min_height); }
    if (h.flags & PMaxSize) { c->maxw = imax(0, h.max_width); c->maxh = imax(0, h.max_height); }
    if (h.flags & PBaseSize) { c->basew = h.base_width; c->baseh = h.base_height; }
    else if (h.flags & PMinSize) { c->basew = h.min_width; c->baseh = h.min_height; }
    if (h.flags & PResizeInc) { c->incw = imax(1, h.width_inc); c->inch = imax(1, h.height_inc); }
    if (out) *out = h;
}
static bool fixed_size(const Client *c) { return c->maxw && c->maxh && c->maxw <= c->minw && c->maxh <= c->minh; }
static void read_motif(Client *c) {
    unsigned long n; long *v = (long *)prop(c->win, A[A_MOTIF_WM_HINTS], AnyPropertyType, 32, &n);
    c->deco = c->type == T_NORMAL || c->type == T_DIALOG;
    if (v) { if (n >= 3 && (v[0] & 2) && v[2] == 0) c->deco = false; XFree(v); }
}
static void read_strut(Client *c) {
    unsigned long n; long *v = (long *)prop(c->win, A[A_NET_WM_STRUT_PARTIAL], XA_CARDINAL, 32, &n);
    if (!v) v = (long *)prop(c->win, A[A_NET_WM_STRUT], XA_CARDINAL, 32, &n);
    memset(c->strut, 0, sizeof c->strut);
    if (v) { if (n >= 4) for (int i = 0; i < 4; i++) c->strut[i] = clamp((int)v[i], 0, 4096); XFree(v); }
}
static int read_type(Window w) {
    unsigned long n; Atom *v = (Atom *)prop(w, A[A_NET_WM_WINDOW_TYPE], XA_ATOM, 32, &n);
    int r = -1;
    for (unsigned long i = 0; i < n && r < 0; i++) {
        if (v[i] == A[A_NET_WM_WINDOW_TYPE_DOCK]) r = T_DOCK;
        else if (v[i] == A[A_NET_WM_WINDOW_TYPE_DESKTOP]) r = T_DESKTOP;
        else if (v[i] == A[A_NET_WM_WINDOW_TYPE_SPLASH]) r = T_PLAIN;
        else if (v[i] == A[A_NET_WM_WINDOW_TYPE_DIALOG] || v[i] == A[A_NET_WM_WINDOW_TYPE_UTILITY]) r = T_DIALOG;
        else if (v[i] == A[A_NET_WM_WINDOW_TYPE_NORMAL]) r = T_NORMAL;
    }
    if (v) XFree(v);
    if (r < 0) { Window t; r = XGetTransientForHint(d, w, &t) ? T_DIALOG : T_NORMAL; }
    return r;
}

/* ---- screens ---- */
static Rect monitor_at(int x, int y) {
    Rect best = { 0, 0, sw, sh }; int n = 0; long bestd = -1;
    XRRMonitorInfo *m = XRRGetMonitors(d, root, True, &n);
    for (int i = 0; m && i < n; i++) {
        long dx = x < m[i].x ? m[i].x - x : x >= m[i].x + m[i].width ? x - m[i].x - m[i].width + 1 : 0;
        long dy = y < m[i].y ? m[i].y - y : y >= m[i].y + m[i].height ? y - m[i].y - m[i].height + 1 : 0;
        if (m[i].width > 0 && m[i].height > 0 && (bestd < 0 || dx + dy < bestd)) {
            bestd = dx + dy; best = (Rect){ m[i].x, m[i].y, m[i].width, m[i].height };
        }
    }
    if (m) XRRFreeMonitors(m);
    return best;
}
static Rect monitor_of(const Client *c) { return monitor_at(c->g.x + c->g.w / 2, c->g.y + c->g.h / 2); }
static Rect workarea(Rect m) {
    int x1 = m.x, y1 = m.y, x2 = m.x + m.w, y2 = m.y + m.h;
    for (Client *c = stack; c; c = c->next) {
        if (c->type != T_DOCK) continue;
        /* a dock counts only on the monitor it sits on */
        if (c->g.x >= m.x + m.w || c->g.x + c->g.w <= m.x || c->g.y >= m.y + m.h || c->g.y + c->g.h <= m.y) continue;
        x1 = imax(x1, c->strut[0]); x2 = imin(x2, sw - c->strut[1]);
        y1 = imax(y1, c->strut[2]); y2 = imin(y2, sh - c->strut[3]);
    }
    if (x2 - x1 < 100 || y2 - y1 < 100) return m;
    return (Rect){ x1, y1, x2 - x1, y2 - y1 };
}
static void publish_workarea(void) {
    Rect w = workarea(monitor_at(0, 0));
    long v[4] = { w.x, w.y, w.w, w.h }, g[2] = { sw, sh };
    setprop(root, A_NET_WORKAREA, XA_CARDINAL, v, 4);
    setprop(root, A_NET_DESKTOP_GEOMETRY, XA_CARDINAL, g, 2);
}

static void keep(Client *c); static void tile(void); static void set_mode(int m); static void lay(Client *c);
/* ---- drawing ---- */
static const Col C_ICE = { .55, .84, 1 }, C_DARK = { .04, .08, .12 }, C_GHOST = { .72, .61, 1 };
static bool can_ice(Client *c) { return c->pid > 1 && c->type != T_DIALOG; }
/* The app behind the window, and all it started, stops or goes on. The kernel does it, through krox-box. */
static void ice(Client *c, bool on) { char s[80]; snprintf(s, sizeof s, "exec krox-box %d %s", c->pid, on ? "freeze" : "thaw"); spawn(s); }
static void pill(cairo_t *k, double *x, double cy, const char *t, Col bg, Col fg) { double tw = ui_width(k, t, 13, 600); ui_round(k, *x, cy - 11, tw + 18, 22, 11); ui_col(k, bg); cairo_fill(k); ui_text(k, t, *x + 9, cy, 0, 13, 600, fg); *x += tw + 26; }
/* What krox-comp draws around the window: the colour of its line. Its corners are round while this is there. */
static void edge(Client *c, bool on) {
    long v[2] = { c->iced ? 0x8cd6ff : c->ghost ? 0xb79bff : on ? (long)ui_look.t->accent : (long)ui_look.t->line, c->iced || c->ghost ? 255 : on ? 170 : 255 };
    if (c->full || c->max == M_FULL || !c->deco) { XDeleteProperty(d, c->frame, A[A_KROX_EDGE]); return; } setprop(c->frame, A_KROX_EDGE, XA_CARDINAL, v, 2);
}
static void draw(Client *c) {
    if (!managed(c)) return;
    bool on = c == focused; edge(c, on); if (!inset_t(c)) return;
    Rect f = frame_rect(c); int b = inset_b(c), it = inset_t(c);
    cairo_surface_t *s = cairo_xlib_surface_create(d, c->frame, DefaultVisual(d, scr), f.w, f.h); cairo_t *k = cairo_create(s);
    Col bg = on ? C_PANEL : C_BASE;
    if (b) { ui_col(k, bg); cairo_rectangle(k, 0, it, b, f.h - it); cairo_rectangle(k, f.w - b, it, b, f.h - it); cairo_rectangle(k, 0, f.h - b, f.w, b); cairo_fill(k); }
    cairo_rectangle(k, 0, 0, f.w, it); cairo_clip(k); cairo_push_group(k); ui_col(k, bg); cairo_paint(k);
    bool canmax = !fixed_size(c), isdlg = c->type == T_DIALOG; int kinds[4], n = 0; double cy = it / 2.0, x = 14;
    kinds[n++] = H_CLOSE; if (canmax) kinds[n++] = H_MAX; if (!isdlg) kinds[n++] = H_MIN; if (can_ice(c)) kinds[n++] = H_ICE;
    if (c->iced) pill(k, &x, cy, T("Stopped"), C_ICE, C_DARK);
    if (c->ghost) pill(k, &x, cy, T("Ghost"), C_GHOST, C_DARK);
    double room = f.w - n * BTN - 16 - x; if (room > 30) ui_text(k, c->hung ? "Frozen. Close again to kill it" : c->title, x, cy, room, 15, 600, c->hung ? C_RED : on ? C_TEXT : C_MUTED);
    for (int i = 0; i < n; i++) {
        double bx = f.w - 4 - (i + 1) * BTN, cx = bx + BTN / 2.0; bool h = c->hover == kinds[i];
        if (h) { ui_round(k, bx + 3, cy - 13, BTN - 6, 26, 8); ui_col(k, kinds[i] == H_CLOSE ? C_RED : C_RAISED); cairo_fill(k); }
        ui_col(k, h && kinds[i] == H_CLOSE ? C_ON : on || h ? C_TEXT : C_MUTED); cairo_set_line_width(k, 1.5); cairo_set_line_cap(k, CAIRO_LINE_CAP_ROUND); cairo_set_line_join(k, CAIRO_LINE_JOIN_ROUND);
        if (kinds[i] == H_CLOSE) { cairo_move_to(k, cx - 4.5, cy - 4.5); cairo_line_to(k, cx + 4.5, cy + 4.5); cairo_move_to(k, cx + 4.5, cy - 4.5); cairo_line_to(k, cx - 4.5, cy + 4.5); }
        else if (kinds[i] == H_MAX) { if (c->max) { ui_round(k, cx - 5, cy - 2, 7, 7, 1.5); cairo_new_sub_path(k); cairo_move_to(k, cx - 1.5, cy - 5); cairo_line_to(k, cx + 5, cy - 5); cairo_line_to(k, cx + 5, cy + 1.5); } else ui_round(k, cx - 5, cy - 5, 10, 10, 2); }
        else if (kinds[i] == H_ICE) { /* a snowflake; while the app is stopped, the sign to go on */
            if (c->iced) { ui_col(k, C_ICE); cairo_move_to(k, cx - 4, cy - 6); cairo_line_to(k, cx + 6, cy); cairo_line_to(k, cx - 4, cy + 6); cairo_close_path(k); cairo_fill(k); }
            else for (int q = 0; q < 3; q++) { double a = M_PI / 2 + q * M_PI / 3, x1 = cos(a) * 6.5, y1 = sin(a) * 6.5; cairo_move_to(k, cx - x1, cy - y1); cairo_line_to(k, cx + x1, cy + y1); for (int z = -1; z <= 1; z += 2) { double px = cx + x1 * .6 * z, py = cy + y1 * .6 * z; cairo_move_to(k, px + cos(a + .8) * 3 * z, py + sin(a + .8) * 3 * z); cairo_line_to(k, px, py); cairo_line_to(k, px + cos(a - .8) * 3 * z, py + sin(a - .8) * 3 * z); } }
            cairo_set_line_width(k, 1.2);
        } else { cairo_move_to(k, cx - 5, cy + 4); cairo_line_to(k, cx + 5, cy + 4); }
        cairo_stroke(k);
    }
    cairo_pop_group_to_source(k); cairo_paint(k); cairo_destroy(k); cairo_surface_destroy(s);
}

static void draw_osd(void) {
    int n = 0; for (Client *c = mru; c; c = c->mru) n += listed(c) && !c->skip && !c->away;
    if (!n) return;
    Rect m = monitor_at(sw / 2, sh / 2); n = imin(n, 12); int w = 480, h = n * 40 + 16;
    XMoveResizeWindow(d, osd, m.x + (m.w - w) / 2, m.y + (m.h - h) / 2, w, h); XMapRaised(d, osd);
    cairo_surface_t *s = cairo_xlib_surface_create(d, osd, argb_v, w, h); cairo_t *k = cairo_create(s); cairo_push_group(k); ui_glass(k, 0, 0, w, h, ROUND, .97); int i = 0;
    for (Client *c = mru; c && i < n; c = c->mru) {
        if (!listed(c) || c->skip || c->away) continue;
        if (c == tab_sel) { ui_round(k, 8, 8 + i * 40, w - 16, 40, 8); ui_col(k, C_RED); cairo_fill(k); }
        ui_text(k, c->title[0] ? c->title : "Untitled", 24, 28 + i * 40, w - 48, 16, 600, c == tab_sel ? C_ON : C_TEXT); i++;
    }
    cairo_pop_group_to_source(k); cairo_set_operator(k, CAIRO_OPERATOR_SOURCE); cairo_paint(k); cairo_destroy(k); cairo_surface_destroy(s);
}
/* Where the window will land, while it is held at an edge. */
static Rect slot(Rect w, int m) {
    int hw = w.w / 2, hh = w.h / 2; Rect r = w; if (m == M_LEFT || m == M_TL || m == M_BL) r.w = hw; if (m == M_RIGHT || m == M_TR || m == M_BR) { r.x += hw; r.w -= hw; } if (m == M_TL || m == M_TR) r.h = hh; if (m == M_BL || m == M_BR) { r.y += hh; r.h -= hh; } return r;
}
static void snap_show(int m, Rect w) {
    if (m == snap_to) return; snap_to = m; if (!m) { XUnmapWindow(d, snap); return; } Rect r = slot(w, m);
    XMoveResizeWindow(d, snap, r.x + 6, r.y + 6, (unsigned)(r.w - 12), (unsigned)(r.h - 12)); XMapRaised(d, snap); if (drag.c) XRaiseWindow(d, drag.c->frame);
    cairo_surface_t *s = cairo_xlib_surface_create(d, snap, argb_v, r.w - 12, r.h - 12); cairo_t *k = cairo_create(s); cairo_set_operator(k, CAIRO_OPERATOR_CLEAR); cairo_paint(k); cairo_set_operator(k, CAIRO_OPERATOR_OVER);
    ui_round(k, 1, 1, r.w - 14, r.h - 14, ROUND); ui_cola(k, C_RED, .22); cairo_fill_preserve(k); ui_cola(k, C_RED, .9); cairo_set_line_width(k, 2); cairo_stroke(k); cairo_destroy(k); cairo_surface_destroy(s);
}

/* ---- state shown to others ---- */
static void publish_state(Client *c) {
    long v[8]; int n = 0;
    if (c->full) v[n++] = A[A_NET_WM_STATE_FULLSCREEN];
    if (c->max == M_FULL) { v[n++] = A[A_NET_WM_STATE_MAXIMIZED_VERT]; v[n++] = A[A_NET_WM_STATE_MAXIMIZED_HORZ]; }
    if (c->iconic) v[n++] = A[A_NET_WM_STATE_HIDDEN];
    if (c->above) v[n++] = A[A_NET_WM_STATE_ABOVE];
    if (c->skip) v[n++] = A[A_NET_WM_STATE_SKIP_TASKBAR];
    if (c->urgent) v[n++] = A[A_NET_WM_STATE_DEMANDS_ATTENTION];
    if (c == focused) v[n++] = A[A_NET_WM_STATE_FOCUSED];
    setprop(c->win, A_NET_WM_STATE, XA_ATOM, v, n);
    long s[2] = { c->iconic ? IconicState : NormalState, None };
    setprop(c->win, AWM_STATE, A[AWM_STATE], s, 2);
    int b = inset_b(c); long e[4] = { b, b, inset_t(c), b };
    setprop(c->win, A_NET_FRAME_EXTENTS, XA_CARDINAL, e, 4); keep(c);
}
static void publish_lists(void) {
    int n = 0, i = 0; for (Client *c = stack; c; c = c->next) n += listed(c);
    long *v = calloc((size_t)n + 1, sizeof *v);
    if (!v) return;
    for (Client *c = stack; c; c = c->next) if (listed(c)) v[n - 1 - i++] = (long)c->win; /* bottom first */
    setprop(root, A_NET_CLIENT_LIST_STACKING, XA_WINDOW, v, n);
    unsigned long last = 0;
    for (i = 0; i < n; i++) {   /* oldest first */
        Client *b = NULL;
        for (Client *c = stack; c; c = c->next) if (listed(c) && c->serial > last && (!b || c->serial < b->serial)) b = c;
        if (!b) break;
        last = b->serial; v[i] = (long)b->win;
    }
    setprop(root, A_NET_CLIENT_LIST, XA_WINDOW, v, n);
    free(v);
}
static int layer(const Client *c) {
    if (c->type == T_DESKTOP) return 0;
    if (c->full && focused && (c == focused || focused->trans == c->win)) return 4;
    if (c->type == T_DOCK) return 3;
    if (c->trans) { Client *p = find(c->trans); if (p && p != c && p->full && c == focused) return 5; }
    return c->above ? 2 : 1;
}
static void restack(void) {
    int n = 0; for (Client *c = stack; c; c = c->next) n++;
    Window *w = calloc((size_t)n + 1, sizeof *w); int i = 0;
    if (!w) return;
    w[i++] = check;             /* stays above ours; menus made later stay above it */
    for (int l = 5; l >= 0; l--)
        for (Client *c = stack; c; c = c->next) if (layer(c) == l) w[i++] = managed(c) ? c->frame : c->win;
    XRestackWindows(d, w, i); free(w);
    publish_lists();
}
static void to_top(Client **head, Client *c, bool m) {
#define NX(p) (*(m ? &(p)->mru : &(p)->next))
    if (*head == c) return;
    for (Client *p = *head; p; p = NX(p)) if (NX(p) == c) { NX(p) = NX(c); NX(c) = *head; *head = c; return; }
#undef NX
}
static void raise_c(Client *c) {
    to_top(&stack, c, false);
    /* its dialogs stay in front of it */
    for (Client *t = mru; t; t = t->mru) if (t != c && t->trans == c->win) to_top(&stack, t, false);
    restack();
}

/* ---- geometry ---- */
static void tell_config(Client *c) {
    XConfigureEvent e = { .type = ConfigureNotify, .display = d, .event = c->win, .window = c->win,
        .x = c->g.x, .y = c->g.y, .width = c->g.w, .height = c->g.h, .above = None };
    XSendEvent(d, c->win, False, StructureNotifyMask, (XEvent *)&e);
}
static void apply(Client *c) {
    c->g.w = imax(1, c->g.w); c->g.h = imax(1, c->g.h);
    if (managed(c)) {
        Rect f = frame_rect(c);
        /* a window that only moves keeps its picture: nothing is laid out or drawn again */
        bool same = c->laid.w == f.w && c->laid.h == f.h && c->laid_t == inset_t(c) && c->laid_b == inset_b(c); c->laid = f; c->laid_t = inset_t(c); c->laid_b = inset_b(c);
        if (same) { XMoveWindow(d, c->frame, f.x, f.y); tell_config(c); return; }
        XMoveResizeWindow(d, c->frame, f.x, f.y, (unsigned)f.w, (unsigned)f.h);
        XMoveResizeWindow(d, c->win, inset_b(c), inset_t(c), (unsigned)c->g.w, (unsigned)c->g.h);
        tell_config(c); draw(c);
    } else XMoveResizeWindow(d, c->win, c->g.x, c->g.y, (unsigned)c->g.w, (unsigned)c->g.h);
}
static void fit(const Client *c, int *w, int *h) {
    *w = imax(*w, c->minw); *h = imax(*h, c->minh);
    if (c->maxw) *w = imin(*w, c->maxw);
    if (c->maxh) *h = imin(*h, c->maxh);
    if (c->incw > 1) *w = c->basew + (*w - c->basew) / c->incw * c->incw;
    if (c->inch > 1) *h = c->baseh + (*h - c->baseh) / c->inch * c->inch;
    *w = imax(*w, c->deco ? 60 : 1); *h = imax(*h, 1);
}
/* Size of a maximized, halved or fullscreen window from the screen it is on. */
static void lay(Client *c) {
    if (c->full) c->g = monitor_of(c);
    else if (c->max) {
        Rect w = workarea(monitor_of(c));
        if (c->max != M_FULL) { w = slot(w, c->max); w.x += 4; w.y += 4; w.w -= 8; w.h -= 8; }
        int b = inset_b(c), t = inset_t(c);
        c->g = (Rect){ w.x + b, w.y + t, w.w - 2 * b, w.h - t - b };
    }
    apply(c);
}
/* Tells krox-comp that the next jump is a wish, not a drag, so it may glide. */
static void glide(Client *c) { long one = 1; setprop(c->frame, A_KROX_GLIDE, XA_CARDINAL, &one, 1); }
static void set_max(Client *c, int m) {
    if (!managed(c) || c->max == m || (m && fixed_size(c)) || c->tiled) return;
    if (!c->max && !c->full) c->old = c->g;
    c->max = m;
    if (!m && !c->full) c->g = c->old;
    glide(c); lay(c); publish_state(c);
}
static void set_full(Client *c, bool on) {
    if (!managed(c) || c->full == on) return;
    if (on && !c->max) c->old = c->g;
    c->full = on;
    if (!on && !c->max) c->g = c->old;
    lay(c); publish_state(c); restack();
}
/* ---- tiling: the first window has the left part, the others share the right; the order is kept in each window ---- */
static bool tiles(const Client *c) { return seen(c) && c->type == T_NORMAL && !fixed_size(c) && !c->full && !c->skip; }
static Client *nth(int n) { Client *b = NULL; long last = 0; for (int i = 0; i <= n; i++) { b = NULL; for (Client *c = stack; c; c = c->next) if (tiles(c) && c->order > last && (!b || c->order < b->order)) b = c; if (!b) return NULL; last = b->order; } return b; }
static void untile(Client *c) { if (!c->tiled) return; c->tiled = false; c->g = c->old; glide(c); lay(c); publish_state(c); }
static void tile(void) {
    if (mode_ != TILE) return; int n = 0; while (nth(n)) n++; if (!n) return; enum { G = 8 };
    Rect w = workarea(monitor_of(nth(0))); w.x += G / 2; w.y += G / 2; w.w -= G; w.h -= G; int mw = n == 1 ? w.w : (int)(w.w * ratio), cols = n > 5 ? 2 : 1, rest = n - 1, rows = cols == 2 ? (rest + 1) / 2 : rest;
    for (int i = 0; i < n; i++) {
        Client *c = nth(i); Rect r; if (!i) r = (Rect){ w.x, w.y, mw, w.h };
        else { int q = i - 1, col = cols == 2 ? q % 2 : 0, row = cols == 2 ? q / 2 : q, cw = (w.w - mw) / cols, wide = cols == 2 && q == rest - 1 && rest % 2 ? 2 : 1; r = (Rect){ w.x + mw + col * cw, w.y + w.h * row / rows, cw * wide, w.h * (row + 1) / rows - w.h * row / rows }; }
        r.x += G / 2; r.y += G / 2; r.w -= G; r.h -= G; if (!c->tiled) { if (!c->max) c->old = c->g; c->max = M_NONE; c->tiled = true; }
        int b = inset_b(c), t = inset_t(c); Rect g = { r.x + b, r.y + t, r.w - 2 * b, r.h - t - b }; if (g.x != c->g.x || g.y != c->g.y || g.w != c->g.w || g.h != c->g.h) { c->g = g; glide(c); apply(c); publish_state(c); }
    }
}
/* the tile that lies in this direction */
static Client *beside(Client *f, int dx, int dy) {
    Client *b = NULL; long best = 0; for (Client *c = stack; c; c = c->next) { if (c == f || !tiles(c)) continue; long x = (c->g.x + c->g.w / 2) - (f->g.x + f->g.w / 2), y = (c->g.y + c->g.h / 2) - (f->g.y + f->g.h / 2), along = x * dx + y * dy, off = labs(x * dy) + labs(y * dx); if (along <= 10) continue; long s = along + 2 * off; if (!b || s < best) { b = c; best = s; } } return b;
}
static void swap_tiles(Client *a, Client *b) { if (!a || !b || a == b) return; long o = a->order; a->order = b->order; b->order = o; tile(); }
/* Keep the title bar where a hand can reach it. */
static void keep_reachable(Client *c) {
    if (c->full || c->max || c->tiled) return;
    Rect w = workarea(monitor_of(c)); Rect f = frame_rect(c);
    int nx = clamp(f.x, w.x - f.w + 80, w.x + w.w - 80);
    int ny = clamp(f.y, w.y, imax(w.y, w.y + w.h - TITLE));
    c->g.x += nx - f.x; c->g.y += ny - f.y;
}

/* What has to be the same after krox-wm was started again: kept with the window itself. */
static void keep(Client *c) { if (!managed(c)) return; Rect o = c->max || c->tiled || c->full ? c->old : c->g; long v[8] = { o.x, o.y, o.w, o.h, c->desk, c->max, c->iconic, c->order }; setprop(c->win, A_KROX_KEEP, XA_CARDINAL, v, 8); }

/* ---- focus ---- */
static void send_proto(Client *c, int a) {
    XEvent e; memset(&e, 0, sizeof e);
    e.xclient.type = ClientMessage; e.xclient.window = c->win; e.xclient.message_type = A[AWM_PROTOCOLS];
    e.xclient.format = 32; e.xclient.data.l[0] = (long)A[a]; e.xclient.data.l[1] = (long)now_t;
    if (a == A_NET_WM_PING) e.xclient.data.l[2] = (long)c->win;
    XSendEvent(d, c->win, False, NoEventMask, &e);
}
static void grab_buttons(Client *c, bool on) {
    unsigned mods[] = { 0, LockMask, numlock, numlock | LockMask };
    XUngrabButton(d, AnyButton, AnyModifier, c->win);
    if (!on) XGrabButton(d, AnyButton, AnyModifier, c->win, False, ButtonPressMask, GrabModeSync, GrabModeAsync, None, None);
    else for (int i = 0; i < 4; i++) for (unsigned b = 1; b <= 3; b += 2)
        XGrabButton(d, b, Mod1Mask | mods[i], c->win, False, ButtonPressMask, GrabModeSync, GrabModeAsync, None, None);
}
static void focus(Client *c) {
    if (c && !seen(c)) return;
    Client *old = focused; focused = c;
    if (old && old != c) { grab_buttons(old, false); draw(old); publish_state(old); }
    long w = c ? (long)c->win : None;
    if (c) {
        c->urgent = false;
        to_top(&mru, c, true); grab_buttons(c, true);
        if (c->input) XSetInputFocus(d, c->win, RevertToPointerRoot, CurrentTime);
        if (c->takefocus) send_proto(c, AWM_TAKE_FOCUS);
        draw(c); publish_state(c);
    } else XSetInputFocus(d, check, RevertToPointerRoot, CurrentTime);
    setprop(root, A_NET_ACTIVE_WINDOW, XA_WINDOW, &w, 1);
    if ((old && old->full) || (c && c->full)) restack();
}
static void focus_next(void) {
    for (Client *c = mru; c; c = c->mru) if (seen(c)) { focus(c); return; }
    focus(NULL);
}
static void set_iconic(Client *c, bool on) {
    if (!managed(c) || c->iconic == on) return;
    c->iconic = on;
    unsigned long ni; long *ig = (long *)prop(c->win, A[A_NET_WM_ICON_GEOMETRY], XA_CARDINAL, 32, &ni);
    if (ig && ni == 4) setprop(c->frame, A_KROX_ICONIFY, XA_CARDINAL, ig, 4); /* where it shrinks to and grows from */
    if (ig) XFree(ig);
    if (on) XUnmapWindow(d, c->frame); else if (!c->away) XMapWindow(d, c->frame);
    for (Client *t = stack; t; t = t->next) if (t != c && t->trans == c->win) set_iconic(t, on);
    publish_state(c);
    if (on && focused == c) { focused = NULL; grab_buttons(c, false); focus_next(); }
    if (!on) lay(c);
    keep(c); tile();
}
/* Four desktops. The frames of the one left behind slide out on one side, the others come in from the other. */
static void put_away(Client *c, bool on, int dir) { if (c->away == on) return; c->away = on; if (c->iconic) return; long v = dir; if (dir) setprop(c->frame, A_KROX_SLIDE, XA_CARDINAL, &v, 1); if (on) XUnmapWindow(d, c->frame); else XMapWindow(d, c->frame); }
static void go_desk(int n) {
    if (n < 0 || n >= NDESK || n == desk_) return; int dir = n > desk_ ? 1 : -1; if (focused) { grab_buttons(focused, false); Client *o = focused; focused = NULL; draw(o); } desk_ = n; long v = n; setprop(root, A_NET_CURRENT_DESKTOP, XA_CARDINAL, &v, 1);
    for (Client *c = stack; c; c = c->next) if (managed(c)) put_away(c, c->desk != n && c->desk >= 0, c->desk == n || c->desk < 0 ? dir : -dir); tile(); focus_next();
}
static void to_desk(Client *c, int n) { if (!c || n < 0 || n >= NDESK || c->desk == n) return; if (c->tiled) untile(c); c->desk = n; long v = n; setprop(c->win, A_NET_WM_DESKTOP, XA_CARDINAL, &v, 1); for (Client *t = stack; t; t = t->next) if (t != c && t->trans == c->win) to_desk(t, n); bool was = focused == c; if (was) { focused = NULL; grab_buttons(c, false); } put_away(c, n != desk_, n > desk_ ? 1 : -1); keep(c); tile(); if (was) focus_next(); }
static void set_mode(int m) {
    if (m < 0 || m > ZEN || m == mode_) return; int was = mode_; mode_ = m; long v = m; setprop(root, A_KROX_MODE, XA_CARDINAL, &v, 1);
    if (was == TILE) for (Client *c = stack; c; c = c->next) if (c->tiled) untile(c);
    if (was == ZEN) for (Client *c = stack; c; c = c->next) if (c->zen) { c->zen = false; c->max = M_NONE; c->g = c->old; glide(c); lay(c); publish_state(c); }
    if (m == ZEN && focused && focused->type == T_NORMAL && !focused->full && !fixed_size(focused)) { Client *c = focused; if (!c->max) c->old = c->g; c->zen = true; c->max = M_FULL; glide(c); lay(c); raise_c(c); publish_state(c); }      /* the bar and the dock leave by themselves; then it is laid out once more */
    tile();
}
static void activate(Client *c) {
    if (!managed(c)) return;
    if (c->away) go_desk(c->desk);
    showing = false;
    set_iconic(c, false); raise_c(c);
    /* a window with an open dialog hands the keyboard to the dialog */
    for (Client *t = stack; t; t = t->next) if (t->trans == c->win && t != c && t->type == T_DIALOG && !t->iconic) { focus(t); return; }
    focus(c);
}
static void ask_close(Client *c) {
    if (c->iced) { ice(c, false); c->iced = false; draw(c); }      /* only an app that runs can ask about unsaved work */
    if (c->hung || !c->candelete) { XKillClient(d, c->win); return; }
    if (c->canping && !c->pinged) { c->pinged = ms(); send_proto(c, A_NET_WM_PING); }
    send_proto(c, AWM_DELETE_WINDOW);
}

/* ---- taking and leaving windows ---- */
static void place(Client *c, const XSizeHints *h) {
    bool given = (h->flags & (USPosition | PPosition)) && (c->g.x || c->g.y || (h->flags & USPosition));
    if (given) {
        if (!((h->flags & PWinGravity) && h->win_gravity == StaticGravity)) { c->g.x += inset_b(c); c->g.y += inset_t(c); }
    } else {
        Client *p = c->trans ? find(c->trans) : NULL;
        Rect m = workarea(p ? monitor_of(p) : focused ? monitor_of(focused) : monitor_at(0, 0));
        Rect a = p ? p->g : m;
        c->g.x = a.x + (a.w - c->g.w) / 2; c->g.y = a.y + (a.h - c->g.h) / 2;
        if (!p) for (Client *o = stack; o; o = o->next)
            if (o != c && managed(o) && abs(o->g.x - c->g.x) < 12 && abs(o->g.y - c->g.y) < 12) { c->g.x += 28; c->g.y += 28; o = stack; if (c->g.y > m.y + m.h - 120) break; }
    }
    if (c->deco) {              /* no bigger than the screen */
        Rect m = workarea(monitor_of(c));
        c->g.w = imax(c->minw, imin(c->g.w, m.w - 2 * inset_b(c)));
        c->g.h = imax(c->minh, imin(c->g.h, m.h - inset_t(c) - inset_b(c)));
        Rect f = frame_rect(c);
        if (f.x + f.w > m.x + m.w) c->g.x -= f.x + f.w - m.x - m.w;
        if (f.y + f.h > m.y + m.h) c->g.y -= f.y + f.h - m.y - m.h;
        keep_reachable(c);
    }
}
static void manage(Window w, bool existing) {
    XWindowAttributes at;
    if (find(w) || !XGetWindowAttributes(d, w, &at) || at.override_redirect) return;
    if (existing && at.map_state != IsViewable) {
        unsigned long n; long *v = (long *)prop(w, A[AWM_STATE], A[AWM_STATE], 32, &n);
        bool icon = v && v[0] == IconicState; if (v) XFree(v);
        if (!icon) return;
    }
    Client *c = calloc(1, sizeof *c);
    if (!c) return;
    c->win = w; c->serial = ++serial; c->g = c->old = (Rect){ at.x, at.y, at.width, at.height };
    c->type = read_type(w);
    if (!XGetTransientForHint(d, w, &c->trans) || c->trans == w || c->trans == root) c->trans = None;
    XSizeHints h; read_size(c, &h); read_title(c); read_hints(c); read_protocols(c); read_motif(c); { unsigned long n; long *v = (long *)prop(w, A[A_NET_WM_PID], XA_CARDINAL, 32, &n); if (v && n && v[0] > 1) c->pid = (int)v[0]; if (v) XFree(v); } { BoxInfo bi = box_info(c->pid); c->iced = bi.frozen; c->ghost = bi.ghost; } c->desk = desk_; c->order = (long)serial;
    { Client *t = c->trans ? find(c->trans) : NULL; if (t) c->desk = t->desk; }
    unsigned long nk; long *kp = existing ? (long *)prop(w, A[A_KROX_KEEP], XA_CARDINAL, 32, &nk) : NULL; if (kp && nk < 8) { XFree(kp); kp = NULL; }
    c->next = stack; stack = c;
    if (c->type == T_DOCK || c->type == T_DESKTOP) {
        read_strut(c);
        XSelectInput(d, w, PropertyChangeMask | StructureNotifyMask);
        XMapWindow(d, w); restack(); publish_workarea();
        for (Client *o = stack; o; o = o->next) if (managed(o) && o->max) lay(o);
        return;
    }
    c->mru = mru; mru = c;
    c->skip = has_atom(w, A[A_NET_WM_STATE], A[A_NET_WM_STATE_SKIP_TASKBAR]) || c->type == T_PLAIN;
    c->above = has_atom(w, A[A_NET_WM_STATE], A[A_NET_WM_STATE_ABOVE]);
    bool full = has_atom(w, A[A_NET_WM_STATE], A[A_NET_WM_STATE_FULLSCREEN]);
    bool max = has_atom(w, A[A_NET_WM_STATE], A[A_NET_WM_STATE_MAXIMIZED_VERT]);
    if (kp) { c->g = c->old = (Rect){ (int)kp[0], (int)kp[1], (int)kp[2], (int)kp[3] }; c->desk = clamp((int)kp[4], 0, NDESK - 1); c->order = kp[7]; c->away = c->desk != desk_; if ((unsigned long)c->order > serial) serial = (unsigned long)c->order; }
    if (!existing) place(c, &h); else keep_reachable(c);
    Rect f = frame_rect(c);
    XSetWindowAttributes a = { .background_pixel = ui_look.t->panel, .border_pixel = 0, .bit_gravity = NorthWestGravity,
        .event_mask = SubstructureRedirectMask | SubstructureNotifyMask | ButtonPressMask | ButtonReleaseMask |
                      PointerMotionMask | LeaveWindowMask | ExposureMask };
    c->frame = XCreateWindow(d, root, f.x, f.y, (unsigned)f.w, (unsigned)f.h, 0, CopyFromParent, InputOutput, CopyFromParent,
                             CWBackPixel | CWBorderPixel | CWBitGravity | CWEventMask, &a);
    XSelectInput(d, w, PropertyChangeMask | FocusChangeMask);
    XSetWindowBorderWidth(d, w, 0);
    XAddToSaveSet(d, w);
    XReparentWindow(d, w, c->frame, inset_b(c), inset_t(c));
    XRRSelectInput(d, w, 0);
    grab_buttons(c, false);
    long dk = c->desk; setprop(w, A_NET_WM_DESKTOP, XA_CARDINAL, &dk, 1);
    c->max = max && !fixed_size(c) ? M_FULL : M_NONE; c->full = full; bool ki = false; if (kp) { c->max = fixed_size(c) ? M_NONE : (int)kp[5]; ki = kp[6]; XFree(kp); }
    lay(c); XMapWindow(d, w);
    XWMHints *wh = XGetWMHints(d, w);
    bool startmin = wh && (wh->flags & StateHint) && wh->initial_state == IconicState && !existing; startmin |= ki;
    if (wh) XFree(wh);
    if (startmin) { c->iconic = true; publish_state(c); restack(); }
    else { if (!c->away) XMapWindow(d, c->frame); publish_state(c); raise_c(c); tile(); if (!c->away && (c->type != T_PLAIN || c->full)) focus(c); }
}
static void unmanage(Client *c, bool gone) {
    bool dock = !managed(c);
    if (drag.c == c) { drag.c = NULL; XUngrabPointer(d, CurrentTime); }
    if (tab_sel == c) tab_sel = NULL;
    for (Client **p = &stack; *p; p = &(*p)->next) if (*p == c) { *p = c->next; break; }
    for (Client **p = &mru; *p; p = &(*p)->mru) if (*p == c) { *p = c->mru; break; }
    for (Client *o = stack; o; o = o->next) if (o->trans == c->win) o->trans = None;
    if (!dock) {
        if (!gone) {
            XUngrabButton(d, AnyButton, AnyModifier, c->win);
            XReparentWindow(d, c->win, root, c->g.x, c->g.y);
            XRemoveFromSaveSet(d, c->win);
            XDeleteProperty(d, c->win, A[AWM_STATE]); XDeleteProperty(d, c->win, A[A_NET_WM_STATE]);
        }
        XDestroyWindow(d, c->frame);
    }
    bool was = focused == c; if (was) focused = NULL;
    free(c); publish_lists();
    if (dock) { publish_workarea(); for (Client *o = stack; o; o = o->next) if (managed(o) && o->max) lay(o); }
    if (was) focus_next();
    tile();
}

/* ---- mouse ---- */
static int hit(Client *c, int x, int y, int *edge) {
    Rect f = frame_rect(c); int b = inset_b(c);
    *edge = 0;
    if (!inset_t(c)) return H_NONE;
    if (y >= 0 && y < TITLE) {
        int i = (f.w - 5 - x) / BTN, kinds[4], n = 0;
        kinds[n++] = H_CLOSE; if (!fixed_size(c)) kinds[n++] = H_MAX; if (c->type != T_DIALOG) kinds[n++] = H_MIN; if (can_ice(c)) kinds[n++] = H_ICE;
        if (x < f.w - 4 && i >= 0 && i < n && !(b && y < 3)) return kinds[i];
    }
    if (b && !fixed_size(c) && !c->tiled) {
        if (x < b) *edge |= ED_L;
        if (x >= f.w - b) *edge |= ED_R;
        if (y < b) *edge |= ED_T;
        if (y >= f.h - b) *edge |= ED_B;
        if (*edge) {            /* corners are wider than the border */
            if (*edge & (ED_T | ED_B)) { if (x < 20) *edge |= ED_L; if (x >= f.w - 20) *edge |= ED_R; }
            if (*edge & (ED_L | ED_R)) { if (y < 20) *edge |= ED_T; if (y >= f.h - 20) *edge |= ED_B; }
            return H_SIZE;
        }
    }
    return y < inset_t(c) ? H_TITLE : H_NONE;
}
static Cursor cursor_for(int e) {
    static Cursor cur[16]; static const unsigned sh_[16] = { [0] = XC_left_ptr, [ED_L] = XC_left_side, [ED_R] = XC_right_side,
        [ED_T] = XC_top_side, [ED_B] = XC_bottom_side, [ED_L | ED_T] = XC_top_left_corner, [ED_R | ED_T] = XC_top_right_corner,
        [ED_L | ED_B] = XC_bottom_left_corner, [ED_R | ED_B] = XC_bottom_right_corner };
    e &= 15; if (!cur[e]) cur[e] = XCreateFontCursor(d, sh_[e]);
    return cur[e];
}
static void start_drag(Client *c, int mode, int edge, int rx, int ry) {
    if (c->full || c->zen || (mode == H_SIZE && (fixed_size(c) || c->tiled))) return;
    if (XGrabPointer(d, root, False, ButtonReleaseMask | PointerMotionMask, GrabModeAsync, GrabModeAsync, None,
                     cursor_for(edge), CurrentTime) != GrabSuccess) return;
    drag.c = c; drag.mode = mode; drag.edge = edge; drag.px = rx; drag.py = ry; drag.g = c->g; drag.moved = drag.want = false;
}
static void do_drag(int x, int y) {
    Client *c = drag.c; int dx = x - drag.px, dy = y - drag.py;
    if (!drag.moved && abs(dx) < 4 && abs(dy) < 4) return;
    if (!drag.moved && c->max && drag.mode == H_TITLE) { /* pull it off: keep it under the hand */
        double at = (double)(x - c->g.x) / c->g.w; Rect o = c->old;
        c->max = M_NONE;
        c->g = (Rect){ x - (int)(o.w * at), y - inset_t(c) + TITLE / 2 + inset_t(c), o.w, o.h };
        c->g.y = y + TITLE / 2; publish_state(c);
        drag.g = c->g; drag.px = x; drag.py = y; dx = dy = 0;
    }
    drag.moved = true;
    if (drag.mode == H_TITLE) {
        c->g.x = drag.g.x + dx; c->g.y = drag.g.y + dy; if (!c->tiled) keep_reachable(c); apply(c); if (c->tiled || fixed_size(c)) return;
        /* held at an edge: the half, in a corner the quarter, at the top the whole */
        Rect m = monitor_at(x, y); int cx = m.w / 6, cy = m.h / 5; bool l = x <= m.x + 1, r = x >= m.x + m.w - 2, t = y <= m.y + 1, bo = y >= m.y + m.h - 2;
        snap_show((l || t) && x < m.x + cx && y < m.y + cy && (l || t) && (l ? 1 : x < m.x + 40) ? M_TL : (r || t) && x >= m.x + m.w - cx && y < m.y + cy && (r ? 1 : x >= m.x + m.w - 40) ? M_TR : (l || bo) && x < m.x + (l ? cx : 40) && y >= m.y + m.h - cy ? M_BL : (r || bo) && x >= m.x + m.w - (r ? cx : 40) && y >= m.y + m.h - cy ? M_BR : t ? M_FULL : l ? M_LEFT : r ? M_RIGHT : M_NONE, workarea(m)); return;
    }
    if (c->max) { c->max = M_NONE; publish_state(c); }
    int w = drag.g.w + (drag.edge & ED_R ? dx : drag.edge & ED_L ? -dx : 0);
    int h = drag.g.h + (drag.edge & ED_B ? dy : drag.edge & ED_T ? -dy : 0);
    fit(c, &w, &h);
    c->g.x = drag.edge & ED_L ? drag.g.x + drag.g.w - w : drag.g.x;
    c->g.y = drag.edge & ED_T ? drag.g.y + drag.g.h - h : drag.g.y;
    c->g.w = w; c->g.h = h; apply(c);
}
static void drag_now(void) { drag.want = false; drag.t = ms(); do_drag(drag.x, drag.y); }
static void end_drag(int x, int y) {
    if (drag.c && drag.want) { drag.x = x; drag.y = y; drag_now(); }
    Client *c = drag.c; bool moved = drag.moved; int want = snap_to; Rect m = monitor_at(x, y); snap_show(M_NONE, m); drag.c = NULL;
    XUngrabPointer(d, CurrentTime);
    if (!c || !moved || drag.mode != H_TITLE) { if (c) keep(c); return; }
    if (c->tiled) { Client *o = NULL; for (Client *q = stack; q; q = q->next) if (q != c && tiles(q)) { Rect f = frame_rect(q); if (x >= f.x && x < f.x + f.w && y >= f.y && y < f.y + f.h) { o = q; break; } } if (o) { long z = o->order; o->order = c->order; c->order = z; } tile(); return; }
    if (want) { c->old = drag.g; c->g.x = clamp(x, m.x, m.x + m.w - 1) - c->g.w / 2; c->max = want; glide(c); lay(c); publish_state(c); } else keep(c);
}

static void on_button(XButtonEvent *e) {
    static Time last; static Window lastw;
    Client *c = find(e->window); super_alone = false;
    if (!c || !managed(c)) { XAllowEvents(d, ReplayPointer, e->time); return; }
    if (e->window == c->win) {
        if (c != focused) { raise_c(c); activate(c); } else raise_c(c);
        if ((e->state & Mod1Mask) && (e->button == 1 || e->button == 3)) {
            XAllowEvents(d, AsyncPointer, e->time);
            int ed = (e->x > c->g.w / 2 ? ED_R : ED_L) | (e->y > c->g.h / 2 ? ED_B : ED_T);
            start_drag(c, e->button == 1 ? H_TITLE : H_SIZE, e->button == 1 ? 0 : ed, e->x_root, e->y_root);
        } else XAllowEvents(d, ReplayPointer, e->time);
        return;
    }
    if (e->button > 3) return;
    int edge, h = hit(c, e->x, e->y, &edge);
    if (h != H_CLOSE && h != H_ICE) activate(c);
    if (e->button != 1) return;
    if (h == H_TITLE) {
        if (last && e->time - last < 350 && lastw == c->frame) { last = 0; set_max(c, c->max ? M_NONE : M_FULL); return; }
        last = e->time; lastw = c->frame;
        start_drag(c, H_TITLE, 0, e->x_root, e->y_root);
    } else if (h == H_SIZE) start_drag(c, H_SIZE, edge, e->x_root, e->y_root);
}
static void on_release(XButtonEvent *e) {
    if (drag.c) { end_drag(e->x_root, e->y_root); return; }
    Client *c = find(e->window);
    if (!c || !managed(c) || e->window != c->frame || e->button != 1) return;
    int edge;
    switch (hit(c, e->x, e->y, &edge)) {    /* on release, so sliding off cancels */
    case H_CLOSE: ask_close(c); break;
    case H_MAX: set_max(c, c->max ? M_NONE : M_FULL); break;
    case H_MIN: set_iconic(c, true); break;
    case H_ICE: ice(c, !c->iced); break;
    default: break;
    }
}
static void on_motion(XMotionEvent *e) {
    if (drag.c) { XEvent n; while (XCheckTypedEvent(d, MotionNotify, &n)) *e = n.xmotion; drag.x = e->x_root; drag.y = e->y_root; drag.want = true; return; }
    Client *c = find(e->window); int edge;
    if (!c || e->window != c->frame) return;
    int h = hit(c, e->x, e->y, &edge);
    XDefineCursor(d, c->frame, cursor_for(edge));
    if (h == H_TITLE || h == H_SIZE) h = H_NONE;
    if (h != c->hover) { c->hover = h; draw(c); }
}

/* ---- keyboard ---- */
/* A wish for krox-shell: 1 palette, 2 numbers in the corner, 3 control centre. */
static void do_(long what, long arg) { XEvent m; memset(&m, 0, sizeof m); m.xclient.type = ClientMessage; m.xclient.window = root; m.xclient.message_type = A[A_KROX_DO]; m.xclient.format = 32; m.xclient.data.l[0] = what; m.xclient.data.l[1] = arg; XSendEvent(d, root, False, StructureNotifyMask, &m); XUngrabKeyboard(d, CurrentTime); }
static void grab_keys(void) {
    XUngrabKey(d, AnyKey, AnyModifier, root);
    static const struct { KeySym k; unsigned m; } keys[] = {
        { XK_Super_L, 0 }, { XK_Super_R, 0 }, { XK_Tab, Mod1Mask }, { XK_Tab, Mod1Mask | ShiftMask }, { XK_F4, Mod1Mask },
        { XF86XK_AudioRaiseVolume, 0 }, { XF86XK_AudioLowerVolume, 0 }, { XF86XK_AudioMute, 0 }, { XF86XK_AudioMicMute, 0 }, { XF86XK_MonBrightnessUp, 0 }, { XF86XK_MonBrightnessDown, 0 }, 
        { XK_t, ControlMask | Mod1Mask }, { XK_Escape, ControlMask | ShiftMask }, { XK_Print, 0 }, { XK_space, Mod1Mask }, { XK_Left, ControlMask | Mod1Mask }, { XK_Right, ControlMask | Mod1Mask }, { XK_Left, ControlMask | Mod1Mask | ShiftMask }, { XK_Right, ControlMask | Mod1Mask | ShiftMask } };
    unsigned mods[] = { 0, LockMask, numlock, numlock | LockMask };
    for (size_t i = 0; i < sizeof keys / sizeof *keys; i++) {
        KeyCode k = XKeysymToKeycode(d, keys[i].k);
        if (k) for (int j = 0; j < 4; j++) XGrabKey(d, k, keys[i].m | mods[j], root, True, GrabModeAsync, GrabModeAsync);
    }
}
static void find_numlock(void) {
    XModifierKeymap *m = XGetModifierMapping(d); KeyCode nl = XKeysymToKeycode(d, XK_Num_Lock); numlock = 0;
    if (m) { for (int i = 0; i < 8 * m->max_keypermod; i++) if (nl && m->modifiermap[i] == nl) numlock = 1u << (i / m->max_keypermod); XFreeModifiermap(m); }
}
static void show_desktop(void) {
    if (!showing) { for (Client *c = stack; c; c = c->next) if (managed(c) && !c->away) set_iconic(c, true); showing = true; }
    else { for (Client *c = stack; c; c = c->next) if (managed(c) && !c->away) set_iconic(c, false); showing = false; focus_next(); }
}
static void tab_step(bool back) {
    if (!tab_sel) {
        if (XGrabKeyboard(d, root, True, GrabModeAsync, GrabModeAsync, CurrentTime) != GrabSuccess) return;
        tab_sel = focused ? focused : mru;
    }
    if (!tab_sel) { XUngrabKeyboard(d, CurrentTime); return; }
    Client *first = NULL, *prev = NULL, *last = NULL, *next = NULL; bool seen = false;
    for (Client *c = mru; c; c = c->mru) {
        if (!listed(c) || c->skip || c->away) continue;
        if (!first) first = c;
        if (c == tab_sel) { seen = true; prev = last; }
        else if (seen && !next) next = c;
        last = c;
    }
    tab_sel = back ? (prev ? prev : last) : (next ? next : first);
    if (tab_sel) draw_osd(); else XUngrabKeyboard(d, CurrentTime);
}
static void on_key(XKeyEvent *e) {
    KeySym k = XkbKeycodeToKeysym(d, (KeyCode)e->keycode, 0, 0);
    unsigned m = e->state & (ShiftMask | ControlMask | Mod1Mask | Mod4Mask);
    if (k == XK_Super_L || k == XK_Super_R) { super_alone = true; return; }
    super_alone = false;
    if (k == XK_Tab && (m & Mod1Mask)) { tab_step(m & ShiftMask); return; }
    if (k == XK_Escape && tab_sel) { tab_sel = NULL; XUnmapWindow(d, osd); XUngrabKeyboard(d, CurrentTime); return; }
    if (k == XK_F4 && (m & Mod1Mask)) { if (focused) ask_close(focused); return; }
    if (k == XK_Escape && (m & ControlMask)) { spawn("exec krox-tasks"); return; }
    if (k == XK_t && (m & ControlMask)) { spawn("exec krox-term"); return; }
    switch (k) { /* the keys of a laptop */
    case XF86XK_AudioRaiseVolume: spawn("exec krox-key vol +5"); return; case XF86XK_AudioLowerVolume: spawn("exec krox-key vol -5"); return; case XF86XK_AudioMute: spawn("exec krox-key vol mute"); return; case XF86XK_AudioMicMute: spawn("exec krox-key vol mic"); return;
    case XF86XK_MonBrightnessUp: spawn("exec krox-key bright +10"); return; case XF86XK_MonBrightnessDown: spawn("exec krox-key bright -10"); return; default: break; }
    if (k == XK_Print) { spawn("exec krox-shot"); return; }
    if (k == XK_space && (m & Mod1Mask)) { do_(1, 0); return; }
    if ((m & ControlMask) && (m & Mod1Mask) && (k == XK_Left || k == XK_Right)) { int n = desk_ + (k == XK_Right ? 1 : -1); if (m & ShiftMask) to_desk(focused, n); go_desk(n); return; }
    if (!(m & Mod4Mask)) return;
    if (mode_ == TILE && focused && (k == XK_Left || k == XK_Right || k == XK_Up || k == XK_Down)) { Client *o = beside(focused, k == XK_Right ? 1 : k == XK_Left ? -1 : 0, k == XK_Down ? 1 : k == XK_Up ? -1 : 0); if (o && m & ShiftMask) swap_tiles(focused, o); else if (o) activate(o); return; }
    switch (k) {
    case XK_k: do_(1, 0); break;
    case XK_h: do_(2, 0); break;
    case XK_a: do_(3, 0); break;
    case XK_m: set_mode((mode_ + 1) % 3); break;
    case XK_minus: case XK_plus: case XK_equal: case XK_asterisk: ratio = fmin(.8, fmax(.2, ratio + (k == XK_minus ? -.05 : .05))); tile(); break;
    case XK_1: case XK_2: case XK_3: case XK_4: if (m & ShiftMask) to_desk(focused, (int)(k - XK_1)); else go_desk((int)(k - XK_1)); break;
    case XK_e: spawn("exec krox-files"); break;
    case XK_t: spawn("exec krox-term"); break;
    case XK_Tab: tab_step(m & ShiftMask); break;
    case XK_i: spawn("exec krox-settings"); break;
    case XK_d: show_desktop(); break;
    case XK_space: { XkbStateRec s; if (XkbGetState(d, XkbUseCoreKbd, &s) == Success) XkbLockGroup(d, XkbUseCoreKbd, s.locked_group ? 0 : 1); break; }
    case XK_Escape: if (focused) XKillClient(d, focused->win); break;
    case XK_Up: if (focused) set_max(focused, focused->max == M_LEFT ? M_TL : focused->max == M_RIGHT ? M_TR : M_FULL); break;
    case XK_Down: if (focused) { if (focused->max == M_LEFT || focused->max == M_RIGHT) set_max(focused, focused->max == M_LEFT ? M_BL : M_BR); else if (focused->max) set_max(focused, M_NONE); else set_iconic(focused, true); } break;
    case XK_Left: if (focused) set_max(focused, focused->max == M_LEFT ? M_NONE : M_LEFT); break;
    case XK_Right: if (focused) set_max(focused, focused->max == M_RIGHT ? M_NONE : M_RIGHT); break;
    default: break;
    }
}
static void on_keyup(XKeyEvent *e) {
    KeySym k = XkbKeycodeToKeysym(d, (KeyCode)e->keycode, 0, 0);
    if ((k == XK_Super_L || k == XK_Super_R) && super_alone) {
        super_alone = false; XUngrabKeyboard(d, CurrentTime);
        XEvent m; memset(&m, 0, sizeof m);
        m.xclient.type = ClientMessage; m.xclient.window = root; m.xclient.message_type = A[A_KROX_LAUNCHER]; m.xclient.format = 32;
        XSendEvent(d, root, False, StructureNotifyMask, &m);
    }
    if ((k == XK_Alt_L || k == XK_Alt_R || k == XK_Meta_L || k == XK_Super_L || k == XK_Super_R) && tab_sel) {
        Client *c = tab_sel; tab_sel = NULL; XUnmapWindow(d, osd); XUngrabKeyboard(d, CurrentTime); activate(c);
    }
}

/* ---- requests ---- */
static void on_configure(XConfigureRequestEvent *e) {
    Client *c = find(e->window);
    if (!c || !managed(c) || c->win != e->window) {
        XWindowChanges w = { e->x, e->y, e->width, e->height, e->border_width, e->above, e->detail };
        XConfigureWindow(d, e->window, (unsigned)e->value_mask, &w);
        if (c) { if (e->value_mask & CWX) c->g.x = e->x;
                 if (e->value_mask & CWY) c->g.y = e->y;
                 if (e->value_mask & CWWidth) c->g.w = e->width;
                 if (e->value_mask & CWHeight) c->g.h = e->height; }
        return;
    }
    if (c->full || c->max || c->tiled || drag.c == c) { tell_config(c); return; }
    XSizeHints h; read_size(c, &h);
    bool stat = (h.flags & PWinGravity) && h.win_gravity == StaticGravity;
    if (e->value_mask & CWX) c->g.x = e->x + (stat ? 0 : inset_b(c));
    if (e->value_mask & CWY) c->g.y = e->y + (stat ? 0 : inset_t(c));
    if (e->value_mask & CWWidth) c->g.w = e->width;
    if (e->value_mask & CWHeight) c->g.h = e->height;
    if (c->deco) keep_reachable(c);
    apply(c);
}
static bool want(long act, bool cur) { return act == 1 ? true : act == 0 ? false : !cur; }
static void on_message(XClientMessageEvent *e) {
    if (e->format != 32) return;
    if (e->message_type == A[AWM_PROTOCOLS] && (Atom)e->data.l[0] == A[A_NET_WM_PING]) {
        Client *c = find((Window)e->data.l[2]); if (c) { c->pinged = 0; if (c->hung) { c->hung = false; draw(c); } }
        return;
    }
    if (e->message_type == A[A_NET_SHOWING_DESKTOP]) { if ((e->data.l[0] != 0) != showing) show_desktop(); return; }
    if (e->message_type == A[A_NET_REQUEST_FRAME_EXTENTS]) {
        long v[4] = { BORDER, BORDER, TITLE, BORDER }; setprop(e->window, A_NET_FRAME_EXTENTS, XA_CARDINAL, v, 4); return;
    }
    if (e->message_type == A[A_KROX_DO]) { if (e->data.l[0] == 4) set_mode((mode_ + 1) % 3); else if (e->data.l[0] == 5) set_mode((int)e->data.l[1]); return; }
    if (e->message_type == A[A_NET_CURRENT_DESKTOP]) { go_desk((int)e->data.l[0]); return; }
    Client *c = find(e->window);
    if (!c || !managed(c)) return;
    if (e->message_type == A[A_NET_WM_DESKTOP]) { to_desk(c, (int)e->data.l[0]); return; }
    if (e->message_type == A[A_NET_ACTIVE_WINDOW]) activate(c);
    else if (e->message_type == A[A_NET_CLOSE_WINDOW]) ask_close(c);
    else if (e->message_type == A[AWM_CHANGE_STATE]) { if (e->data.l[0] == IconicState) set_iconic(c, true); }
    else if (e->message_type == A[A_NET_WM_MOVERESIZE]) {
        static const int ed[8] = { ED_T | ED_L, ED_T, ED_T | ED_R, ED_R, ED_B | ED_R, ED_B, ED_B | ED_L, ED_L };
        long dir = e->data.l[2]; int x = (int)e->data.l[0], y = (int)e->data.l[1];
        if (dir >= 0 && dir < 8) start_drag(c, H_SIZE, ed[dir], x, y);
        else if (dir == 8) start_drag(c, H_TITLE, 0, x, y);
        else if (dir == 11 && drag.c == c) end_drag(drag.px, drag.py);
    } else if (e->message_type == A[A_NET_WM_STATE]) {
        bool domax = false;
        for (int i = 1; i <= 2; i++) {
            Atom a = (Atom)e->data.l[i]; long act = e->data.l[0];
            if (!a) continue;
            if (a == A[A_NET_WM_STATE_FULLSCREEN]) set_full(c, want(act, c->full));
            else if (a == A[A_NET_WM_STATE_MAXIMIZED_VERT] || a == A[A_NET_WM_STATE_MAXIMIZED_HORZ]) domax = true;
            else if (a == A[A_NET_WM_STATE_ABOVE]) { c->above = want(act, c->above); publish_state(c); restack(); }
            else if (a == A[A_NET_WM_STATE_SKIP_TASKBAR]) { c->skip = want(act, c->skip); publish_state(c); }
            else if (a == A[A_NET_WM_STATE_DEMANDS_ATTENTION]) { c->urgent = want(act, c->urgent) && c != focused; publish_state(c); }
        }
        if (domax) set_max(c, want(e->data.l[0], c->max == M_FULL) ? M_FULL : M_NONE);
    }
}
static void on_property(XPropertyEvent *e) {
    Client *c = find(e->window);
    if (e->window == root && e->atom == A[A_KROX_LOOK]) { ui_load(); for (Client *o = stack; o; o = o->next) draw(o); return; }
    if (e->window == root && e->atom == A[A_KROX_BOX]) { for (Client *o = stack; o; o = o->next) if (managed(o) && o->pid) { BoxInfo f = box_info(o->pid); if (f.frozen != o->iced || f.ghost != o->ghost) { o->iced = f.frozen; o->ghost = f.ghost; o->pinged = 0; draw(o); } } return; }
    if (!c || c->win != e->window) return;
    if (!managed(c)) {
        if (e->atom == A[A_NET_WM_STRUT_PARTIAL] || e->atom == A[A_NET_WM_STRUT]) {
            read_strut(c); publish_workarea(); for (Client *o = stack; o; o = o->next) if (managed(o) && o->max) lay(o); tile();
        }
        return;
    }
    if (e->atom == XA_WM_NAME || e->atom == A[A_NET_WM_NAME]) { read_title(c); draw(c); }
    else if (e->atom == XA_WM_HINTS) { read_hints(c); if (c == focused) c->urgent = false; publish_state(c); }
    else if (e->atom == XA_WM_NORMAL_HINTS) { read_size(c, NULL); draw(c); }
    else if (e->atom == A[AWM_PROTOCOLS]) read_protocols(c);
    else if (e->atom == XA_WM_TRANSIENT_FOR) { if (!XGetTransientForHint(d, c->win, &c->trans) || c->trans == c->win || c->trans == root) c->trans = None; }
    else if (e->atom == A[A_MOTIF_WM_HINTS]) { bool was = c->deco; read_motif(c); if (was != c->deco) { lay(c); publish_state(c); } }
}
static void screen_changed(void) {
    for (Client *c = stack; c; c = c->next) {
        if (!managed(c)) continue;
        if (c->max || c->full) lay(c); else { keep_reachable(c); apply(c); }
    }
    publish_workarea(); tile();
}

static void handle(XEvent *e) {
    Client *c;
    switch (e->type) {
    case MapRequest:
        c = find(e->xmaprequest.window);
        if (!c) manage(e->xmaprequest.window, false); else if (managed(c)) activate(c); else XMapWindow(d, c->win);
        break;
    case ConfigureRequest: on_configure(&e->xconfigurerequest); break;
    case UnmapNotify:
        c = find(e->xunmap.window);
        if (c && c->win == e->xunmap.window && (!managed(c) || e->xunmap.event == c->frame || e->xunmap.send_event)) unmanage(c, false);
        break;
    case DestroyNotify:
        c = find(e->xdestroywindow.window); if (c && c->win == e->xdestroywindow.window) unmanage(c, true); break;
    case PropertyNotify: now_t = e->xproperty.time; on_property(&e->xproperty); break;
    case ClientMessage: on_message(&e->xclient); break;
    case ButtonPress: now_t = e->xbutton.time; on_button(&e->xbutton); break;
    case ButtonRelease: now_t = e->xbutton.time; on_release(&e->xbutton); break;
    case MotionNotify: on_motion(&e->xmotion); break;
    case LeaveNotify: c = find(e->xcrossing.window); if (c && c->hover) { c->hover = H_NONE; draw(c); } break;
    case KeyPress: now_t = e->xkey.time; on_key(&e->xkey); break;
    case KeyRelease: now_t = e->xkey.time; on_keyup(&e->xkey); break;
    case Expose: if (e->xexpose.count == 0) { c = find(e->xexpose.window); if (c) draw(c); } break;
    case MappingNotify: XRefreshKeyboardMapping(&e->xmapping); if (e->xmapping.request != MappingPointer) { find_numlock(); grab_keys(); } break;
    case ConfigureNotify:
        if (e->xconfigure.window == root && (e->xconfigure.width != sw || e->xconfigure.height != sh)) {
            sw = e->xconfigure.width; sh = e->xconfigure.height; screen_changed();
        } else if ((c = find(e->xconfigure.window)) && !managed(c)) {
            c->g = (Rect){ e->xconfigure.x, e->xconfigure.y, e->xconfigure.width, e->xconfigure.height };
        }
        break;
    default:
        if (e->type == rr_base + RRScreenChangeNotify) { XRRUpdateConfiguration(e); sw = DisplayWidth(d, scr); sh = DisplayHeight(d, scr); screen_changed(); }
    }
}

int main(void) {
    ui_load();
    if (!(d = XOpenDisplay(NULL))) { fputs("krox-wm: no display\n", stderr); return 1; }
    scr = DefaultScreen(d); root = RootWindow(d, scr); sw = DisplayWidth(d, scr); sh = DisplayHeight(d, scr);
    XSetErrorHandler(on_xerror); XSetIOErrorHandler(on_xio);
    struct sigaction sa = { .sa_handler = on_term }; sigaction(SIGTERM, &sa, NULL); sigaction(SIGINT, &sa, NULL);
    signal(SIGCHLD, SIG_IGN); signal(SIGPIPE, SIG_IGN); setpriority(PRIO_PROCESS, 0, -10);      /* the hand on the mouse goes first; programs started from here do not */
    XInternAtoms(d, (char **)atom_names, NATOMS, False, A);
    XSelectInput(d, root, SubstructureRedirectMask | SubstructureNotifyMask | StructureNotifyMask | PropertyChangeMask);
    XSync(d, False);
    for (int i = 0; i < 60 && other_wm; i++) { usleep(5000); other_wm = false; XSelectInput(d, root, SubstructureRedirectMask | SubstructureNotifyMask | StructureNotifyMask | PropertyChangeMask); XSync(d, False); }      /* the screen may still be cleaning up after one that crashed */
    if (other_wm) { fputs("krox-wm: another window manager is running\n", stderr); return 1; }
    int err; if (!XRRQueryExtension(d, &rr_base, &err)) rr_base = -1000; else XRRSelectInput(d, root, RRScreenChangeNotifyMask);
    XSetWindowAttributes a = { .override_redirect = True, .event_mask = 0 };
    check = XCreateWindow(d, root, -10, -10, 1, 1, 0, 0, InputOnly, CopyFromParent, CWOverrideRedirect, &a);
    XMapWindow(d, check);
    XVisualInfo vi; int deep = 32; if (!XMatchVisualInfo(d, scr, 32, TrueColor, &vi)) { vi.visual = DefaultVisual(d, scr); deep = DefaultDepth(d, scr); } argb_v = vi.visual; argb_c = XCreateColormap(d, root, argb_v, AllocNone);
    { XSetWindowAttributes g = { .override_redirect = True, .colormap = argb_c, .border_pixel = 0, .background_pixel = 0 }; unsigned long f = CWOverrideRedirect | CWColormap | CWBorderPixel | CWBackPixel; osd = XCreateWindow(d, root, 0, 0, 10, 10, 0, deep, InputOutput, argb_v, f, &g); snap = XCreateWindow(d, root, 0, 0, 10, 10, 0, deep, InputOutput, argb_v, f, &g); XShapeCombineRectangles(d, snap, ShapeInput, 0, 0, NULL, 0, ShapeSet, 0); }
    long cw = (long)check; setprop(root, A_NET_SUPPORTING_WM_CHECK, XA_WINDOW, &cw, 1); setprop(check, A_NET_SUPPORTING_WM_CHECK, XA_WINDOW, &cw, 1);
    XChangeProperty(d, check, A[A_NET_WM_NAME], A[AUTF8_STRING], 8, PropModeReplace, (const unsigned char *)"KroxWM", 7);
    long sup[NATOMS]; int n = 0; for (int i = 0; i < NATOMS; i++) if (!strncmp(atom_names[i], "_NET", 4)) sup[n++] = (long)A[i];
    setprop(root, A_NET_SUPPORTED, XA_ATOM, sup, n);
    { unsigned long k; long *v = (long *)prop(root, A[A_KROX_MODE], XA_CARDINAL, 32, &k); if (v) { mode_ = clamp((int)v[0], 0, 1); XFree(v); } v = (long *)prop(root, A[A_NET_CURRENT_DESKTOP], XA_CARDINAL, 32, &k); if (v) { desk_ = clamp((int)v[0], 0, NDESK - 1); XFree(v); } }
    long nd = NDESK, z[2] = { 0, 0 }, cd = desk_, md = mode_; setprop(root, A_NET_NUMBER_OF_DESKTOPS, XA_CARDINAL, &nd, 1); setprop(root, A_KROX_MODE, XA_CARDINAL, &md, 1);
    setprop(root, A_NET_CURRENT_DESKTOP, XA_CARDINAL, &cd, 1); setprop(root, A_NET_DESKTOP_VIEWPORT, XA_CARDINAL, z, 2);
    XDefineCursor(d, root, cursor_for(0));
    XkbSetDetectableAutoRepeat(d, True, NULL);
    find_numlock(); grab_keys(); publish_workarea(); publish_lists();
    Window r, p, *kids = NULL; unsigned nk = 0;
    XGrabServer(d);
    if (XQueryTree(d, root, &r, &p, &kids, &nk)) { for (unsigned i = 0; i < nk; i++) if (kids[i] != check && kids[i] != osd && kids[i] != snap) manage(kids[i], true); if (kids) XFree(kids); }
    XUngrabServer(d); XSync(d, False); guard_join("krox-wm");
    while (!quit) {
        while (!quit && XPending(d)) { XEvent e; XNextEvent(d, &e); handle(&e); }
        int wait = -1;
        for (Client *c = stack; c; c = c->next) if (c->pinged) {
            long long left = 5000 - (ms() - c->pinged);
            if (left <= 0) { c->pinged = 0; c->hung = true; draw(c); } else if (wait < 0 || left < wait) wait = (int)left + 1;
        }
        /* a dragged window follows once for each picture of the screen; a program that is resized gets time to draw */
        if (drag.c && drag.want) { long long due = drag.t + (drag.mode == H_TITLE ? 8 : 16) - ms(); if (due <= 0) drag_now(); else if (wait < 0 || due < wait) wait = (int)due; }
        XFlush(d);
        if (XPending(d)) continue;
        struct pollfd f[2] = { { ConnectionNumber(d), POLLIN, 0 }, { gd_fd, POLLIN, 0 } }; if (guard_lost() && (wait < 0 || wait > 200)) wait = 200; poll(f, 2, wait); if (f[1].revents) guard_read(); guard_again();
    }
    guard_bye();
    while (stack) unmanage(stack, false);
    XDeleteProperty(d, root, A[A_NET_SUPPORTING_WM_CHECK]);
    XSync(d, False); XCloseDisplay(d);
    return 0;
}
