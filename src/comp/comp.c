/* krox-comp: shadows, round corners and movement. Windows spring in, fade out, fly to the dock, glide into place, and whole
   desktops slide past.
   If it dies, X shows the windows plainly again, so nothing depends on it. */
#define _GNU_SOURCE
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/Xcomposite.h>
#include <X11/extensions/Xdamage.h>
#include <X11/extensions/Xfixes.h>
#include <X11/extensions/Xrender.h>
#include <X11/extensions/shape.h>
#include <X11/Xlib-xcb.h>
#include <dlfcn.h>
#include <sys/resource.h>
#include <xcb/xcbext.h>
#include <xcb/present.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "../common/guard.h"
#include "../common/theme_data.h"

enum { R = 22, OFF = 8, RC = 12 };              /* shadow reach and drop; round corners */
enum { K_NONE, K_IN, K_OUT, K_GLIDE };
typedef struct { double x, y, w, h; } Box;
typedef struct W W;
struct W {
    Window id; int x, y, w, h, bw; bool mapped, argb, popup, input_only, dead, shaped, hidden, glide, bare, solid, bent, round, slide; unsigned long line; double linea; XserverRegion clip;
    Visual *vis; Pixmap pix; Picture pic; Damage dam; int pw, ph;
    int kind; double t0, len; Box from; bool to_bar; double shown; /* opacity last drawn */
    W *below;                                   /* next one down */
};
static Display *d; static int scr, sw, sh, dam_ev; static Window root, overlay, owner; static W *top;
static Picture front, back; static Pixmap backpix; static XserverRegion dirty; static bool any, animate, direct;
static Picture shadow, black; static volatile sig_atomic_t quit; static Atom a_ico, a_glide, a_look, a_root, a_type, a_desk, a_dock;
static Picture wallpic, disk, ring, tmp; static Pixmap tmpix; static Atom a_edge, a_slide, a_hud, a_stats, a_boot; static double boot; static bool light;
static struct { bool on; int frames, inputs; double sum, max, lat, latmax, since, input; } st;      /* what the numbers in the corner are made of */

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1000 + (double)t.tv_nsec / 1e6; }
static int xerr(Display *p, XErrorEvent *e) { (void)p; (void)e; return 0; }
static int xio(Display *p) { (void)p; _exit(1); }
static void term(int s) { (void)s; quit = 1; }

static void add(Box b) {
    XRectangle r = { (short)floor(b.x) - R - 2, (short)floor(b.y) - R - 2, (unsigned short)(ceil(b.w) + 2 * R + 6), (unsigned short)(ceil(b.h) + 2 * R + OFF + 6) };
    XserverRegion g = XFixesCreateRegion(d, &r, 1); XFixesUnionRegion(d, dirty, dirty, g); XFixesDestroyRegion(d, g); any = true;
}
static Box box(const W *w) { return (Box){ w->x, w->y, w->w + 2 * w->bw, w->h + 2 * w->bw }; }
static void all(void) { add((Box){ 0, 0, sw, sh }); }
static W *find(Window id) { for (W *w = top; w; w = w->below) if (w->id == id && !w->dead) return w; return NULL; }
static double ease(double t) { double u = 1 - t; return 1 - u * u * u * u; }
/* a spring: goes a little too far and comes back */
static double spring(double t) { double u = t - 1; return 1 + 1.9 * u * u * u + .9 * u * u; }
static Box mix(Box a, Box b, double t) { return (Box){ a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.w + (b.w - a.w) * t, a.h + (b.h - a.h) * t }; }
static Box small(Box b, double s) { return (Box){ b.x + b.w * (1 - s) / 2, b.y + b.h * (1 - s) / 2, b.w * s, b.h * s }; }

/* Where and how solid the window is at this moment. */
static Box at(const W *w, double t, double *o) {
    Box b = box(w); *o = 1;
    if (!w->kind) return b;
    double p = (t - w->t0) / w->len; p = p < 0 ? 0 : p > 1 ? 1 : p; double e = ease(p);
    if (w->slide) return w->kind == K_IN ? mix(w->from, b, e) : mix(b, w->from, e);
    if (w->kind == K_GLIDE) return mix(w->from, b, spring(p));
    if (w->kind == K_IN) { *o = p < .5 ? p * 2 : 1; return mix(w->from, b, w->popup ? e : spring(p)); }
    *o = 1 - p; return mix(b, w->from, w->to_bar ? e : p * p);
}
static void go(W *w, int kind, double len, Box from) { w->kind = kind; w->t0 = now(); w->len = len; w->from = from; add(from); add(box(w)); }

