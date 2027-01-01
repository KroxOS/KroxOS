/* The clipboard has a keeper. X lets every program read it at any time; here the shell takes over whatever is copied and hands it
   out itself: to the app whose window is active, to the programs of the desktop, and to those that were allowed. Others get
   nothing, and the radar shows it. What was copied also survives the program it came from.
   Between the copy and the takeover there is a moment (one round of questions) in which the first owner still answers itself. */
#include <X11/Xlib-xcb.h>
#include <X11/extensions/Xfixes.h>
#include <sys/uio.h>
#include <xcb/xcbext.h>
enum { CMAX = 32 << 20, CT = 24, CPART = 200000 };
typedef struct { Atom t, type; int fmt; unsigned char *d; size_t n; } CItem; static CItem cit[CT]; static int ncit;
typedef struct { Window w; Atom p, type; int fmt; unsigned char *d; size_t n, at; double t; } CSend; static CSend csend[8];
static Window cw; static Atom c_clip, c_targets, c_incr, c_stamp, c_multi, c_my, c_pair; static int cfix; static Time ctime_, cown;
static xcb_extension_t cres = { "X-Resource", 0 };
/* Which process a window belongs to; the server knows it from the connection, the program cannot make it up. */
static int clip_pid(Window w) {
    xcb_connection_t *x = XGetXCBConnection(d); const xcb_query_extension_reply_t *e = xcb_get_extension_data(x, &cres); if (!e || !e->present) return 0; struct { unsigned char op, minor; unsigned short len; unsigned n, client, mask; } q = { 0, 4, 0, 1, (unsigned)w, 2 }; struct iovec v[4] = { { 0 }, { 0 }, { &q, sizeof q }, { 0 } }; xcb_protocol_request_t r = { 1, &cres, 4, 0 };
    unsigned seq = xcb_send_request(x, XCB_REQUEST_CHECKED, v + 2, &r); xcb_generic_error_t *er = NULL; unsigned *a = xcb_wait_for_reply(x, seq, &er); int pid = 0; if (er) free(er); if (a) { if (a[2] >= 1 && a[1] >= 4 && a[10] >= 4) pid = (int)a[11]; free(a); } return pid;
}
/* The name the guard gave it; empty for the desktop itself and what was started outside of it. */
static void clip_app(int pid, char *o, size_t n) { *o = 0; if (pid <= 1) return; if (box_krox()) { char p[64], b[2048]; snprintf(p, sizeof p, "/proc/%d/krox", pid); if (box_get(p, b, sizeof b) > 0) { char *s = strstr(b, "\napp "); if (s) snprintf(o, n, "%.*s", (int)strcspn(s + 5, "\n"), s + 5); } return; } char g[1100]; if (!box_dir(pid, g, sizeof g) || !box_is_app(g)) return; ssize_t k = getxattr(g, "user.krox.app", o, n - 1); o[k > 0 ? k : 0] = 0; }
static bool clip_may(Window w, char *app, size_t n, int *pid) {
    *pid = clip_pid(w); clip_app(*pid, app, n); if (!*app || !strncmp(app, "krox-", 5)) return true; for (int i = 0; i < nwin; i++) if (wins[i].w == active) { char a[64]; if (wins[i].pid == *pid) return true; clip_app(wins[i].pid, a, sizeof a); if (!strcmp(a, app)) return true; }
    char p[300], l[300], a[64], k[100]; int v; snprintf(p, sizeof p, "%s/.config/krox/rights", getenv("HOME")); FILE *f = fopen(p, "re"); bool ok = false; while (f && fgets(l, sizeof l, f)) if (sscanf(l, "%63[^\t]\t%99[^\t]\t%d", a, k, &v) == 3 && !strcmp(a, app) && !strcmp(k, "clip")) ok = v; if (f) fclose(f); return ok;
}
static void clip_free(void) { for (int i = 0; i < ncit; i++) free(cit[i].d); ncit = 0; for (int i = 0; i < 8; i++) if (csend[i].w) { free(csend[i].d); csend[i].w = 0; } }
static Bool clip_is(Display *dp, XEvent *e, XPointer u) { (void)dp; int k = *(int *)u; return k == SelectionNotify ? e->type == SelectionNotify && e->xselection.requestor == cw : e->type == PropertyNotify && e->xproperty.window == cw && e->xproperty.atom == c_my && e->xproperty.state == PropertyNewValue; }
static bool clip_wait(int kind, XEvent *e, double till) { XFlush(d); while (!XCheckIfEvent(d, e, clip_is, (XPointer)&kind)) { double left = till - now_ms(); if (left <= 0) return false; struct pollfd p = { ConnectionNumber(d), POLLIN, 0 }; poll(&p, 1, (int)left + 1); } return true; }
static unsigned char *clip_take(Atom *type, int *fmt, size_t *n) { unsigned long k, left; unsigned char *v = NULL; if (XGetWindowProperty(d, cw, c_my, 0, CMAX / 4, True, AnyPropertyType, type, fmt, &k, &left, &v) != Success || !*type) { if (v) XFree(v); return NULL; } *n = k * (size_t)(*fmt == 32 ? sizeof(long) : *fmt / 8); unsigned char *r = malloc(*n + 1); if (r) { memcpy(r, v, *n); r[*n] = 0; } XFree(v); return r; }
static double clip_end;      /* parts that keep coming get more time, up to here */
static unsigned char *clip_ask(Atom t, Atom *type, int *fmt, size_t *n, double till) {
    XEvent e; XDeleteProperty(d, cw, c_my); XConvertSelection(d, c_clip, t, c_my, cw, ctime_); if (!clip_wait(SelectionNotify, &e, till) || !e.xselection.property) return NULL; int k = PropertyNotify; while (XCheckIfEvent(d, &e, clip_is, (XPointer)&k)) {} unsigned char *v = clip_take(type, fmt, n); if (!v || *type != c_incr) return v;
    free(v); v = NULL; size_t all = 0; for (;;) { if (!clip_wait(PropertyNotify, &e, till)) { free(v); return NULL; } if (till < now_ms() + 300 && now_ms() < clip_end) till = now_ms() + 300; size_t m; unsigned char *q = clip_take(type, fmt, &m); if (!q) continue; if (!m) { free(q); *n = all; return v ? v : calloc(1, 1); } unsigned char *z = all + m > CMAX ? NULL : realloc(v, all + m + 1); if (!z) { free(q); free(v); return NULL; } v = z; memcpy(v + all, q, m); all += m; free(q); }
}
/* Somebody copied something: we ask for all of it and become the owner. */
static void clip_grab(XFixesSelectionNotifyEvent *e) {
    if (e->owner == cw || !e->owner || e->selection != c_clip) return; char app[64]; int pid; ctime_ = e->selection_timestamp; double till = now_ms() + 400; clip_end = now_ms() + 1500; Atom u8 = XInternAtom(d, "UTF8_STRING", False), al[2] = { XInternAtom(d, "text/plain;charset=utf-8", False), XInternAtom(d, "text/plain", False) }; bool has8 = false; Atom ty; int f; size_t n; unsigned char *v = clip_ask(c_targets, &ty, &f, &n, till); if (!v || f != 32) { free(v); return; }
    clip_free(); size_t sum = 0; bool whole = true; long *a = (long *)(void *)v; for (size_t i = 0; i < n / sizeof(long); i++) has8 |= (Atom)a[i] == u8; for (size_t i = 0; i < n / sizeof(long) && ncit < CT; i++) { Atom t = (Atom)a[i]; if (t == c_targets || t == c_stamp || t == c_multi || !t) continue; char *nm = XGetAtomName(d, t); bool skip = !nm || !strcmp(nm, "SAVE_TARGETS") || !strcmp(nm, "DELETE") || !strcmp(nm, "INSERT_SELECTION") || !strcmp(nm, "INSERT_PROPERTY") || (!strncmp(nm, "image/", 6) && strcmp(nm, "image/png")) || (has8 && (!strcmp(nm, "STRING") || !strcmp(nm, "TEXT") || !strcmp(nm, "COMPOUND_TEXT") || t == al[0] || t == al[1])); if (nm) XFree(nm); if (skip) continue; CItem *c = &cit[ncit]; if (!(c->d = clip_ask(t, &c->type, &c->fmt, &c->n, till))) { if (now_ms() > till) { whole = false; break; } continue; } if (now_ms() + 300 > till) till = now_ms() + 300; c->t = t; sum += c->n; ncit++; if (sum > CMAX) { whole = false; break; } }
    free(v); if (!ncit || !whole || XGetSelectionOwner(d, c_clip) != e->owner) { clip_free(); return; }      /* too much or too slow: it stays with its owner */
    (void)app; (void)pid; cown = ctime_; XSetSelectionOwner(d, c_clip, cw, ctime_);
}
static bool clip_put(Window w, Atom p, Atom t) {
    if (t == c_targets) { long a[CT + 5]; int n = 0; a[n++] = (long)c_targets; a[n++] = (long)c_stamp; a[n++] = (long)c_multi; for (int i = 0; i < ncit; i++) a[n++] = (long)cit[i].t; for (int i = 0; i < ncit; i++) if (cit[i].t == XInternAtom(d, "UTF8_STRING", False)) { a[n++] = (long)XInternAtom(d, "text/plain;charset=utf-8", False); a[n++] = (long)XInternAtom(d, "text/plain", False); } XChangeProperty(d, w, p, XA_ATOM, 32, PropModeReplace, (unsigned char *)a, n); return true; }
    { static Atom u8, al[2]; if (!u8) { u8 = XInternAtom(d, "UTF8_STRING", False); al[0] = XInternAtom(d, "text/plain;charset=utf-8", False); al[1] = XInternAtom(d, "text/plain", False); } bool same = false; for (int i = 0; i < ncit; i++) same |= cit[i].t == t; if (!same && (t == al[0] || t == al[1])) t = u8; }      /* the same bytes under other names */
    if (t == c_stamp) { long s = (long)cown; XChangeProperty(d, w, p, XA_INTEGER, 32, PropModeReplace, (unsigned char *)&s, 1); return true; }
    for (int i = 0; i < ncit; i++) if (cit[i].t == t) { CItem *c = &cit[i]; int unit = c->fmt == 32 ? (int)sizeof(long) : c->fmt / 8; if (c->n <= CPART) { XChangeProperty(d, w, p, c->type, c->fmt, PropModeReplace, c->d, (int)(c->n / (size_t)unit)); return true; }
        for (int k = 0; k < 8; k++) if (csend[k].w && now_ms() - csend[k].t > 10000) { free(csend[k].d); csend[k].w = 0; } for (int k = 0; k < 8; k++) if (!csend[k].w) { CSend *s = &csend[k]; *s = (CSend){ w, p, c->type, c->fmt, malloc(c->n), c->n, 0, now_ms() }; if (!s->d) { s->w = 0; return false; } memcpy(s->d, c->d, c->n); long z = (long)c->n; XSelectInput(d, w, PropertyChangeMask); XChangeProperty(d, w, p, c_incr, 32, PropModeReplace, (unsigned char *)&z, 1); return true; } return false; }
    return false;
}
static void clip_more(XPropertyEvent *e) { for (int k = 0; k < 8; k++) if (csend[k].w == e->window && csend[k].p == e->atom && e->state == PropertyDelete) { CSend *s = &csend[k]; int unit = s->fmt == 32 ? (int)sizeof(long) : s->fmt / 8; size_t m = s->n - s->at > (size_t)CPART ? (size_t)CPART : s->n - s->at; m -= m % (size_t)unit; XChangeProperty(d, s->w, s->p, s->type, s->fmt, PropModeReplace, s->d + s->at, (int)(m / (size_t)unit)); s->at += m; s->t = now_ms(); if (!m) { XSelectInput(d, s->w, 0); free(s->d); s->w = 0; } } }
static void clip_give(XSelectionRequestEvent *q) {
    XEvent r = { 0 }; r.xselection.type = SelectionNotify; r.xselection.requestor = q->requestor; r.xselection.selection = q->selection; r.xselection.target = q->target; r.xselection.time = q->time; Atom p = q->property ? q->property : q->target; char app[64]; int pid = 0;
    if (q->selection == c_clip && ncit) { if (!clip_may(q->requestor, app, sizeof app, &pid)) { static double last; static char la[64]; if (strcmp(la, app) || now_ms() - last > 2000) { snprintf(la, sizeof la, "%s", app); last = now_ms(); guard_say("clip\t%d\t%s\n", pid, app); } }
        else if (q->target == c_multi && q->property) { unsigned long n; long *a = (long *)prop(q->requestor, p, c_pair, 32, &n); if (a) { for (unsigned long i = 0; i + 1 < n; i += 2) if (!clip_put(q->requestor, (Atom)a[i + 1], (Atom)a[i])) a[i + 1] = None; XChangeProperty(d, q->requestor, p, c_pair, 32, PropModeReplace, (unsigned char *)a, (int)n); XFree(a); r.xselection.property = p; } }
        else if (clip_put(q->requestor, p, q->target)) r.xselection.property = p; }
    XSendEvent(d, q->requestor, False, 0, &r);
}
static void clip_init(void) {
    int er; cfix = -1000; if (!XFixesQueryExtension(d, &cfix, &er)) return; int a = 5, b = 0; XFixesQueryVersion(d, &a, &b); { int q[2] = { 1, 2 }; struct { unsigned char op, minor; unsigned short len; unsigned char ma, mi; unsigned short pad; } v = { 0, 0, 0, (unsigned char)q[0], (unsigned char)q[1], 0 }; struct iovec io[4] = { { 0 }, { 0 }, { &v, sizeof v }, { 0 } }; xcb_protocol_request_t r = { 1, &cres, 0, 0 }; xcb_connection_t *x = XGetXCBConnection(d); const xcb_query_extension_reply_t *e = xcb_get_extension_data(x, &cres); if (e && e->present) { xcb_generic_error_t *ee = NULL; void *z = xcb_wait_for_reply(x, xcb_send_request(x, XCB_REQUEST_CHECKED, io + 2, &r), &ee); free(z); free(ee); } }
    c_clip = XInternAtom(d, "CLIPBOARD", False); c_targets = XInternAtom(d, "TARGETS", False); c_incr = XInternAtom(d, "INCR", False); c_stamp = XInternAtom(d, "TIMESTAMP", False); c_multi = XInternAtom(d, "MULTIPLE", False); c_my = XInternAtom(d, "_KROX_CLIP", False); c_pair = XInternAtom(d, "ATOM_PAIR", False);
    cw = XCreateSimpleWindow(d, root, -9, -9, 1, 1, 0, 0, 0); XSelectInput(d, cw, PropertyChangeMask); XFixesSelectSelectionInput(d, root, c_clip, XFixesSetSelectionOwnerNotifyMask);
    Window o = XGetSelectionOwner(d, c_clip); if (o) { XFixesSelectionNotifyEvent e = { .owner = o, .selection = c_clip, .selection_timestamp = CurrentTime }; clip_grab(&e); }
}
static bool clip_event(XEvent *e) {
    if (e->type == cfix + XFixesSelectionNotify) { clip_grab((XFixesSelectionNotifyEvent *)e); return true; } if (e->type == SelectionRequest && e->xselectionrequest.owner == cw) { clip_give(&e->xselectionrequest); return true; } if (e->type == SelectionClear && e->xselectionclear.window == cw) return true; if (e->type == SelectionNotify) return true;
    if (e->type == PropertyNotify) { for (int k = 0; k < 8; k++) if (csend[k].w == e->xproperty.window) { clip_more(&e->xproperty); return true; } if (e->xproperty.window == cw) return true; } return false;
}
