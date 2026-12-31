/* The dock: what is pinned and what runs, floating at the bottom. What the hand is over grows, on a spring. */
typedef struct { App *app; char cls[64], name[96]; Window w[8]; int n; bool on, frozen, ghost, urgent, away; cairo_surface_t *icon; } Item;
static Item di[48]; static int ndi, dh_ = -1; static Spring grow_[48], hop[48], din; static double dock_t; static int dmx = -1;
static void cls_low(char *o, size_t n, const char *s) { size_t i = 0; for (; s[i] && i + 1 < n; i++) o[i] = (char)tolower((unsigned char)s[i]); o[i] = 0; }
static App *app_of(const char *cls) { for (int i = 0; i < napp; i++) { char f[96]; cls_low(f, sizeof f, apps[i].file); char *p = strstr(f, ".desktop"); if (p) *p = 0; if (!strcmp(f, cls)) return &apps[i]; } if (strstr(cls, "brave")) return app_file("brave-browser.desktop"); if (!strcmp(cls, "krox-tasks")) return app_file("krox-top.desktop"); return NULL; }
static void dock_items(void) {
    int was = ndi; ndi = 0; for (int i = 0; i < NPIN; i++) { App *a = app_file(pins[i]); if (!a) continue; Item *t = &di[ndi++]; memset(t, 0, sizeof *t); t->app = a; snprintf(t->name, sizeof t->name, "%s", a->name); }
    for (int i = 0; i < nwin && ndi < 48; i++) {
        Win *w = &wins[i]; App *a = app_of(w->cls); Item *t = NULL; for (int j = 0; j < ndi; j++) if ((a && di[j].app == a) || (!a && !di[j].app && !strcmp(di[j].cls, w->cls))) t = &di[j];
        if (!t) { t = &di[ndi++]; memset(t, 0, sizeof *t); t->app = a; snprintf(t->cls, sizeof t->cls, "%s", w->cls); snprintf(t->name, sizeof t->name, "%.90s", a ? a->name : w->title); t->icon = w->icon; } if (!t->icon && !t->app) t->icon = w->icon;
        if (t->n < 8) t->w[t->n++] = w->w; t->on |= w->w == active && !w->hidden; t->frozen |= w->box.frozen; t->ghost |= w->box.ghost; t->urgent |= w->urgent;
    }
    if (was != ndi) { dh_ = -1; din.x = fmin(din.x, .97); }
}
static double slot_w(int i) { return DOCKW - 6 + grow_[i].x * 16; }
static double dock_wide(void) { double w = 20; for (int i = 0; i < ndi; i++) w += slot_w(i); return w; }
static bool draw_dock(void) {
    if (!dock.up) return false; double t = now_ms(), dt = fmin(t - dock_t, 40); dock_t = t; bool move = pull(&din, 1, dt);
    for (int i = 0; i < ndi; i++) { move |= pull(&grow_[i], i == dh_ ? 1 : abs(i - dh_) == 1 && dh_ >= 0 ? .35 : 0, dt); move |= pull(&hop[i], 0, dt); }
    double W = dock_wide(), x0 = (dock.W - W) / 2, top = UP_, H = DOCKH - 8; cairo_t *k = pane_begin(&dock); ui_glass(k, x0, top, W, H, 18, ui_look.t->light ? .88 : .82); double x = x0 + 10, base = top + H - 13;
    for (int i = 0; i < ndi; i++) {
        Item *q = &di[i]; double w = slot_w(i), px = 40 + grow_[i].x * 14, cx = x + w / 2, y = base - px - fabs(hop[i].x) * 18; cairo_surface_t *s = q->app ? icon(q->app->icon, 56) : q->icon ? q->icon : icon("krox-exe", 56);
        if (q->on) round_fill(k, cx - 25, top + 5, 50, H - 10, 12, C_TEXT, .10);
        if (s) { double iw = cairo_image_surface_get_width(s), z = px / iw; cairo_save(k); cairo_translate(k, cx - px / 2, y); cairo_scale(k, z, z); cairo_set_source_surface(k, s, 0, 0); cairo_pattern_set_filter(cairo_get_source(k), CAIRO_FILTER_GOOD); cairo_paint_with_alpha(k, q->frozen ? .45 : 1); cairo_restore(k); }
        for (int j = 0; j < q->n && j < 3; j++) { double dw = q->on && !j ? 14 : 5, tot = (q->n > 3 ? 3 : q->n) * 7 + (q->on ? 9 : 0) - 2, dx = cx - tot / 2 + j * 7 + (j && q->on ? 9 : 0); round_fill(k, dx, top + H - 8, dw, 4, 2, q->urgent ? C_REDHI : q->frozen ? ICE : q->ghost ? GHOST : q->on ? C_RED : C_TEXT, q->on ? 1 : .6); }
        if (q->frozen || q->ghost) { cairo_arc(k, cx + px / 2 - 5, y + 6, 9, 0, 6.3); ui_col(k, q->frozen ? ICE : GHOST); cairo_fill(k); ui_col(k, DARK); cairo_set_line_width(k, 1.5); if (q->frozen) flake(k, cx + px / 2 - 5, y + 6, 5.5); else { double gx = cx + px / 2 - 5, gy = y + 6; cairo_arc(k, gx, gy - .5, 4.5, M_PI, 0); cairo_line_to(k, gx + 4.5, gy + 5); cairo_line_to(k, gx + 1.5, gy + 3); cairo_line_to(k, gx - 1.5, gy + 5); cairo_line_to(k, gx - 4.5, gy + 3); cairo_close_path(k); cairo_fill(k); } }
        if (i == dh_ && grow_[i].x > .3) { double tw = ui_width(k, q->name, 14, 600), tx = cx - tw / 2 - 11; if (tx < 2) tx = 2; if (tx + tw + 22 > dock.W) tx = dock.W - tw - 24; ui_glass(k, tx, 4, tw + 22, 28, 9, .95); ui_text(k, q->name, tx + 11, 18, 0, 14, 600, C_TEXT); }
        for (int j = 0; j < q->n; j++) { long g[4] = { lround(dock.x + x), lround(dock.y + top), lround(w), lround(H) }; if (!move) XChangeProperty(d, q->w[j], a_geo, XA_CARDINAL, 32, PropModeReplace, (unsigned char *)g, 4); } x += w;
    }
    pane_end(k); static int lw; if (lw != (int)W) { lw = (int)W; XRectangle r = { (short)x0, (short)top, (unsigned short)W, (unsigned short)H }; XShapeCombineRectangles(d, dock.w, ShapeInput, 0, 0, &r, 1, ShapeSet, 0); } return move;
}
static int dock_at(double x) { double W = dock_wide(), q = (dock.W - W) / 2 + 10; for (int i = 0; i < ndi; i++) { double w = slot_w(i); if (x >= q && x < q + w) return i; q += w; } return -1; }
static void dock_click(XButtonEvent *e) {
    int i = dock_at(e->x); if (i < 0) return; Item *q = &di[i];
    if (e->button == 1 && q->n) { int at = -1; for (int j = 0; j < q->n; j++) if (q->w[j] == active) at = j; if (at >= 0 && q->n == 1 && q->on) tell(q->w[0], a_change, IconicState, 0); else tell(q->w[(at + 1) % q->n], a_active, 2, (long)e->time); return; }
    if ((e->button == 1 || e->button == 2) && q->app) { hop[i].v = 9; spawn(q->app->exec); return; }
    if (e->button == 3 && q->n) { for (int j = 0; j < nwin; j++) if (wins[j].w == q->w[0] && wins[j].pid > 1) spawnf("exec krox-box %d %s", wins[j].pid, wins[j].box.frozen ? "thaw" : "freeze"); }
}