static void drop_pix(W *w) { w->bent = false; if (w->pic) XRenderFreePicture(d, w->pic); if (w->pix) XFreePixmap(d, w->pix); w->pic = None; w->pix = None; }
static void take_pix(W *w) {
    if (w->pic || !w->mapped || w->input_only) return;
    w->pix = XCompositeNameWindowPixmap(d, w->id); w->pw = w->w + 2 * w->bw; w->ph = w->h + 2 * w->bw;
    XRenderPictFormat *f = XRenderFindVisualFormat(d, w->vis); XRenderPictureAttributes a = { .subwindow_mode = IncludeInferiors };
    if (w->pix && f) w->pic = XRenderCreatePicture(d, w->pix, f, CPSubwindowMode, &a);
}
static bool prop4(Window id, Atom p, long *out) {
    Atom t; int f; unsigned long n, l; unsigned char *v = NULL; bool ok = false;
    if (XGetWindowProperty(d, id, p, 0, 4, False, XA_CARDINAL, &t, &f, &n, &l, &v) == Success && v && f == 32 && n >= 1) { for (unsigned long i = 0; i < 4 && i < n; i++) out[i] = ((long *)v)[i]; ok = true; }
    if (v) XFree(v);
    return ok;
}
static bool type_is(Window id, Atom want) {
    Atom t; int f; unsigned long n, l; unsigned char *v = NULL; bool ok = false;
    if (XGetWindowProperty(d, id, a_type, 0, 8, False, XA_ATOM, &t, &f, &n, &l, &v) == Success && v && f == 32) for (unsigned long i = 0; i < n; i++) ok |= ((Atom *)v)[i] == want;
    if (v) XFree(v);
    return ok;
}
/* The window manager gives its frames a line; while it is there the corners are round. */
static void get_edge(W *w) { long g[4] = { 0, 255 }; bool was = w->round; w->round = !w->popup && prop4(w->id, a_edge, g); if (w->round) { w->line = (unsigned long)g[0]; w->linea = (double)g[1] / 255; } if (w->mapped && (was || w->round)) add(box(w)); }
static bool slides(W *w, long *v) { if (!prop4(w->id, a_slide, v)) return false; XDeleteProperty(d, w->id, a_slide); return true; }
static void on_map(W *w, bool quiet) {
    w->mapped = true; drop_pix(w);
    /* the desktop and the bar neither move nor cast shadows */
    w->bare = type_is(w->id, a_desk) || type_is(w->id, a_dock);
    if (w->input_only) return;
    long g[4]; Box b = box(w); w->to_bar = w->slide = false; get_edge(w);
    if (!quiet && animate && !w->bare && b.w > 8 && b.h > 8) {
        if (slides(w, g)) { w->slide = true; go(w, K_IN, 320, (Box){ b.x + (double)g[0] * sw, b.y, b.w, b.h }); } else
        if (prop4(w->id, a_ico, g)) { w->to_bar = true; go(w, K_IN, 260, (Box){ g[0], g[1], g[2], g[3] }); XDeleteProperty(d, w->id, a_ico); }
        else if (w->popup) go(w, K_IN, 90, (Box){ b.x, b.y + 6, b.w, b.h });
        else go(w, K_IN, 240, small(b, .92));
    } else w->kind = K_NONE;
    add(b);
}
static void finish(W *w);
static void on_unmap(W *w) {
    if (!w->mapped) return;
    long g[4]; Box b = box(w); w->mapped = false; add(b);
    if (animate && w->pic && !w->bare && !w->input_only && b.w > 8) {   /* its last picture is kept to fade away */
        w->slide = false; if (slides(w, g)) { w->slide = true; w->to_bar = false; go(w, K_OUT, 320, (Box){ b.x + (double)g[0] * sw, b.y, b.w, b.h }); return; }
        if (prop4(w->id, a_ico, g)) { w->to_bar = true; go(w, K_OUT, 240, (Box){ g[0], g[1], g[2], g[3] }); }
        else { w->to_bar = false; go(w, K_OUT, w->popup ? 70 : 120, w->popup ? b : small(b, .96)); }
    } else { w->kind = K_NONE; drop_pix(w); }
}
static void unlink_w(W *w) { for (W **p = &top; *p; p = &(*p)->below) if (*p == w) { *p = w->below; return; } }
static void finish(W *w) {
    int k = w->kind; w->kind = K_NONE; w->slide = false; add(w->from); add(box(w));
    if (k == K_OUT && !w->mapped) { drop_pix(w); if (w->dead) { unlink_w(w); free(w); } }
}
static void add_win(Window id, bool quiet) {
    XWindowAttributes a; if (id == overlay || find(id) || !XGetWindowAttributes(d, id, &a)) return;
    W *w = calloc(1, sizeof *w); if (!w) return;
    *w = (W){ .id = id, .x = a.x, .y = a.y, .w = a.width, .h = a.height, .bw = a.border_width, .popup = a.override_redirect, .input_only = a.class == InputOnly, .vis = a.visual, .argb = a.depth == 32 };
    XRectangle *q; int n, o; if ((q = XShapeGetRectangles(d, id, ShapeBounding, &n, &o))) { w->shaped = n != 1; XFree(q); }
    w->below = top; top = w; XSelectInput(d, id, PropertyChangeMask); XShapeSelectInput(d, id, ShapeNotifyMask);
    if (!w->input_only) w->dam = XDamageCreate(d, id, XDamageReportNonEmpty);
    if (a.map_state == IsViewable && id != owner) on_map(w, quiet);      /* our own one is never drawn, but others may stand right over it */
}
static void restack(W *w, Window above) { /* directly over this sibling; None is the bottom */
    if (above) { W *q = top; while (q && (q->id != above || q->dead)) q = q->below; if (!q) { if (top != w) { unlink_w(w); w->below = top; top = w; add(box(w)); } return; } }      /* over the screen of our own: the very top */
    if ((w->below && w->below->id == above && !w->below->dead) || (!w->below && !above)) return;
    unlink_w(w); W **p = &top; if (above) while (*p && ((*p)->id != above || (*p)->dead)) p = &(*p)->below; else while (*p) p = &(*p)->below;
    w->below = *p; *p = w; add(box(w));
}

