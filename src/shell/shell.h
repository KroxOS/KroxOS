/* krox-bar, the desktop shell: status bar, dock, palette, control centre, numbers in the corner, messages, desktop icons.
   One program and one loop; each part has its own file here. It knows windows only through EWMH. */
#define _GNU_SOURCE
#include <X11/XKBlib.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/Xrandr.h>
#include <X11/extensions/shape.h>
#include <X11/keysym.h>
#include <cairo-xlib.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <locale.h>
#include <math.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "../common/ui.h"
#include "../common/box.h"

enum { TOPH = 34, DOCKH = 68, DOCKW = 60, UP_ = 56 /* room over the dock for what grows and for names */, MAXWIN = 64, MAXAPP = 256, MAXDESK = 60, DW = 104, DH = 104, NDESK = 4 };
typedef struct { Window w; char title[200], cls[64]; bool hidden, urgent; int pid, desk; BoxInfo box; cairo_surface_t *icon; } Win;
typedef struct { char name[96], exec[256], hint[96], key[96], icon[200], file[96]; bool term; } App;
typedef struct { char name[120], exec[700], icon[200]; } Desk;
/* A window of the shell itself, with see-through parts. */
typedef struct { Window w; int x, y, W, H; bool up; } Pane;

static Display *d; static int scr, rr_base, xkb_base; static Window root, desk; static Pixmap wall; static Visual *vis; static Colormap cmap; static int depth;
static const char *pins[] = { "krox-files.desktop", "brave-browser.desktop", "krox-term.desktop", "krox-edit.desktop", "krox-top.desktop", "krox-settings.desktop" }; enum { NPIN = sizeof pins / sizeof *pins };
static const char *deskpins[] = { "krox-files.desktop", "brave-browser.desktop", "krox-npp.desktop", "krox-show.desktop" };
static Desk items[MAXDESK]; static int nitem, dsel = -1, dhover = -1; static int mx, my, mw, mh;
static Win wins[MAXWIN]; static int nwin; static Window active; static App apps[MAXAPP]; static int napp;
static bool sound; static int volume = -1, volfd = -1; static pid_t volpid; static char volbuf[128]; static size_t vollen; static bool muted;
static int mode_, desk_, hud_on; static volatile sig_atomic_t quit;
static Pane bar, dock, pal, ctl, hud, msg;
static Atom a_list, a_active, a_name, a_utf8, a_state, a_hidden, a_attn, a_skip, a_launch, a_close, a_type, a_dock, a_strut, a_strutp, a_change, a_look, a_geo, a_icon, a_desktop, a_xroot, a_mode, a_do, a_cur, a_wdesk, a_pid, a_box, a_hud, a_stats, a_say, a_cls;

static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1000 + (double)t.tv_nsec / 1e6; }
static void spawn(const char *cmd) {
    if (fork() == 0) {
        close(ConnectionNumber(d)); setsid(); box_new_app(cmd); signal(SIGCHLD, SIG_DFL); signal(SIGPIPE, SIG_DFL); setpriority(PRIO_PROCESS, 0, 0);
        const char *home = getenv("HOME"); if (home && chdir(home)) {}
        execl("/bin/sh", "sh", "-c", cmd, (char *)NULL); _exit(127);
    }
}
__attribute__((format(printf, 1, 2))) static void spawnf(const char *f, ...) { char b[1600]; va_list a; va_start(a, f); int n = vsnprintf(b, sizeof b, f, a); va_end(a); if (n > 0 && n < (int)sizeof b) spawn(b); }
static unsigned char *prop(Window w, Atom p, Atom t, int fmt, unsigned long *n) {
    Atom rt; int rf; unsigned long left; unsigned char *v = NULL; *n = 0;
    if (XGetWindowProperty(d, w, p, 0, 4096, False, t, &rt, &rf, n, &left, &v) != Success) return NULL;
    if (!v || rf != fmt || !*n) { if (v) XFree(v); *n = 0; return NULL; }
    return v;
}
static long prop1(Window w, Atom p, long none) { unsigned long n; long *v = (long *)prop(w, p, XA_CARDINAL, 32, &n); long r = v ? v[0] : none; if (v) XFree(v); return r; }
static void utf8_fix(char *s) { const char *e; if (!g_utf8_validate(s, -1, &e)) s[e - s] = 0; }
/* To the window manager: a wish about a window, or about all of them. */
static void tell(Window w, Atom type, long a0, long a1) { XEvent e; memset(&e, 0, sizeof e); e.xclient.type = ClientMessage; e.xclient.window = w; e.xclient.message_type = type; e.xclient.format = 32; e.xclient.data.l[0] = a0; e.xclient.data.l[1] = a1; XSendEvent(d, root, False, SubstructureRedirectMask | SubstructureNotifyMask | StructureNotifyMask, &e); }

