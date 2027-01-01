/* The status bar: where you are on the left, what the machine does on the right. */
enum { B_NONE, B_MENU, B_MODE, B_DESK, B_LOAD, B_LAYOUT, B_VOL, B_NET, B_BAT, B_CLOCK, B_UPD, B_RADAR, B_CTL };
static Hots bh; static int bhover = -1, bharg; static struct { char clock[64], day[32]; int bat, net, ram; double cpu; bool upd; } fact; static int radar_n;
static bool look_around(void) {
    __typeof__(fact) n; memset(&n, 0, sizeof n); time_t t = time(NULL); struct tm tm; localtime_r(&t, &tm); strftime(n.clock, sizeof n.clock, "%H:%M", &tm); strftime(n.day, sizeof n.day, "%a %d %b", &tm);
    if (krox_lang) { static const char *gn[] = { "Paz", "Pzt", "Sal", "Çar", "Per", "Cum", "Cmt" }, *ay[] = { "Oca", "Şub", "Mar", "Nis", "May", "Haz", "Tem", "Ağu", "Eyl", "Eki", "Kas", "Ara" }; snprintf(n.day, sizeof n.day, "%d %s %s", tm.tm_mday, ay[tm.tm_mon], gn[tm.tm_wday]); }
    n.bat = battery(); n.net = net_state(); n.ram = ram_mb(); if (abs(n.ram - fact.ram) < 3) n.ram = fact.ram; read_cores(); n.cpu = floor(cpu_all * 100 + .5); if (fabs(n.cpu - fact.cpu) < 2) n.cpu = fact.cpu;
    char un[64]; snprintf(un, sizeof un, "/tmp/krox-update.%d", (int)getuid()); n.upd = !access(un, F_OK); bool same = !memcmp(&n, &fact, sizeof n); fact = n; return !same;
}
static double cell(cairo_t *k, double r, const char *big, const char *small, Col c, int id) {
    double tw = ui_width(k, big, 14, 600), sw = small ? ui_width(k, small, 13, 500) + 6 : 0, w = tw + sw + 20, x = r - w; if (bhover == id) round_fill(k, x + 1, 4, w - 2, TOPH - 8, 8, C_TEXT, .10);
    if (small) ui_text(k, small, x + 10, TOPH / 2.0, 0, 13, 500, C_MUTED); ui_text(k, big, x + 10 + sw, TOPH / 2.0, 0, 14, 600, c); hot(&bh, x, 0, w, TOPH, id, 0); return x;
}
static void draw_bar(void) {
    if (!bar.up) return; cairo_t *k = pane_begin(&bar); bh.n = 0; char b[96]; double cy = TOPH / 2.0;
    ui_cola(k, C_PANEL, ui_look.t->light ? .86 : .80); cairo_paint(k); cairo_rectangle(k, 0, TOPH - 1, bar.W, 1); if (ui_look.t->light) cairo_set_source_rgba(k, 0, 0, 0, .10); else cairo_set_source_rgba(k, 1, 1, 1, .08); cairo_fill(k);
    if (bhover == B_MENU || pal.up) round_fill(k, 6, 4, 34, TOPH - 8, 8, C_TEXT, .12); ui_mark(k, 14, 10, 14); ui_col(k, C_RED); cairo_fill(k); hot(&bh, 0, 0, 44, TOPH, B_MENU, 0); double x = 50;
    static const char *mn[] = { "Floating", "Tiling", "Zen" }; double w = ui_width(k, mn[mode_], 13, 600) + 34; round_fill(k, x, 6, w, TOPH - 12, 8, mode_ ? C_RED : C_TEXT, mode_ ? .9 : bhover == B_MODE ? .16 : .09); Col mc = mode_ ? C_ON : C_TEXT; ui_col(k, mc); cairo_set_line_width(k, 1.3);
    if (mode_ == 1) { ui_round(k, x + 9.5, cy - 4.5, 5, 9, 1); ui_round(k, x + 16.5, cy - 4.5, 4, 4, 1); ui_round(k, x + 16.5, cy + .5, 4, 4, 1); } else { ui_round(k, x + 9.5, cy - 4.5, 8, 6, 1.5); ui_round(k, x + 12.5, cy - 1.5, 8, 6, 1.5); } cairo_stroke(k); ui_text(k, mn[mode_], x + 26, cy, 0, 13, 600, mc); hot(&bh, x, 0, w, TOPH, B_MODE, 0); x += w + 12;
    for (int i = 0; i < NDESK; i++) { bool on = i == desk_, any = false; for (int j = 0; j < nwin; j++) any |= wins[j].desk == i; double dw = on ? 20 : 8; ui_round(k, x, cy - 4, dw, 8, 4); ui_cola(k, on ? C_RED : C_TEXT, on ? 1 : bhover == B_DESK && bharg == i ? .7 : any ? .5 : .2); cairo_fill(k); hot(&bh, x - 3, 0, dw + 6, TOPH, B_DESK, i); x += dw + 6; } x += 10;
    double left = x, r = bar.W - 6;
    /* right side */
    if (bhover == B_CTL || ctl.up) round_fill(k, r - 34, 4, 32, TOPH - 8, 8, C_TEXT, .12); ui_col(k, C_TEXT); cairo_set_line_width(k, 1.5); cairo_set_line_cap(k, CAIRO_LINE_CAP_ROUND); for (int i = 0; i < 2; i++) { double yy = cy - 3.5 + i * 7, cx = r - (i ? 14 : 22); cairo_move_to(k, r - 26, yy); cairo_line_to(k, r - 10, yy); cairo_stroke(k); cairo_arc(k, cx, yy, 2.8, 0, 6.3); cairo_fill(k); } hot(&bh, r - 36, 0, 36, TOPH, B_CTL, 0); r -= 40;
    r = cell(k, r, fact.clock, fact.day, C_TEXT, B_CLOCK); if (fact.bat >= 0) { snprintf(b, sizeof b, "%d%%", fact.bat); r = cell(k, r, b, "Battery", fact.bat < 15 ? C_REDHI : C_TEXT, B_BAT); }
    r = cell(k, r, fact.net == 2 ? "Wi-Fi" : fact.net ? "Online" : "Offline", NULL, fact.net ? C_TEXT : C_MUTED, B_NET);
    if (volume < 0 && sound) r = cell(k, r, "Sound", NULL, C_MUTED, B_VOL); if (volume >= 0) { snprintf(b, sizeof b, muted ? "Muted" : "%d%%", volume); r = cell(k, r, b, "Sound", muted ? C_MUTED : C_TEXT, B_VOL); }
    XkbStateRec st; memset(&st, 0, sizeof st); XkbGetState(d, XkbUseCoreKbd, &st); r = cell(k, r, st.group ? "US" : "TR", NULL, C_TEXT, B_LAYOUT);
    { char rm[32]; snprintf(b, sizeof b, "%.0f%%", fact.cpu); snprintf(rm, sizeof rm, "%d MB", fact.ram); double a = ui_width(k, b, 14, 600), c = ui_width(k, rm, 14, 600), l1 = ui_width(k, "CPU", 12, 600), l2 = ui_width(k, "RAM", 12, 600), ww = a + c + l1 + l2 + 44, x0 = r - ww; if (bhover == B_LOAD) round_fill(k, x0 + 1, 4, ww - 2, TOPH - 8, 8, C_TEXT, .10); double q = x0 + 10; ui_text(k, "CPU", q, cy + .5, 0, 12, 600, C_MUTED); q += l1 + 6; ui_text(k, b, q, cy, 0, 14, 600, fact.cpu > 85 ? C_REDHI : C_TEXT); q += a + 12; ui_text(k, "RAM", q, cy + .5, 0, 12, 600, C_MUTED); q += l2 + 6; ui_text(k, rm, q, cy, 0, 14, 600, C_TEXT); hot(&bh, x0, 0, ww, TOPH, B_LOAD, 0); r = x0; }
    { double cx = r - 18; if (bhover == B_RADAR) round_fill(k, r - 34, 4, 32, TOPH - 8, 8, C_TEXT, .12); ui_col(k, radar_n ? C_RED : C_TEXT); cairo_set_line_width(k, 1.5); cairo_move_to(k, cx, cy - 7); cairo_curve_to(k, cx + 3, cy - 5, cx + 5, cy - 5, cx + 6, cy - 5); cairo_curve_to(k, cx + 6, cy + 2, cx + 3, cy + 5, cx, cy + 7); cairo_curve_to(k, cx - 3, cy + 5, cx - 6, cy + 2, cx - 6, cy - 5); cairo_curve_to(k, cx - 5, cy - 5, cx - 3, cy - 5, cx, cy - 7); cairo_close_path(k); if (radar_n) cairo_fill(k); else cairo_stroke(k); hot(&bh, r - 36, 0, 36, TOPH, B_RADAR, 0); r -= 38; }
    if (fact.upd) r = cell(k, r, "Update ready", NULL, C_REDHI, B_UPD);
    for (int i = 0; i < nwin; i++) if (wins[i].w == active && r - left > 80) ui_text(k, wins[i].title, left, cy, r - left - 16, 14, 600, C_TEXT);
    pane_end(k);
}
static void ctl_open(int page); static void pal_open(const char *q);
static void bar_click(XButtonEvent *e) {
    Hot *h = hot_at(&bh, e->x, e->y); if (!h) return;
    if (h->id == B_VOL && (e->button == 4 || e->button == 5)) { spawn(e->button == 4 ? "wpctl set-volume -l 1.0 @DEFAULT_AUDIO_SINK@ 5%+" : "wpctl set-volume @DEFAULT_AUDIO_SINK@ 5%-"); usleep(30000); vol_ask(); return; }
    if ((h->id == B_DESK || h->id == B_NONE) && (e->button == 4 || e->button == 5)) { tell(root, a_cur, desk_ + (e->button == 4 ? -1 : 1), 0); return; } if (e->button != 1) return;
    switch (h->id) {
    case B_MENU: pal_open(""); break; case B_MODE: tell(root, a_do, 5, mode_ == 0); break; /* between free and tiled; zen has to be asked for by name */ case B_DESK: tell(root, a_cur, h->arg, 0); break;
    case B_LAYOUT: { XkbStateRec s; if (XkbGetState(d, XkbUseCoreKbd, &s) == Success) XkbLockGroup(d, XkbUseCoreKbd, s.locked_group ? 0 : 1); break; }
    case B_VOL: spawn("exec krox-settings sound"); break; case B_NET: spawn("exec krox-settings wifi"); break; case B_UPD: spawn("exec krox-settings update"); break; case B_CLOCK: case B_CTL: case B_LOAD: ctl_open(0); break; case B_RADAR: ctl_open(1); break; default: break; }
}