/* ---- pictures ---- */
static void make_shadow(void) {
    enum { S = 4 * R }; static unsigned char px[S * S]; Pixmap p = XCreatePixmap(d, root, S, S, 8);
    for (int y = 0; y < S; y++) for (int x = 0; x < S; x++) {
        double fx = fmin(x + .5, S - x - .5) / (2.0 * R), fy = fmin(y + .5, S - y - .5) / (2.0 * R), v = fx * fx * (3 - 2 * fx) * fy * fy * (3 - 2 * fy); px[y * S + x] = (unsigned char)(v * (light ? 90 : 170));
    }
    XImage *im = XCreateImage(d, NULL, 8, ZPixmap, 0, (char *)px, S, S, 8, S); GC g = XCreateGC(d, p, 0, NULL); XPutImage(d, p, g, im, 0, 0, 0, 0, S, S); im->data = NULL; XDestroyImage(im); XFreeGC(d, g);
    if (shadow) XRenderFreePicture(d, shadow); shadow = XRenderCreatePicture(d, p, XRenderFindStandardFormat(d, PictStandardA8), 0, NULL); XFreePixmap(d, p);
    XRenderColor k = { 0, 0, 0, 0xffff }; if (!black) black = XRenderCreateSolidFill(d, &k);
}
/* A filled disc and a thin ring, cut in four: the corners. */
static Picture a8(int S, const unsigned char *px) { Pixmap p = XCreatePixmap(d, root, (unsigned)S, (unsigned)S, 8); XImage *im = XCreateImage(d, NULL, 8, ZPixmap, 0, (char *)px, (unsigned)S, (unsigned)S, 8, 0); int st_ = im->bytes_per_line; char *q = malloc((size_t)(st_ * S)); for (int y = 0; y < S; y++) memcpy(q + y * st_, px + y * S, (size_t)S); im->data = q; GC g = XCreateGC(d, p, 0, NULL); XPutImage(d, p, g, im, 0, 0, 0, 0, (unsigned)S, (unsigned)S); XDestroyImage(im); XFreeGC(d, g); Picture r = XRenderCreatePicture(d, p, XRenderFindStandardFormat(d, PictStandardA8), 0, NULL); XFreePixmap(d, p); return r; }
static void make_corners(void) {
    enum { S = 2 * RC }; static unsigned char f[S * S], g[S * S];
    for (int y = 0; y < S; y++) for (int x = 0; x < S; x++) { int in = 0, on = 0; for (int j = 0; j < 8; j++) for (int i = 0; i < 8; i++) { double r = hypot(x + (i + .5) / 8 - RC, y + (j + .5) / 8 - RC); in += r <= RC; on += r <= RC && r > RC - 1; } f[y * S + x] = (unsigned char)(in * 255 / 64); g[y * S + x] = (unsigned char)(on * 255 / 64); }
    disk = a8(S, f); ring = a8(S, g);
}
static void piece(int sx, int sy, int swd, int sht, int x, int y, int w, int h) { /* one of nine parts, stretched if needed */
    if (w <= 0 || h <= 0) return;
    XTransform t = { { { XDoubleToFixed((double)swd / w), 0, XDoubleToFixed(sx) }, { 0, XDoubleToFixed((double)sht / h), XDoubleToFixed(sy) }, { 0, 0, XDoubleToFixed(1) } } };
    XRenderSetPictureTransform(d, shadow, &t); XRenderComposite(d, PictOpOver, black, shadow, back, 0, 0, 0, 0, x, y, (unsigned)w, (unsigned)h);
}
static void draw_shadow(Box b, double o) {
    if (o < .5) return;
    int c = 2 * R, x = (int)b.x - R, y = (int)b.y - R + OFF, w = (int)b.w + 2 * R, h = (int)b.h + 2 * R; if (w < 2 * c || h < 2 * c) return;
    piece(0, 0, c, c, x, y, c, c); piece(c, 0, c, c, x + w - c, y, c, c); piece(0, c, c, c, x, y + h - c, c, c); piece(c, c, c, c, x + w - c, y + h - c, c, c);
    piece(c - 1, 0, 1, c, x + c, y, w - 2 * c, c); piece(c - 1, c, 1, c, x + c, y + h - c, w - 2 * c, c); piece(0, c - 1, c, 1, x, y + c, c, h - 2 * c); piece(c, c - 1, c, 1, x + w - c, y + c, c, h - 2 * c);
}
static void get_wall(void) {
    long v[4]; if (wallpic) XRenderFreePicture(d, wallpic);
    wallpic = None; Atom t; int f; unsigned long n, l; unsigned char *p = NULL; (void)v;
    if (XGetWindowProperty(d, root, a_root, 0, 1, False, XA_PIXMAP, &t, &f, &n, &l, &p) == Success && p && n == 1) wallpic = XRenderCreatePicture(d, *(Pixmap *)p, XRenderFindVisualFormat(d, DefaultVisual(d, scr)), 0, NULL);
    if (p) XFree(p);
}
static void make_back(void) {
    if (back) XRenderFreePicture(d, back);
    if (backpix) XFreePixmap(d, backpix);
    XRenderPictFormat *f = XRenderFindVisualFormat(d, DefaultVisual(d, scr)); backpix = XCreatePixmap(d, root, (unsigned)sw, (unsigned)sh, (unsigned)DefaultDepth(d, scr)); back = XRenderCreatePicture(d, backpix, f, 0, NULL);
    if (tmp) XRenderFreePicture(d, tmp);
    if (tmpix) XFreePixmap(d, tmpix);
    tmpix = XCreatePixmap(d, root, (unsigned)sw, (unsigned)sh, 8); tmp = XRenderCreatePicture(d, tmpix, XRenderFindStandardFormat(d, PictStandardA8), 0, NULL);
    if (!front) { XRenderPictureAttributes a = { .subwindow_mode = IncludeInferiors }; front = XRenderCreatePicture(d, overlay, f, CPSubwindowMode, &a); }
}
/* Each point is painted once. First from the top down: whole windows, each only where nothing above covers it. Then from the
   bottom up what lets things shine through (shadows, fading windows), each where it was not covered. */
