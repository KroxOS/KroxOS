#include "shell.h"
#include "icons.h"
#include "facts.h"
#include "apps.h"
#include "stats.h"
#include "desk.h"
#include "find.h"
#include "dock.h"
#include "topbar.h"
#include "palette.h"
#include "clip.h"
#include "centre.h"
static int on_xerror(Display *p, XErrorEvent *e) { (void)p; (void)e; return 0; }
static void on_term(int s) { (void)s; quit = 1; }

static void read_wins(void) {
    static Win old[MAXWIN]; int nold = nwin; memcpy(old, wins, sizeof old); unsigned long n; Window *v = (Window *)prop(root, a_list, XA_WINDOW, 32, &n); nwin = 0;
    for (unsigned long i = 0; i < n && nwin < MAXWIN; i++) {
        unsigned long k; bool skip = false; Win *w = &wins[nwin]; memset(w, 0, sizeof *w); w->w = v[i]; Atom *s = (Atom *)prop(v[i], a_state, XA_ATOM, 32, &k); for (unsigned long j = 0; j < k; j++) { skip |= s[j] == a_skip; w->hidden |= s[j] == a_hidden; w->urgent |= s[j] == a_attn; } if (s) XFree(s);
        if (skip) continue; bool had = false; for (int j = 0; j < nold; j++) if (old[j].w == v[i]) { w->icon = old[j].icon; w->pid = old[j].pid; memcpy(w->cls, old[j].cls, sizeof w->cls); old[j].icon = NULL; had = true; }
        if (!had) { XSelectInput(d, v[i], PropertyChangeMask); w->icon = win_icon(v[i]); w->pid = (int)prop1(v[i], a_pid, 0); XClassHint h = { 0 }; if (XGetClassHint(d, v[i], &h)) { cls_low(w->cls, sizeof w->cls, h.res_class && strcasecmp(h.res_class, "wine") ? h.res_class : h.res_name ? h.res_name : ""); if (h.res_name) XFree(h.res_name); if (h.res_class) XFree(h.res_class); } }
        w->desk = (int)prop1(v[i], a_wdesk, 0); w->box = box_info(w->pid); char *t = (char *)prop(v[i], a_name, a_utf8, 8, &k);
        if (t) { snprintf(w->title, sizeof w->title, "%s", t); XFree(t); } else { XTextProperty tp; char **l = NULL; int c = 0; if (XGetWMName(d, v[i], &tp) && tp.value) { if (Xutf8TextPropertyToTextList(d, &tp, &l, &c) >= 0 && c > 0 && l) snprintf(w->title, sizeof w->title, "%s", l[0]); if (l) XFreeStringList(l); XFree(tp.value); } }
        utf8_fix(w->title); if (!w->title[0]) strcpy(w->title, "Untitled"); nwin++;
    }
    for (int j = 0; j < nold; j++) if (old[j].icon) cairo_surface_destroy(old[j].icon);
    if (v) XFree(v);
    Window *a = (Window *)prop(root, a_active, XA_WINDOW, 32, &n); active = a ? *a : None; if (a) XFree(a); dock_items();
}
static void desk_click(XButtonEvent *e) {
    static Time last; static int which = -1; int i = desk_at(e->x_root, e->y_root); if (e->button == 3) { spawn("exec krox-settings look"); return; } if (e->button != 1) return;
    if (i >= 0 && i == which && e->time - last < 450) { last = 0; which = dsel = -1; touch_item(i); if (items[i].exec[0]) spawn(items[i].exec); return; }
    last = e->time; which = i; if (dsel != i) { int o = dsel; dsel = i; touch_item(o); touch_item(i); }
}
static void struts(Window w, bool top, int h) {
    long H = DisplayHeight(d, scr), s[12] = { 0 }; if (top) { s[2] = my + h; s[8] = mx; s[9] = mx + mw - 1; } else { s[3] = H - (my + mh) + h; s[10] = mx; s[11] = mx + mw - 1; }
    XChangeProperty(d, w, a_strutp, XA_CARDINAL, 32, PropModeReplace, (unsigned char *)s, 12); XChangeProperty(d, w, a_strut, XA_CARDINAL, 32, PropModeReplace, (unsigned char *)s, 4);
}
/* In zen the bar and the dock are gone, and so are messages: they wait. The mouse at the upper edge brings the bar back for as long as it stays there. */
static Window edge; static bool peek;
static void peek_set(bool on) { if (peek == on) return; peek = on; if (on) struts(bar.w, true, 0); pane_show(&bar, on); if (on) { XRaiseWindow(d, bar.w); draw_bar(); } }
static void panels(void) {
    bool on = mode_ != 2; if (peek) { peek = false; if (on) pane_show(&bar, false); } if (on) struts(bar.w, true, TOPH); if (on) { din = (Spring){ .9, 0 }; dock_t = now_ms(); } pane_show(&bar, on); pane_show(&dock, on);
    if (!on) { pane_show(&ctl, false); pane_show(&msg, false); XMapRaised(d, edge); zen_hint = true; say_first("Zen", "To leave: Windows key + M, or the mouse to the upper edge"); } else { XUnmapWindow(d, edge); if (zen_hint) { zen_hint = false; note_next(); } note_place(); }
}
static void arrange(void) {
    int n = 0; mx = my = 0; mw = DisplayWidth(d, scr); mh = DisplayHeight(d, scr); XRRMonitorInfo *m = XRRGetMonitors(d, root, True, &n);
    if (m && n > 0 && m[0].width > 0) { int b = 0; for (int i = 0; i < n; i++) if (m[i].primary) b = i; mx = m[b].x; my = m[b].y; mw = m[b].width; mh = m[b].height; } if (m) XRRFreeMonitors(m);
    pane_at(&bar, mx, my, mw, TOPH); int w = mw < 1200 ? mw : 1200; pane_at(&dock, mx + (mw - w) / 2, my + mh - DOCKH - UP_, w, DOCKH + UP_); struts(bar.w, true, TOPH); struts(dock.w, false, DOCKH); if (hud_on) { hud.up = false; hud_set(true); }
    XMoveResizeWindow(d, edge, mx, my, (unsigned)mw, 2); XMoveResizeWindow(d, desk, 0, 0, (unsigned)DisplayWidth(d, scr), (unsigned)DisplayHeight(d, scr)); paint_bg();
}
int main(void) {
    setlocale(LC_ALL, ""); ui_load(); if (!(d = XOpenDisplay(NULL))) { fputs("krox-bar: no display\n", stderr); return 1; }
    fcntl(ConnectionNumber(d), F_SETFD, FD_CLOEXEC); XSetErrorHandler(on_xerror); signal(SIGCHLD, SIG_IGN); signal(SIGPIPE, SIG_IGN); setpriority(PRIO_PROCESS, 0, -5); struct sigaction sa = { .sa_handler = on_term }; sigaction(SIGTERM, &sa, NULL);
    scr = DefaultScreen(d); root = RootWindow(d, scr); XVisualInfo vi; if (XMatchVisualInfo(d, scr, 32, TrueColor, &vi)) { vis = vi.visual; depth = 32; } else { vis = DefaultVisual(d, scr); depth = DefaultDepth(d, scr); } cmap = XCreateColormap(d, root, vis, AllocNone);
    struct { Atom *a; const char *n; } at[] = { { &a_list, "_NET_CLIENT_LIST" }, { &a_active, "_NET_ACTIVE_WINDOW" }, { &a_name, "_NET_WM_NAME" }, { &a_utf8, "UTF8_STRING" }, { &a_state, "_NET_WM_STATE" }, { &a_hidden, "_NET_WM_STATE_HIDDEN" }, { &a_attn, "_NET_WM_STATE_DEMANDS_ATTENTION" }, { &a_skip, "_NET_WM_STATE_SKIP_TASKBAR" }, { &a_launch, "_KROX_LAUNCHER" }, { &a_close, "_NET_CLOSE_WINDOW" }, { &a_type, "_NET_WM_WINDOW_TYPE" }, { &a_dock, "_NET_WM_WINDOW_TYPE_DOCK" }, { &a_strut, "_NET_WM_STRUT" }, { &a_strutp, "_NET_WM_STRUT_PARTIAL" }, { &a_change, "WM_CHANGE_STATE" }, { &a_look, "_KROX_LOOK" }, { &a_geo, "_NET_WM_ICON_GEOMETRY" }, { &a_icon, "_NET_WM_ICON" }, { &a_desktop, "_NET_WM_WINDOW_TYPE_DESKTOP" }, { &a_xroot, "_XROOTPMAP_ID" }, { &a_mode, "_KROX_MODE" }, { &a_do, "_KROX_DO" }, { &a_cur, "_NET_CURRENT_DESKTOP" }, { &a_wdesk, "_NET_WM_DESKTOP" }, { &a_pid, "_NET_WM_PID" }, { &a_box, "_KROX_BOX" }, { &a_hud, "_KROX_HUD" }, { &a_stats, "_KROX_STATS" }, { &a_say, "_KROX_SAY" }, { &a_cls, "WM_CLASS" } };
    for (size_t i = 0; i < sizeof at / sizeof *at; i++) *at[i].a = XInternAtom(d, at[i].n, False);
    XSelectInput(d, root, PropertyChangeMask | StructureNotifyMask); int e1; if (!XRRQueryExtension(d, &rr_base, &e1)) rr_base = -1000; else XRRSelectInput(d, root, RRScreenChangeNotifyMask);
    int op, er, ma = 1, mi = 0; if (!XkbQueryExtension(d, &op, &xkb_base, &er, &ma, &mi)) xkb_base = -1000; else XkbSelectEventDetails(d, XkbUseCoreKbd, XkbStateNotify, XkbGroupStateMask, XkbGroupStateMask);
    desk = XCreateSimpleWindow(d, root, 0, 0, 100, 100, 0, 0, 0); XSelectInput(d, desk, ButtonPressMask | PointerMotionMask | LeaveWindowMask); XStoreName(d, desk, "KroxDesk"); XChangeProperty(d, desk, a_type, XA_ATOM, 32, PropModeReplace, (unsigned char *)&a_desktop, 1); load_apps(); read_desk();
    char dd[600]; snprintf(dd, sizeof dd, "%s/Desktop", getenv("HOME") ? getenv("HOME") : ""); int ino = inotify_init1(IN_NONBLOCK | IN_CLOEXEC); if (ino >= 0) inotify_add_watch(ino, dd, IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO);
    { XSetWindowAttributes at2 = { .override_redirect = True, .event_mask = EnterWindowMask }; edge = XCreateWindow(d, root, 0, 0, 100, 2, 0, 0, InputOnly, CopyFromParent, CWOverrideRedirect | CWEventMask, &at2); }
    long mouse = ButtonPressMask | ButtonReleaseMask | PointerMotionMask | LeaveWindowMask; pane_make(&bar, false, mouse, "KroxBar"); pane_make(&dock, false, mouse, "KroxDock"); pane_make(&pal, true, mouse | KeyPressMask, "KroxPalette"); pane_make(&ctl, true, mouse, "KroxCentre"); pane_make(&hud, true, 0, "KroxHud"); pane_make(&msg, true, ButtonPressMask, "KroxNote");
    XShapeCombineRectangles(d, hud.w, ShapeInput, 0, 0, NULL, 0, ShapeSet, 0); XChangeProperty(d, bar.w, a_type, XA_ATOM, 32, PropModeReplace, (unsigned char *)&a_dock, 1); XChangeProperty(d, dock.w, a_type, XA_ATOM, 32, PropModeReplace, (unsigned char *)&a_dock, 1);
    if (pipe2(idx_pipe, O_NONBLOCK | O_CLOEXEC)) return 1; mode_ = (int)prop1(root, a_mode, 0); desk_ = (int)prop1(root, a_cur, 0); { struct utsname un; sound = !access("/usr/bin/wpctl", X_OK) && !uname(&un) && (strcmp(un.sysname, "Krox") || !access("/dev/krox-volume", W_OK)); }
    arrange(); XMapWindow(d, desk); read_wins(); look_around(); radar_read(); panels(); if (prop1(root, a_hud, 0)) hud_set(true); idx_refresh();
    clip_init();
    long tick = 0; bool dirty = true, db = true, dc = false, dp = false, said = false; double hud_t = 0; time_t radar_m = 0;
    while (!quit) {
        while (XPending(d)) {
            XEvent e; XNextEvent(d, &e);
            if (clip_event(&e)) continue;
            if (e.type == EnterNotify && e.xcrossing.window == edge) { if (mode_ == 2) peek_set(true); continue; }
            if (peek && e.type == LeaveNotify && e.xcrossing.window == bar.w && e.xcrossing.y_root >= my + TOPH - 1) { peek_set(false); continue; }
            if (e.type == Expose) { dirty = true; dc = dp = true; }
            else if (e.type == PropertyNotify) {
                Atom p = e.xproperty.atom; Window w = e.xproperty.window;
                if (w == root && p == a_look) { ui_load(); load_apps(); fact.clock[0] = 0; look_around(); paint_bg(); dock_items(); dirty = dc = dp = true; }
                else if (w == root && p == a_mode) { mode_ = (int)prop1(root, a_mode, 0); panels(); dirty = dc = true; } else if (w == root && p == a_cur) { desk_ = (int)prop1(root, a_cur, 0); db = true; }
                else if (w == root && p == a_box) { for (int i = 0; i < nwin; i++) wins[i].box = box_info(wins[i].pid); dock_items(); dirty = true; if (ctl.up) { ctl_read = 0; dc = true; } }
                else if (w == root && p == a_stats) draw_hud();
                else if (w == root && p == a_say && e.xproperty.state == PropertyNewValue) { unsigned long n; char *v = (char *)prop(root, a_say, a_utf8, 8, &n); if (v) { XDeleteProperty(d, root, a_say); char *q[4] = { v, "", "", "" }, *s = v; for (int i = 1; i < 4; i++) { s = strchr(s, '\n'); if (!s) break; *s++ = 0; q[i] = s; } utf8_fix(v); say(T(q[0]), T(q[1]), T(q[2]), q[3]); XFree(v); } }
                if (p == a_icon) for (int i = 0; i < nwin; i++) if (wins[i].w == w) { if (wins[i].icon) cairo_surface_destroy(wins[i].icon); wins[i].icon = win_icon(wins[i].w); dock_items(); dirty = true; }
                if (p == a_list || p == a_active || p == a_state || p == a_name || p == XA_WM_NAME || p == a_wdesk) { read_wins(); dirty = true; }
            } else if (e.type == ButtonPress || e.type == ButtonRelease) {
                XButtonEvent *b = &e.xbutton; bool dn = e.type == ButtonPress; if (pal.up) { if (dn) { if (b->button == 4 || b->button == 5) { if (nrow) psel = (psel + (b->button == 4 ? nrow - 1 : 1)) % nrow; } else { int i = pal_row(b->x, b->y), p = pal_power(b->x, b->y); if (p && pw_arm == p) { pal_close(); spawn(p == 2 ? "exec systemctl poweroff" : "exec systemctl reboot"); } else if (p) pw_arm = p; else if (i >= 0) pal_go(i); else if (b->x < 0 || b->x > PW || b->y < 0 || b->y > pal.H) pal_close(); } dp = true; } }
                else if (b->window == bar.w) { if (dn) bar_click(b); db = true; dc = ctl.up; } else if (b->window == dock.w) { if (dn) dock_click(b); dock_t = now_ms(); dirty = true; } else if (b->window == ctl.w) { ctl_click(b, dn); dc = true; } else if (b->window == msg.w) { if (dn) { if (note_[0].button[0] && b->x > 230) spawn(note_[0].cmd); note_next(); } } else if (b->window == desk && dn) { if (ctl.up) { pane_show(&ctl, false); db = true; } desk_click(b); }
            } else if (e.type == MotionNotify) {
                Window w = e.xmotion.window; if (pal.up) { int i = pal_row(e.xmotion.x, e.xmotion.y); if (i >= 0 && i != psel) { psel = i; dp = true; } } else if (w == desk) { while (XCheckTypedWindowEvent(d, desk, MotionNotify, &e)) {} int i = desk_at(e.xmotion.x_root, e.xmotion.y_root); if (i != dhover) { int o = dhover; dhover = i; touch_item(o); touch_item(i); } }
                else if (w == bar.w) { static time_t asked; if (sound && time(NULL) - asked > 3) { asked = time(NULL); vol_ask(); } Hot *h = hot_at(&bh, e.xmotion.x, e.xmotion.y); int id = h ? h->id : -1, a = h ? h->arg : 0; if (id != bhover || a != bharg) { bhover = id; bharg = a; db = true; } }
                else if (w == dock.w) { int i = dock_at(e.xmotion.x); dmx = e.xmotion.x; if (i != dh_) { dh_ = i; if (now_ms() - dock_t > 60) dock_t = now_ms(); dirty = true; } } else if (w == ctl.w) { int a = ch_id, b = ch_arg; ctl_move(&e.xmotion); dc |= drag_id || a != ch_id || b != ch_arg; }
            } else if (e.type == LeaveNotify) { Window w = e.xcrossing.window; if (w == desk && dhover >= 0) { int o = dhover; dhover = -1; touch_item(o); } if (w == bar.w && bhover >= 0) { bhover = -1; db = true; } if (w == dock.w && dh_ >= 0 && e.xcrossing.mode == NotifyNormal) { dh_ = -1; if (now_ms() - dock_t > 60) dock_t = now_ms(); dirty = true; } if (w == ctl.w && ch_id) { ch_id = 0; dc = true; } }
            else if (e.type == KeyPress) { if (pal.up) { pal_key(&e.xkey); dp = true; } }
            else if (e.type == ClientMessage) { Atom m = e.xclient.message_type; long a = e.xclient.data.l[0]; if (m == a_launch || (m == a_do && a == 1)) { pal_open(""); dp = true; } else if (m == a_do && a == 2) hud_set(!hud_on); else if (m == a_do && a == 3) { ctl_open((int)e.xclient.data.l[1]); dc = true; } }
            else if (e.type == MappingNotify) XRefreshKeyboardMapping(&e.xmapping); else if (e.type == rr_base + RRScreenChangeNotify) { XRRUpdateConfiguration(&e); pal_close(); pane_show(&ctl, false); arrange(); dirty = true; } else if (e.type == xkb_base) db = true;
        }
        static bool ad, ap, ac, an; if (dirty || db) draw_bar(); if (dirty || ad) ad = draw_dock(); if (dp || ap) ap = draw_pal(); double t = now_ms(); if (ctl.up && t - ctl_read > 1000) dc = true; if (dc || ac) ac = draw_ctl(); if (nnote && t > note_[0].till) note_next(); if (an || (nnote && msg.up && nin.x == 0)) an = draw_note(); if (hud.up && t - hud_t > 500) { hud_t = t; if (!ctl.up) read_cores(); draw_hud(); }
        if (an == false && nnote && nin.x < 1 && msg.up) an = true; dirty = db = dp = dc = false; XFlush(d); if (XPending(d)) continue; bool moving = ad || ap || ac || an;
        if (!said) { said = true; XSync(d, False); guard_join("krox-bar"); } struct pollfd f[5] = { { ConnectionNumber(d), POLLIN, 0 }, { volfd, POLLIN, 0 }, { ino, POLLIN, 0 }, { idx_pipe[0], POLLIN, 0 }, { gd_fd, POLLIN, 0 } };
        /* the next look: five seconds on, or right at the full minute for the clock; while something moves, the next picture */
        struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts); int left = 60000 - (int)((ts.tv_sec % 60) * 1000 + ts.tv_nsec / 1000000) + 5, wait = left < 5000 ? left : 5000; if (hud.up && wait > 500) wait = 500; if (ctl.up && wait > 500) wait = 500; if (nnote && msg.up) { int q = (int)(note_[0].till - t) + 5; if (q < wait) wait = q < 0 ? 0 : q; } if (moving) wait = 15;
        if (guard_lost() && wait > 200) wait = 200; int r = poll(f, 5, wait); if (f[4].revents) guard_read(); guard_again(); if (f[2].revents & POLLIN) { char junk[4096]; while (read(ino, junk, sizeof junk) > 0) {} read_desk(); dsel = dhover = -1; paint_wall(); } if (f[3].revents & POLLIN) { idx_take(); if (pal.up) { pal_filter(); dp = true; } }
        if (volfd >= 0 && f[1].revents && vol_read()) db = true; if (r > 0 && (f[0].revents & (POLLHUP | POLLERR))) break;
        static time_t last; time_t now = time(NULL); if (now - last >= 4 || now / 60 != last / 60) { last = now; db |= look_around(); if (++tick % 12 == 0 && volume >= 0) vol_ask(); struct stat s; char p[300]; snprintf(p, sizeof p, "%s/krox-radar", getenv("XDG_RUNTIME_DIR") ? getenv("XDG_RUNTIME_DIR") : "/tmp"); if (!stat(p, &s) && s.st_mtime != radar_m) { radar_m = s.st_mtime; radar_read(); db = true; } }
    }
    guard_bye(); XCloseDisplay(d); return 0;
}