static void pane_make(Pane *p, bool or_, long ev, const char *name) {
    XSetWindowAttributes a = { .override_redirect = or_, .colormap = cmap, .border_pixel = 0, .background_pixel = 0, .event_mask = ev | ExposureMask };
    p->w = XCreateWindow(d, root, 0, 0, 10, 10, 0, depth, InputOutput, vis, CWOverrideRedirect | CWColormap | CWBorderPixel | CWBackPixel | CWEventMask, &a); XStoreName(d, p->w, name);
}
static void pane_at(Pane *p, int x, int y, int W, int H) { if (p->x != x || p->y != y || p->W != W || p->H != H) { p->x = x; p->y = y; p->W = W; p->H = H; XMoveResizeWindow(d, p->w, x, y, (unsigned)W, (unsigned)H); } }
static void pane_show(Pane *p, bool on) { if (p->up == on) return; p->up = on; if (on) XMapRaised(d, p->w); else XUnmapWindow(d, p->w); }
/* Drawing happens out of sight and arrives in one piece. */
static cairo_t *pane_begin(Pane *p) { cairo_surface_t *s = cairo_xlib_surface_create(d, p->w, vis, p->W, p->H); cairo_t *k = cairo_create(s); cairo_surface_destroy(s); cairo_push_group(k); return k; }
static void pane_end(cairo_t *k) { cairo_pop_group_to_source(k); cairo_set_operator(k, CAIRO_OPERATOR_SOURCE); cairo_paint(k); cairo_destroy(k); XFlush(d); }
/* Something that moves towards a goal like on a spring. Says whether it is still moving. */
typedef struct { double x, v; } Spring;
static bool pull(Spring *s, double to, double dt) { for (; dt > 0; dt -= 4) { double h = fmin(dt, 4) / 1000; s->v += (380 * (to - s->x) - 30 * s->v) * h; s->x += s->v * h; } if (fabs(to - s->x) < .002 && fabs(s->v) < .02) { s->x = to; s->v = 0; return false; } return true; }
/* What can be clicked in a pane, filled in while it is drawn. */
typedef struct { double x, y, w, h; int id, arg; } Hot;
typedef struct { Hot h[256]; int n; } Hots;
static void hot(Hots *z, double x, double y, double w, double h, int id, int arg) { if (z->n < 256) z->h[z->n++] = (Hot){ x, y, w, h, id, arg }; }
static Hot *hot_at(Hots *z, double x, double y) { for (int i = z->n - 1; i >= 0; i--) if (x >= z->h[i].x && x < z->h[i].x + z->h[i].w && y >= z->h[i].y && y < z->h[i].y + z->h[i].h) return &z->h[i]; return NULL; }
static void say(const char *head, const char *text, const char *button, const char *cmd);
static void flake(cairo_t *k, double cx, double cy, double r) { for (int q = 0; q < 3; q++) { double a = M_PI / 2 + q * M_PI / 3; cairo_move_to(k, cx - cos(a) * r, cy - sin(a) * r); cairo_line_to(k, cx + cos(a) * r, cy + sin(a) * r); } cairo_stroke(k); }
static const Col ICE = { .55, .84, 1 }, GHOST = { .72, .61, 1 }, DARK = { .04, .08, .12 };
static void round_fill(cairo_t *k, double x, double y, double w, double h, double r, Col c, double a) { ui_round(k, x, y, w, h, r); ui_cola(k, c, a); cairo_fill(k); }