static const int cnr[4][2] = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 1 } };
/* The line around a round window: four straight parts and four bows. */
static void outline(W *w, Box b, double o) {
    double a = w->linea * o; XRenderColor k = { (unsigned short)((w->line >> 16 & 255) * 257 * a), (unsigned short)((w->line >> 8 & 255) * 257 * a), (unsigned short)((w->line & 255) * 257 * a), (unsigned short)(65535 * a) }; int x = (int)lround(b.x), y = (int)lround(b.y), W_ = (int)lround(b.w), H = (int)lround(b.h); if (W_ < 2 * RC || H < 2 * RC) return;
    XRectangle q[4] = { { (short)(x + RC), (short)y, (unsigned short)(W_ - 2 * RC), 1 }, { (short)(x + RC), (short)(y + H - 1), (unsigned short)(W_ - 2 * RC), 1 }, { (short)x, (short)(y + RC), 1, (unsigned short)(H - 2 * RC) }, { (short)(x + W_ - 1), (short)(y + RC), 1, (unsigned short)(H - 2 * RC) } }; XRenderFillRectangles(d, PictOpOver, back, &k, q, 4);
    Picture c = XRenderCreateSolidFill(d, &k); for (int i = 0; i < 4; i++) XRenderComposite(d, PictOpOver, c, ring, back, 0, 0, cnr[i][0] * RC, cnr[i][1] * RC, x + cnr[i][0] * (W_ - RC), y + cnr[i][1] * (H - RC), RC, RC); XRenderFreePicture(d, c);
}
static void put(W *w, Box b, double o);
/* A round window that stands still: only its rim is left to paint here, the inside was painted whole. */
static void rim(W *w, Box b) {
    int x = (int)b.x, y = (int)b.y, W_ = (int)b.w, H = (int)b.h; if (W_ < 2 * RC || H < 2 * RC) { put(w, b, 1); return; } if (w->bent) { XTransform m = { { { XDoubleToFixed(1), 0, 0 }, { 0, XDoubleToFixed(1), 0 }, { 0, 0, XDoubleToFixed(1) } } }; XRenderSetPictureTransform(d, w->pic, &m); w->bent = false; }
    for (int i = 0; i < 4; i++) { int sx = cnr[i][0] * (W_ - RC), sy = cnr[i][1] * (H - RC); XRenderComposite(d, PictOpOver, w->pic, disk, back, sx, sy, cnr[i][0] * RC, cnr[i][1] * RC, x + sx, y + sy, RC, RC); }
}
/* While it moves the whole window goes through a mask of its shape at this moment. */
static Picture shape_of(Box b, double o) {
    int x = (int)lround(b.x), y = (int)lround(b.y), W_ = (int)lround(b.w), H = (int)lround(b.h); (void)x; (void)y; if (W_ > sw) W_ = sw; if (H > sh) H = sh; if (W_ < 2 * RC || H < 2 * RC) return None; XRenderColor z = { 0, 0, 0, 0 }, k = { 0, 0, 0, (unsigned short)(o * 65535) };
    XRenderFillRectangle(d, PictOpSrc, tmp, &z, 0, 0, (unsigned)W_, (unsigned)H); XRectangle q[3] = { { 0, RC, (unsigned short)W_, (unsigned short)(H - 2 * RC) }, { RC, 0, (unsigned short)(W_ - 2 * RC), RC }, { RC, (short)(H - RC), (unsigned short)(W_ - 2 * RC), RC } }; XRenderFillRectangles(d, PictOpSrc, tmp, &k, q, 3);
    Picture c = XRenderCreateSolidFill(d, &k); for (int i = 0; i < 4; i++) XRenderComposite(d, PictOpSrc, c, disk, tmp, 0, 0, cnr[i][0] * RC, cnr[i][1] * RC, cnr[i][0] * (W_ - RC), cnr[i][1] * (H - RC), RC, RC); XRenderFreePicture(d, c); return tmp;
}
static void put(W *w, Box b, double o) {
    Picture mask = None; if (w->round && w->kind) mask = shape_of(b, o); bool own = mask == None; if (own && o < .995) { XRenderColor k = { 0, 0, 0, (unsigned short)(o * 65535) }; mask = XRenderCreateSolidFill(d, &k); }
    bool scaled = w->kind && (fabs(b.w - w->pw) > .5 || fabs(b.h - w->ph) > .5); int bwd = (int)lround(b.w), bht = (int)lround(b.h);
    if (bwd > 0 && bht > 0) {
        double fx = scaled ? (double)w->pw / bwd : 1, fy = scaled ? (double)w->ph / bht : 1;
        XTransform m = { { { XDoubleToFixed(fx), 0, 0 }, { 0, XDoubleToFixed(fy), 0 }, { 0, 0, XDoubleToFixed(1) } } };
        if (scaled || w->bent) { XRenderSetPictureTransform(d, w->pic, &m); XRenderSetPictureFilter(d, w->pic, scaled ? FilterBilinear : FilterNearest, NULL, 0); w->bent = scaled; }
        XRenderComposite(d, w->argb || mask || (w->shaped && scaled) ? PictOpOver : PictOpSrc, w->pic, mask, back, 0, 0, 0, 0, (int)lround(b.x), (int)lround(b.y), (unsigned)bwd, (unsigned)bht);
    }
    if (mask && own) XRenderFreePicture(d, mask);
}
static bool shown(W *w) { return (w->mapped || w->kind == K_OUT) && !w->input_only && (w->kind || (w->x < sw && w->y < sh && w->x + w->w > -R && w->y + w->h > -R)); }
static void upper(W *w, double t) {
    if (!w) return;
    upper(w->below, t); if (!w->clip) return;
    double o; Box b = at(w, t, &o); XFixesSetPictureClipRegion(d, back, 0, 0, w->clip); if (!w->bare && !w->argb && !w->shaped) draw_shadow(b, o);
    if (!w->solid) put(w, b, o); else if (w->round) rim(w, b);
    if (w->round) outline(w, b, o);
    XFixesDestroyRegion(d, w->clip); w->clip = None;
}
static void paint(void) {
    double t = now(); XserverRegion left = XFixesCreateRegion(d, NULL, 0); XFixesCopyRegion(d, left, dirty);
    for (W *w = top; w; w = w->below) {
        w->clip = None; if (!shown(w)) continue;
        take_pix(w); if (!w->pic) continue;
        double o; Box b = at(w, t, &o); w->solid = !w->argb && !w->kind && w->mapped;
        if (!w->solid) { w->clip = XFixesCreateRegion(d, NULL, 0); XFixesCopyRegion(d, w->clip, left); continue; }
        XserverRegion own, vis = XFixesCreateRegion(d, NULL, 0);
        if (w->round && b.w >= 2 * RC && b.h >= 2 * RC) { short W_ = (short)b.w, H = (short)b.h; XRectangle q[3] = { { 1, RC, (unsigned short)(W_ - 2), (unsigned short)(H - 2 * RC) }, { RC, 1, (unsigned short)(W_ - 2 * RC), RC - 1 }, { RC, (short)(H - RC), (unsigned short)(W_ - 2 * RC), RC - 1 } }; own = XFixesCreateRegion(d, q, 3); XFixesTranslateRegion(d, own, (int)b.x, (int)b.y); }
        else { own = XFixesCreateRegionFromWindow(d, w->id, WindowRegionBounding); XFixesTranslateRegion(d, own, (int)b.x + w->bw, (int)b.y + w->bw); }
        XFixesIntersectRegion(d, vis, own, left); XFixesSubtractRegion(d, left, left, own); XFixesSetPictureClipRegion(d, back, 0, 0, vis); put(w, b, 1);
        if (!w->bare && !w->shaped) { w->clip = vis; XFixesCopyRegion(d, vis, left); } else XFixesDestroyRegion(d, vis);
        XFixesDestroyRegion(d, own);
    }
    XFixesSetPictureClipRegion(d, back, 0, 0, left); XRenderComposite(d, PictOpSrc, wallpic ? wallpic : black, None, back, 0, 0, 0, 0, 0, 0, (unsigned)sw, (unsigned)sh); XFixesDestroyRegion(d, left);
    upper(top, t);
    if (boot > 0) { double a = 1 - (t - boot) / 700; if (a > 0) { XRenderColor k = { 0, 0, 0, (unsigned short)(a * a * 65535) }; XFixesSetPictureClipRegion(d, back, 0, 0, dirty); XRenderFillRectangle(d, PictOpOver, back, &k, 0, 0, (unsigned)sw, (unsigned)sh); } }      /* the desktop comes up out of the dark, once */
    XFixesSetPictureClipRegion(d, back, 0, 0, dirty); XFixesSetPictureClipRegion(d, front, 0, 0, dirty); XRenderComposite(d, PictOpSrc, back, None, front, 0, 0, 0, 0, 0, 0, (unsigned)sw, (unsigned)sh);
    XFixesSetRegion(d, dirty, NULL, 0); any = false;
}
/* A game over the whole screen talks to the screen directly, with nothing in between. */
static void check_direct(void) {
    W *f = NULL; for (W *w = top; w; w = w->below) if (w->mapped && !w->input_only && w->w > 1 && w->h > 1) { f = w; break; }
    bool want = f && !f->bare && !f->argb && !f->kind && f->x <= 0 && f->y <= 0 && f->x + f->w >= sw && f->y + f->h >= sh;
    if (want == direct) return;
    direct = want; if (want) { XCompositeUnredirectSubwindows(d, root, CompositeRedirectManual); XUnmapWindow(d, overlay); for (W *w = top; w; w = w->below) drop_pix(w); }
    else { XCompositeRedirectSubwindows(d, root, CompositeRedirectManual); XMapWindow(d, overlay); for (W *w = top; w; w = w->below) drop_pix(w); all(); }
}
/* The beat of the screen. The X server says when a picture has gone out (Present extension); the next one is put together right
   after that, so each picture is shown for the same time and none is painted that nobody sees. Without that extension, or if it
   stops answering, a clock of 60 beats a second does it. */
static xcb_void_cookie_t (*notify)(xcb_connection_t *, uint32_t, uint32_t, uint64_t, uint64_t, uint64_t);
static struct { xcb_connection_t *c; xcb_special_event_t *q; uint32_t id, serial; bool on, asked; int lost; double at; } beat;
static void beat_init(void) {
    void *a = dlopen("libxcb-present.so.0", RTLD_NOW), *b = dlopen("libX11-xcb.so.1", RTLD_NOW); if (!a || !b) return;
    xcb_connection_t *(*conn)(Display *) = (xcb_connection_t *(*)(Display *))dlsym(b, "XGetXCBConnection"); xcb_extension_t *ext = dlsym(a, "xcb_present_id");
    xcb_void_cookie_t (*sel)(xcb_connection_t *, uint32_t, uint32_t, uint32_t) = (xcb_void_cookie_t (*)(xcb_connection_t *, uint32_t, uint32_t, uint32_t))dlsym(a, "xcb_present_select_input"); if (!conn || !ext || !sel) return;
    beat.c = conn(d); const xcb_query_extension_reply_t *r = xcb_get_extension_data(beat.c, ext); if (!r || !r->present) return;
    notify = (xcb_void_cookie_t (*)(xcb_connection_t *, uint32_t, uint32_t, uint64_t, uint64_t, uint64_t))dlsym(a, "xcb_present_notify_msc"); if (!notify) return;
    beat.id = xcb_generate_id(beat.c); beat.q = xcb_register_for_special_xge(beat.c, ext, beat.id, NULL); if (!beat.q) return;
    sel(beat.c, beat.id, (uint32_t)overlay, 2 /* complete */); beat.on = true;
}
/* May the next picture be painted now? Else: how long to wait at most, in ms. */
static bool beat_now(double t, double last, double *wait) {
    if (beat.on) {
        xcb_generic_event_t *e; while ((e = xcb_poll_for_special_event(beat.c, beat.q))) { if (beat.asked) { beat.asked = false; beat.lost = 0; free(e); return true; } free(e); }
        if (!beat.asked) { notify(beat.c, (uint32_t)overlay, ++beat.serial, 0, 1, 0); xcb_flush(beat.c); beat.asked = true; beat.at = t; }
        if (t - beat.at < 50) { *wait = 50 - (t - beat.at); return false; }
        beat.asked = false; if (++beat.lost > 3) beat.on = false;
        return true;
    }
    static double next; if (t - last > 34) { next = t + 1000 / 60.; return true; }      /* after a rest: at once */
    if (t >= next) { next += 1000 / 60.; if (next < t) next = t + 1000 / 60.; return true; }
    *wait = next - t; return false;
}
static void look(void) { Look l = krox_look(); animate = l.anim; if (light != (l.t->light != 0) && shadow) { light = l.t->light; make_shadow(); } light = l.t->light; }
/* The numbers for the corner of the screen: only counted while somebody looks (krox-shell sets _KROX_HUD). */
static void publish(double t) {
    if (t - st.since < 500) return; long v[7] = { lround(st.frames * 1000 / (t - st.since)), st.frames ? lround(st.sum * 100 / st.frames) : 0, lround(st.max * 100), st.inputs ? lround(st.lat * 100 / st.inputs) : 0, lround(st.latmax * 100), beat.on, st.inputs };
    XChangeProperty(d, root, a_stats, XA_CARDINAL, 32, PropModeReplace, (unsigned char *)v, 7); bool on = st.on; memset(&st, 0, sizeof st); st.on = on; st.since = t;
}
static int xi_op = -1;
static void watch_input(bool on) { /* raw movements of the hand, with the time the X server saw them */
    static int (*q)(Display *, int *, int *), (*sel)(Display *, Window, void *, int); static bool tried; if (!tried) { tried = true; void *h = dlopen("libXi.so.6", RTLD_NOW); int e, r; if (h && XQueryExtension(d, "XInputExtension", &xi_op, &e, &r)) { q = (int (*)(Display *, int *, int *))dlsym(h, "XIQueryVersion"); sel = (int (*)(Display *, Window, void *, int))dlsym(h, "XISelectEvents"); int a = 2, b = 0; if (!q || q(d, &a, &b)) sel = NULL; } }
    if (!sel) return; unsigned char m[4] = { 0 }; if (on) { m[15 >> 3] |= 1 << (15 & 7); m[17 >> 3] |= 1 << (17 & 7); m[13 >> 3] |= 1 << (13 & 7); } struct { int dev, len; unsigned char *mask; } em = { 1, sizeof m, m }; sel(d, root, &em, 1);
}

static void handle(XEvent *e) {
    W *w;
    if (e->type == GenericEvent && e->xcookie.extension == xi_op) { if (XGetEventData(d, &e->xcookie)) { struct { int type; unsigned long serial; Bool se; Display *d; int ext, ev; Time time; } *x = e->xcookie.data; if (!st.input) st.input = (double)x->time; XFreeEventData(d, &e->xcookie); } return; }
    if (e->type == dam_ev + XDamageNotify) {
        XDamageNotifyEvent *n = (void *)e; w = find(n->drawable); XserverRegion r = XFixesCreateRegion(d, NULL, 0); XDamageSubtract(d, n->damage, None, r);
        if (w && w->mapped) { if (w->kind) add(box(w)); else { XFixesTranslateRegion(d, r, w->x + w->bw, w->y + w->bw); XFixesUnionRegion(d, dirty, dirty, r); any = true; } }
        XFixesDestroyRegion(d, r); return;
    }
    switch (e->type) {
    case CreateNotify: if (e->xcreatewindow.parent == root) add_win(e->xcreatewindow.window, false); break;
    case MapNotify: if ((w = find(e->xmap.window))) on_map(w, false); break;
    case UnmapNotify: if ((w = find(e->xunmap.window))) on_unmap(w); break;
    case ReparentNotify: if (e->xreparent.parent == root) { add_win(e->xreparent.window, false); break; } /* fall through */
    case DestroyNotify:
        if ((w = find(e->type == DestroyNotify ? e->xdestroywindow.window : e->xreparent.window))) {
            if (e->type == ReparentNotify) { w->mapped = false; w->kind = K_NONE; if (w->dam) XDamageDestroy(d, w->dam); }
            on_unmap(w); w->dead = true; add(box(w)); if (w->kind != K_OUT) { drop_pix(w); unlink_w(w); free(w); }
        } break;
    case ConfigureNotify: {
        XConfigureEvent *c = &e->xconfigure;
        if (c->window == root) { if (c->width != sw || c->height != sh) { sw = c->width; sh = c->height; make_back(); all(); } break; }
        if (!(w = find(c->window))) break;
        Box old = box(w); bool size = c->width != w->w || c->height != w->h || c->border_width != w->bw, moved = size || c->x != w->x || c->y != w->y;
        w->x = c->x; w->y = c->y; w->w = c->width; w->h = c->height; w->bw = c->border_width; w->popup = c->override_redirect;
        if (moved && w->mapped) { add(old); add(box(w)); if (w->glide && animate) go(w, K_GLIDE, 260, old); w->glide = false; }
        if (size) drop_pix(w);
        restack(w, c->above); break; }
    case CirculateNotify: if ((w = find(e->xcirculate.window))) { restack(w, e->xcirculate.place == PlaceOnTop && top ? top->id : None); add(box(w)); } break;
    case PropertyNotify:
        if (e->xproperty.window == root) { if (e->xproperty.atom == a_root) { get_wall(); all(); } else if (e->xproperty.atom == a_look) { look(); all(); } else if (e->xproperty.atom == a_hud) { long v[4] = { 0 }; prop4(root, a_hud, v); memset(&st, 0, sizeof st); st.on = v[0]; st.since = now(); watch_input(st.on); } }
        else if (e->xproperty.atom == a_edge && (w = find(e->xproperty.window))) get_edge(w);
        else if (e->xproperty.atom == a_glide && e->xproperty.state == PropertyNewValue && (w = find(e->xproperty.window))) w->glide = true;
        break;
    default: {
        static int sb = -1, x; if (sb < 0) XShapeQueryExtension(d, &sb, &x);
        if (e->type == sb + ShapeNotify && (w = find(((XShapeEvent *)e)->window)) && ((XShapeEvent *)e)->kind == ShapeBounding) { w->shaped = ((XShapeEvent *)e)->shaped; add(box(w)); } }
    }
}
int main(void) {
    setpriority(PRIO_PROCESS, 0, -10);          /* the screen goes before everything that works behind it */
    if (!(d = XOpenDisplay(NULL))) { fputs("krox-comp: no display\n", stderr); return 1; }
    int e, r, maj = 0, min = 4; scr = DefaultScreen(d); root = RootWindow(d, scr); sw = DisplayWidth(d, scr); sh = DisplayHeight(d, scr); XSetErrorHandler(xerr); XSetIOErrorHandler(xio);
    if (!XCompositeQueryExtension(d, &e, &r) || !XCompositeQueryVersion(d, &maj, &min) || !XDamageQueryExtension(d, &dam_ev, &r) || !XFixesQueryExtension(d, &e, &r) || !XRenderQueryExtension(d, &e, &r)) { fputs("krox-comp: the screen cannot do this\n", stderr); return 1; }
    int fm = 5, fn = 0, dm = 1, dn = 1; XFixesQueryVersion(d, &fm, &fn); XDamageQueryVersion(d, &dm, &dn);
    a_ico = XInternAtom(d, "_KROX_ICONIFY", False); a_glide = XInternAtom(d, "_KROX_GLIDE", False); a_look = XInternAtom(d, "_KROX_LOOK", False); a_root = XInternAtom(d, "_XROOTPMAP_ID", False);
    a_type = XInternAtom(d, "_NET_WM_WINDOW_TYPE", False); a_desk = XInternAtom(d, "_NET_WM_WINDOW_TYPE_DESKTOP", False); a_dock = XInternAtom(d, "_NET_WM_WINDOW_TYPE_DOCK", False);
    a_edge = XInternAtom(d, "_KROX_EDGE", False); a_slide = XInternAtom(d, "_KROX_SLIDE", False); a_hud = XInternAtom(d, "_KROX_HUD", False); a_stats = XInternAtom(d, "_KROX_STATS", False); a_boot = XInternAtom(d, "_KROX_BOOT", False);
    char nm[32]; snprintf(nm, sizeof nm, "_NET_WM_CM_S%d", scr); Atom cm = XInternAtom(d, nm, False);
    for (int i = 0; i < 60 && XGetSelectionOwner(d, cm); i++) usleep(5000);      /* the screen may still be cleaning up after one that crashed */
    if (XGetSelectionOwner(d, cm)) { fputs("krox-comp: another one is running\n", stderr); return 1; }
    owner = XCreateSimpleWindow(d, root, -5, -5, 1, 1, 0, 0, 0); XSetSelectionOwner(d, cm, owner, CurrentTime);
    struct sigaction sa = { .sa_handler = term }; sigaction(SIGTERM, &sa, NULL); sigaction(SIGINT, &sa, NULL);
    look(); XGrabServer(d); XSelectInput(d, root, SubstructureNotifyMask | StructureNotifyMask | PropertyChangeMask); XCompositeRedirectSubwindows(d, root, CompositeRedirectManual);
    overlay = XCompositeGetOverlayWindow(d, root); XserverRegion none = XFixesCreateRegion(d, NULL, 0); XFixesSetWindowShapeRegion(d, overlay, ShapeInput, 0, 0, none); XFixesDestroyRegion(d, none);
    dirty = XFixesCreateRegion(d, NULL, 0); beat_init(); make_shadow(); make_corners(); make_back(); get_wall(); { long v[4]; if (!prop4(root, a_boot, v)) { v[0] = 1; XChangeProperty(d, root, a_boot, XA_CARDINAL, 32, PropModeReplace, (unsigned char *)v, 1); if (animate) boot = -1; } if (prop4(root, a_hud, v) && v[0]) { st.on = true; st.since = now(); watch_input(true); } }
    Window q, p, *k = NULL; unsigned n = 0; if (XQueryTree(d, root, &q, &p, &k, &n)) { for (unsigned i = 0; i < n; i++) add_win(k[i], true); if (k) XFree(k); }
    XUngrabServer(d); all(); double last = 0; bool said = false;
    while (!quit) {
        while (XPending(d)) { XEvent ev; XNextEvent(d, &ev); handle(&ev); }
        double t = now(); bool moving = false;
        for (W *w = top, *nx; w; w = nx) { nx = w->below; if (!w->kind) continue; if (t - w->t0 >= w->len) finish(w); else { double o; add(at(w, t, &o)); add(at(w, last, &o)); moving = true; } }
        if (boot < 0 && wallpic) { boot = t; }
        if (boot > 0) { if (t - boot > 720) boot = 0; all(); moving = true; }
        check_direct();
        double wait = -1; if (any && !direct) { if (beat_now(t, last, &wait)) {
            paint(); last = t; wait = moving ? 1000 / 60. : -1; if (!said) { said = true; XSync(d, False); guard_join("krox-comp"); }
            if (st.on) { XSync(d, False); double e = now(), f = e - t; st.frames++; st.sum += f; if (f > st.max) st.max = f; if (st.input > 0) { double l = e - st.input; if (l >= 0 && l < 2000) { st.lat += l; st.inputs++; if (l > st.latmax) st.latmax = l; } st.input = 0; } } }
 } else if (direct) { any = false; XFixesSetRegion(d, dirty, NULL, 0); }
        if (st.input > 0 && !any && t - st.input > 40) st.input = 0;      /* that movement changed nothing on the screen */
        if (st.on) { publish(t); if (wait < 0) wait = 500; }
        XSync(d, False); if (XPending(d)) continue;
        struct pollfd f[2] = { { ConnectionNumber(d), POLLIN, 0 }, { gd_fd, POLLIN, 0 } }; struct timespec ts = { 0, (long)(fmin(fmax(wait, .05), 900) * 1e6) }; if (moving && wait < 0) ts.tv_nsec = 16000000; if (wait < 0 && !moving && guard_lost()) { ts.tv_nsec = 200000000; wait = 200; } ppoll(f, 2, wait >= 0 || moving ? &ts : NULL, NULL); if (f[1].revents) guard_read(); guard_again();
    }
    guard_bye();
    XCompositeUnredirectSubwindows(d, root, CompositeRedirectManual); XCompositeReleaseOverlayWindow(d, root); XSync(d, False); return 0;
}
