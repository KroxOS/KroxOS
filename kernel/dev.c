/* Screen text, terminals, screen memory, keyboard and mouse. */
#include "k.h"
#include "font.h"
static void ser(const char *s, size_t n) { while (n--) { for (int i = 0; i < 100000 && !(inb(0x3fd) & 32); i++) {} if (*s == '\n') { outb(0x3f8, '\r'); for (int i = 0; i < 100000 && !(inb(0x3fd) & 32); i++) {} } outb(0x3f8, (u8)*s++); } }

/* ---- text on the screen ---- */
typedef struct { u16 c; u8 fg, bg; } Cel;    /* colours: 0-15 the palette */
static const u32 pal[16] = { 0x0c0a0b, 0xf0283f, 0x8fbf6b, 0xe6b450, 0x6d9fe0, 0xc586c0, 0x5fc4c0, 0xd9d0ce, 0x776c6d, 0xff6b7d, 0xa9d68a, 0xf2cb77, 0x93bcf0, 0xdba6d7, 0x8bdcd8, 0xf2ecea };
static Cel *grid, *alt; static u32 *shade; static u32 cols, rows, ox, oy; static u32 cx, cy, scx, scy, top, bot; static u8 fg = 15, bg, sfg = 15, sbg; static bool bold, rev, wrap, curs = true, graphics, in_alt, dirty_cur; static volatile u32 *scr_;
static int st; static u32 par[16]; static int np; static bool priv; static u32 uc; static int ucn;
static u32 mixc(u32 a, u32 b, u32 k) { u32 r = 0; for (int s = 0; s < 24; s += 8) { u32 x = a >> s & 255, y = b >> s & 255; r |= ((x * (255 - k) + y * k) / 255) << s; } return r; }
static u32 topix(u32 c) { return (c >> 16 & 255) << fb.rp | (c >> 8 & 255) << fb.gp | (c & 255) << fb.bp; }
static int glyph(u32 c) { if (c >= 32 && c < 127) return (int)c - 32; for (u32 i = 95; i < NEL(font_uc); i++) if (font_uc[i] == c) return (int)i; return '?' - 32; }
static void cel(u32 x, u32 y, bool cursor) {
    if (graphics || !scr_) return;
    Cel *c = &grid[y * cols + x]; u8 f = c->fg, b = c->bg; if (cursor) { f = 0; b = 1; } const u8 *g = font_px[glyph(c->c ? c->c : ' ')]; const u32 *lv = &shade[(b << 4 | f) * 8]; volatile u32 *p = (volatile u32 *)((volatile u8 *)scr_ + (oy + y * FH) * fb.pitch) + ox + x * FW;
    for (int j = 0; j < FH; j++, p = (volatile u32 *)((volatile u8 *)p + fb.pitch)) for (int i = 0; i < FW; i++) p[i] = lv[*g++ >> 5];
}
static void redraw(void) { for (u32 y = 0; y < rows; y++) for (u32 x = 0; x < cols; x++) cel(x, y, false); }
static void scroll(u32 a, u32 b, int n) { /* lines a..b move up by n (down if negative) */
    u32 k = (u32)(n < 0 ? -n : n), h = b - a + 1; k = MIN(k, h); Cel blank = { ' ', 15, bg };
    if (n > 0) { memmove(grid + a * cols, grid + (a + k) * cols, (h - k) * cols * sizeof(Cel)); for (u32 i = (b + 1 - k) * cols; i < (b + 1) * cols; i++) grid[i] = blank; } else { memmove(grid + (a + k) * cols, grid + a * cols, (h - k) * cols * sizeof(Cel)); for (u32 i = a * cols; i < (a + k) * cols; i++) grid[i] = blank; }
    if (!graphics) for (u32 y = a; y <= b; y++) for (u32 x = 0; x < cols; x++) cel(x, y, false);
}
static void line_down(void) { wrap = false; if (cy == bot) scroll(top, bot, 1); else if (cy + 1 < rows) cy++; }
static void wipe(u32 a, u32 b) { Cel blank = { ' ', 15, bg }; for (u32 i = a; i < b && i < cols * rows; i++) { grid[i] = blank; cel(i % cols, i / cols, false); } }
static void put(u32 c) { if (wrap) { cx = 0; line_down(); } u8 f = bold && fg < 8 ? fg + 8 : fg, b = bg; if (rev) { u8 t = f; f = b; b = t; } grid[cy * cols + cx] = (Cel){ (u16)c, f, b }; cel(cx, cy, false); if (cx + 1 < cols) cx++; else wrap = true; }
static void csi(char c) {
    u32 n = np && par[0] ? par[0] : 1, m = np > 1 && par[1] ? par[1] : 1; if (c != 'm') wrap = false;
    switch (c) {
    case 'A': cy = cy > n ? cy - n : 0; break; case 'B': case 'e': cy = MIN(cy + n, rows - 1); break; case 'C': case 'a': cx = MIN(cx + n, cols - 1); break; case 'D': cx = cx > n ? cx - n : 0; break;
    case 'E': cx = 0; cy = MIN(cy + n, rows - 1); break; case 'F': cx = 0; cy = cy > n ? cy - n : 0; break; case 'G': case '`': cx = MIN(n, cols) - 1; break; case 'd': cy = MIN(n, rows) - 1; break; case 'H': case 'f': cy = MIN(n, rows) - 1; cx = MIN(m, cols) - 1; break;
    case 'J': if (!np || !par[0]) wipe(cy * cols + cx, cols * rows); else if (par[0] == 1) wipe(0, cy * cols + cx + 1); else wipe(0, cols * rows); break;
    case 'K': if (!np || !par[0]) wipe(cy * cols + cx, (cy + 1) * cols); else if (par[0] == 1) wipe(cy * cols, cy * cols + cx + 1); else wipe(cy * cols, (cy + 1) * cols); break;
    case 'L': if (cy >= top && cy <= bot) scroll(cy, bot, -(int)n); break; case 'M': if (cy >= top && cy <= bot) scroll(cy, bot, (int)n); break; case 'S': scroll(top, bot, (int)n); break; case 'T': scroll(top, bot, -(int)n); break;
    case 'X': wipe(cy * cols + cx, cy * cols + MIN(cx + n, cols)); break;
    case 'P': case '@': { Cel *l = &grid[cy * cols]; n = MIN(n, cols - cx); if (c == 'P') { memmove(l + cx, l + cx + n, (cols - cx - n) * sizeof(Cel)); wipe(cy * cols + cols - n, (cy + 1) * cols); } else { memmove(l + cx + n, l + cx, (cols - cx - n) * sizeof(Cel)); wipe(cy * cols + cx, cy * cols + cx + n); } for (u32 x = cx; x < cols; x++) cel(x, cy, false); break; }
    case 'r': top = np && par[0] ? par[0] - 1 : 0; bot = np > 1 && par[1] ? MIN(par[1], rows) - 1 : rows - 1; if (top >= bot) { top = 0; bot = rows - 1; } cx = cy = 0; break;
    case 's': scx = cx; scy = cy; break; case 'u': cx = scx; cy = scy; break;
    case 'h': case 'l': if (priv) for (int i = 0; i < np; i++) { if (par[i] == 25) curs = c == 'h'; if (par[i] == 1049 || par[i] == 47 || par[i] == 1047) { bool on = c == 'h'; if (on != in_alt) { in_alt = on; if (on) { memcpy(alt, grid, cols * rows * sizeof(Cel)); scx = cx; scy = cy; wipe(0, cols * rows); } else { memcpy(grid, alt, cols * rows * sizeof(Cel)); cx = scx; cy = scy; redraw(); } } } } break;
    case 'm': if (!np) { np = 1; par[0] = 0; }
        for (int i = 0; i < np; i++) { u32 p = par[i]; if (p == 0) { fg = 15; bg = 0; bold = rev = false; } else if (p == 1) bold = true; else if (p == 22) bold = false; else if (p == 7) rev = true; else if (p == 27) rev = false; else if (p >= 30 && p < 38) fg = (u8)(p - 30); else if (p == 39) fg = 15; else if (p >= 40 && p < 48) bg = (u8)(p - 40); else if (p == 49) bg = 0; else if (p >= 90 && p < 98) fg = (u8)(p - 82); else if (p >= 100 && p < 108) bg = (u8)(p - 92);
            else if ((p == 38 || p == 48) && i + 2 < np && par[i + 1] == 5) { u32 q = par[i + 2]; if (q > 15) q = q >= 232 ? (q > 243 ? 7 : 8) : ({ u32 z = q - 16, r = z / 36, g = z / 6 % 6, b = z % 6, h = MAX(MAX(r, g), b); h < 1 ? 0u : (r * 2 > h ? 1u : 0) + (g * 2 > h ? 2u : 0) + (b * 2 > h ? 4u : 0) + (h > 3 ? 8u : 0); }); if (p == 38) fg = (u8)q; else bg = (u8)q; i += 2; } else if ((p == 38 || p == 48) && i + 4 < np && par[i + 1] == 2) i += 4; } (void)sfg; (void)sbg; break;
    default: break;
    }
}
static void one(u8 b) {
    if (ucn) { if ((b & 0xc0) == 0x80) { uc = uc << 6 | (b & 63); if (!--ucn) put(uc); return; } ucn = 0; }
    if (st == 1) { st = 0; if (b == '[') { st = 2; np = 0; priv = false; memset(par, 0, sizeof par); } else if (b == ']') st = 3; else if (b == '(' || b == ')') st = 5; else if (b == 'M') { if (cy == top) scroll(top, bot, -1); else if (cy) cy--; } else if (b == 'D') line_down(); else if (b == 'E') { cx = 0; line_down(); } else if (b == '7') { scx = cx; scy = cy; } else if (b == '8') { cx = scx; cy = scy; } else if (b == 'c') { fg = 15; bg = 0; bold = rev = false; top = 0; bot = rows - 1; wipe(0, cols * rows); cx = cy = 0; } return; }
    if (st == 2) { if (b == '?' || b == '>' || b == '=') priv = true; else if (b >= '0' && b <= '9') { if (!np) np = 1; par[np - 1] = MIN(par[np - 1] * 10 + b - '0', 9999u); } else if (b == ';' || b == ':') { if (!np) np = 1; if (np < 16) np++; } else if (b >= 0x40) { st = 0; csi((char)b); } return; }
    if (st == 3) { if (b == 7) st = 0; else if (b == 27) st = 4; return; } if (st == 4 || st == 5) { st = 0; return; }
    switch (b) { case 27: st = 1; break; case '\n': case 11: case 12: line_down(); break; case '\r': cx = 0; wrap = false; break; case 8: if (cx) cx--; wrap = false; break; case 9: cx = MIN(DOWN(cx + 8, 8), cols - 1); break;
        default: if (b >= 0xf0) { uc = b & 7; ucn = 3; } else if (b >= 0xe0) { uc = b & 15; ucn = 2; } else if (b >= 0xc0) { uc = b & 31; ucn = 1; } else if (b >= 32 && b != 127) put(b); }
}
void con_write(const char *s, size_t n) { if (!grid) return; if (dirty_cur) cel(cx, cy, false); while (n--) one((u8)*s++); if (curs) { cel(cx, cy, true); dirty_cur = true; } else dirty_cur = false; }
void con_init(void) {
    if (!fb.phys || fb.bpp != 32) return;
    extern void map_dev(u64 phys, u64 len); map_dev(fb.phys, (u64)fb.pitch * fb.h); scr_ = P2V(fb.phys); cols = fb.w / FW; rows = fb.h / FH; ox = (fb.w - cols * FW) / 2; oy = (fb.h - rows * FH) / 2; bot = rows - 1;
    shade = kmalloc(256 * 8 * 4); for (u32 b = 0; b < 16; b++) for (u32 f = 0; f < 16; f++) for (u32 k = 0; k < 8; k++) shade[(b << 4 | f) * 8 + k] = topix(mixc(pal[b], pal[f], k * 255 / 7));
    grid = kmalloc(cols * rows * sizeof(Cel)); alt = kmalloc(cols * rows * sizeof(Cel)); for (u32 y = 0; y < fb.h; y++) for (u32 x = 0; x < fb.w; x++) ((volatile u32 *)((volatile u8 *)scr_ + y * fb.pitch))[x] = topix(pal[0]); wipe(0, cols * rows);
}
bool con_graphics(void) { return graphics; }

/* ---- terminals ---- */
typedef struct { u32 i, o, c, l; u8 line, cc[19]; } Tio;
struct Tty { int ref; Tio t; char in[4096]; u32 r, w; u32 lines; char ed[1024]; u32 el; Wq rd, wr; int pgrp, sid; u16 ws[4]; bool pty, hup, master_open, pkt; char *ob; u32 or_, ow; int idx; Node *node; bool stopped; };
enum { OB = 65536 }; Tty *tty0; static Tty *ptys[64];
static void echo(Tty *, const char *, size_t); extern const Ops tty_ops;
static Tty *tty_new(void) { Tty *t = kzalloc(sizeof *t); t->ref = 1; t->t = (Tio){ 0x500, 5, 0xbf, 0x8a3b, 0, { 3, 28, 127, 21, 4, 0, 1, 0, 17, 19, 26, 0, 18, 15, 23, 22, 0 } }; wq_init(&t->rd); wq_init(&t->wr); t->ws[0] = 24; t->ws[1] = 80; return t; }
static size_t out_room(Tty *t) { return t->pty ? OB - 1 - ((t->ow - t->or_) & (OB - 1)) : 1 << 30; }
static Tty *ttys;
static void raw_out(Tty *t, const char *s, size_t n) { if (t == ttys) { ser(s, n); return; } if (!t->pty) { con_write(s, n); extern bool ser_echo; if (ser_echo) ser(s, n); return; } while (n-- && out_room(t)) { t->ob[t->ow] = *s++; t->ow = (t->ow + 1) & (OB - 1); } wq_wake(&t->rd); }
bool ser_echo;
static void cooked(Tty *t, const char *s, size_t n) { if (!(t->t.o & 1) || !(t->t.o & 4)) { raw_out(t, s, n); return; } while (n) { size_t k = 0; while (k < n && s[k] != '\n') k++; if (k) raw_out(t, s, k); if (k < n) { raw_out(t, "\r\n", 2); k++; } s += k; n -= k; } }
static void echo(Tty *t, const char *s, size_t n) { if (!(t->t.l & 8)) { if (n == 1 && *s == '\n' && t->t.l & 64) cooked(t, s, 1); return; } for (; n; n--, s++) { u8 c = (u8)*s; if (c < 32 && c != '\n' && c != '\t' && t->t.l & 512) { char b[2] = { '^', (char)(c + 64) }; cooked(t, b, 2); } else cooked(t, (char *)&c, 1); } }
static void push(Tty *t, char c) { u32 n = (t->w + 1) % sizeof t->in; if (n != t->r) { t->in[t->w] = c; t->w = n; } }
void tty_input(Tty *t, const char *s, size_t n) {
    bool any = false; for (; n; n--, s++) {
        char c = *s; if (t->t.i & 32) c &= 127;
        if (c == '\r') { if (t->t.i & 128) continue; if (t->t.i & 256) c = '\n'; } else if (c == '\n' && t->t.i & 64) c = '\r';
        if (t->t.l & 1) { int sg = c == (char)t->t.cc[0] && c ? SIGINT : c == (char)t->t.cc[1] && c ? SIGQUIT : c == (char)t->t.cc[10] && c ? SIGTSTP : 0; if (sg) { if (!(t->t.l & 128)) { t->el = 0; t->r = t->w = 0; t->lines = 0; } echo(t, &c, 1); if (t->pgrp) sig_group(t->pgrp, sg); any = true; continue; } }
        if (!(t->t.l & 2)) { push(t, c); echo(t, &c, 1); any = true; continue; }
        if (c == (char)t->t.cc[2] || c == 8) { if (t->el) { while (t->el && ((u8)t->ed[t->el - 1] & 0xc0) == 0x80) t->el--; if (t->el) t->el--; if (t->t.l & 8) raw_out(t, "\b \b", 3); } continue; }
        if (c == (char)t->t.cc[3] || c == (char)t->t.cc[14]) { bool w = c == (char)t->t.cc[14]; while (w && t->el && t->ed[t->el - 1] == ' ') { t->el--; raw_out(t, "\b \b", 3); } while (t->el && (!w || t->ed[t->el - 1] != ' ')) { if (((u8)t->ed[--t->el] & 0xc0) != 0x80 && t->t.l & 8) raw_out(t, "\b \b", 3); } continue; }
        if (c == (char)t->t.cc[4]) { for (u32 i = 0; i < t->el; i++) push(t, t->ed[i]); if (!t->el) push(t, (char)0xff); else t->lines++; if (!t->el) t->lines++; t->el = 0; any = true; continue; }
        if (t->el < sizeof t->ed - 1) t->ed[t->el++] = c;
        echo(t, &c, 1); if (c == '\n') { for (u32 i = 0; i < t->el; i++) push(t, t->ed[i]); t->el = 0; t->lines++; any = true; }
    }
    if (any) wq_wake(&t->rd);
}
static bool has(Tty *t) { return t->t.l & 2 ? t->lines > 0 : t->r != t->w; }
static i64 tty_read(File *f, void *u, size_t n, u64 *pos) {
    (void)pos; Tty *t = f->priv; if (!n) return 0;
    if (t->pgrp && cur->p->tty == t && cur->p->pgid != t->pgrp) { if (cur->mask & SIGBIT(SIGTTIN) || cur->p->sh->a[SIGTTIN].h == 1) return -EIO; sig_group(cur->p->pgid, SIGTTIN); return -ERESTART; }
    u64 dl = 0; if (!(t->t.l & 2) && !t->t.cc[6] && t->t.cc[5]) dl = now_ns() + t->t.cc[5] * (SEC / 10); if (!(t->t.l & 2) && !t->t.cc[6] && !t->t.cc[5] && !has(t)) return 0;
    while (!has(t)) { if (t->hup) return 0; if (f->flags & O_NONBLOCK) return -EAGAIN; int e = wq_sleep(&t->rd, dl, true); if (e == -EINTR) return -ERESTART; if (e == -ETIMEDOUT) return 0; }
    char b[256]; size_t got = 0; while (got < n && t->r != t->w) { size_t k = 0; bool end = false; while (k < sizeof b && got + k < n && t->r != t->w) { char c = t->in[t->r]; t->r = (t->r + 1) % sizeof t->in; if (t->t.l & 2 && c == (char)0xff && !got && !k) { t->lines--; return 0; } b[k++] = c; if (t->t.l & 2 && c == '\n') { t->lines--; end = true; break; } } if (copy_out((char *)u + got, b, k)) return -EFAULT; got += k; if (end) break; }
    if (t->t.l & 2 && t->r == t->w) t->lines = 0;
    return (i64)got;
}
static i64 tty_write(File *f, const void *u, size_t n, u64 *pos) {
    (void)pos; Tty *t = f->priv; char b[1024]; size_t d = 0; while (d < n) { if (t->hup) return -EIO; if (d && !(d & 4095)) { breathe(); if (sig_waiting(cur)) return (i64)d; } size_t k = MIN(n - d, sizeof b); if (t->pty && out_room(t) < 2 * k + 8) { if (f->flags & O_NONBLOCK) return d ? (i64)d : -EAGAIN; if (wq_sleep(&t->wr, 0, true) == -EINTR) return d ? (i64)d : -ERESTART; continue; } if (copy_in(b, (const char *)u + d, k)) return -EFAULT; cooked(t, b, k); d += k; } return (i64)d;
}
static int tty_poll(File *f, PollCtx *c) { Tty *t = f->priv; poll_on(c, &t->rd); poll_on(c, &t->wr); return (has(t) ? POLLIN | POLLRDNORM : 0) | (out_room(t) > 2100 ? POLLOUT | POLLWRNORM : 0) | (t->hup ? POLLHUP | POLLIN : 0); }
static void tty_free(Tty *t) { if (--t->ref) return; if (t->pty) { EACH(i, &procs) { Proc *q = OF(i, Proc, all); if (q->tty == t) q->tty = NULL; } ptys[t->idx] = NULL; if (t->node && t->node->dent) dir_del(t->node->dent); if (t->node) node_put(t->node); kfree(t->ob); wq_free(&t->rd); wq_free(&t->wr); kfree(t); } }
static i64 vt_ioctl(File *f, u32 c, u64 a) {
    (void)f; static u32 kbmode = 1; i32 v; switch (c) {
    case 0x4b3a: { bool g = a == 1; if (graphics && !g) { graphics = false; redraw(); } graphics = g; extern void kbd_mode(bool); return 0; }     /* KDSETMODE */
    case 0x4b3b: v = graphics; return PUT(a, v); case 0x4b44: v = (i32)kbmode; return PUT(a, v); case 0x4b45: kbmode = (u32)a; { extern bool kbd_off; kbd_off = a == 4 || a == 0; } return 0; case 0x4b33: { u8 t = 2; return PUT(a, t); }
    case 0x5600: v = 7; return PUT(a, v); case 0x5601: { u8 m[8] = { 0 }; return PUT(a, m); } case 0x5602: return 0; case 0x5603: { u16 s[3] = { 1, 0, 0x82 }; return PUT(a, s); } case 0x5605: case 0x5606: case 0x5607: case 0x5608: case 0x560b: case 0x560c: return 0; default: return -ENOTTY; }
}
static i64 tty_ioctl(File *f, u32 c, u64 a) {
    Tty *t = f->priv; i32 v; Proc *p = cur->p; switch (c) {
    case 0x5401: return copy_out((void *)a, &t->t, 36); case 0x5402: case 0x5403: case 0x5404: { u32 l = t->t.l; if (copy_in(&t->t, (void *)a, 36)) return -EFAULT; if (c == 0x5404) { t->r = t->w = t->lines = t->el = 0; } if (l & 2 && !(t->t.l & 2) && t->lines) t->lines = 0; else if (!(l & 2) && t->t.l & 2) { t->lines = 0; for (u32 i = t->r; i != t->w; i = (i + 1) % sizeof t->in) t->lines += t->in[i] == '\n'; } return 0; }
    case 0x540b: t->r = t->w = t->lines = t->el = 0; return 0; case 0x5409: case 0x540a: case 0x5425: return 0;
    case 0x540e: if (p->pid != p->sid) return -EPERM; if (p->tty == t && t->sid == p->sid) return 0; if (p->tty && p->tty != t) return -EPERM; if (t->sid && t->sid != p->sid && !(a == 1 && PRIV(p))) return -EPERM; p->tty = t; t->sid = p->sid; t->pgrp = p->pgid; return 0; case 0x5422: if (p->tty == t && p->pid == p->sid && t->sid == p->sid) t->sid = t->pgrp = 0; p->tty = NULL; return 0;
    case 0x540f: v = t->pgrp; return PUT(a, v); case 0x5410: { if (GET(v, a)) return -EFAULT; if (p->tty != t || t->sid != p->sid) return -ENOTTY; if (v <= 0) return -EINVAL; bool ours = false; EACH(i, &procs) { Proc *q = OF(i, Proc, all); ours |= q->pgid == v && q->sid == p->sid; } if (!ours) return -EPERM; t->pgrp = v; return 0; }      /* Ctrl+C goes there: only to a group of this session */ case 0x5429: v = t->sid; return PUT(a, v);
    case 0x5413: return copy_out((void *)a, t->ws, 8); case 0x5414: { u16 w[4]; if (GET(w, a)) return -EFAULT; if (memcmp(w, t->ws, 8)) { memcpy(t->ws, w, 8); if (t->pgrp) sig_group(t->pgrp, SIGWINCH); } return 0; }
    case 0x541b: v = 0; if (has(t)) v = (i32)((t->w - t->r + sizeof t->in) % sizeof t->in); return PUT(a, v); case 0x5411: v = t->pty ? (i32)((t->ow - t->or_) & (OB - 1)) : 0; return PUT(a, v); case 0x5424: v = 0; return PUT(a, v); case 0x5423: return 0; default: return t->pty ? -ENOTTY : vt_ioctl(f, c, a); }
}
static i64 tty_open(File *f) { Tty *t = f->n->priv ? f->n->priv : f->n->rdev == MKDEV(4, 64) ? ttys : tty0; if (t->hup) return -EIO; f->priv = t; t->ref++; t->stopped = false; if (!(f->flags & O_NOCTTY) && f->n->rdev != MKDEV(5, 1) && cur && cur->p->pid == cur->p->sid && !cur->p->tty && !t->sid) { cur->p->tty = t; t->sid = cur->p->sid; t->pgrp = cur->p->pgid; } return 0; }
static void tty_close(File *f) { Tty *t = f->priv; if (t->pty && t->ref == 2 && t->master_open) { t->stopped = true; wq_wake(&t->rd); } tty_free(t); }
const Ops tty_ops = { tty_open, tty_close, tty_read, tty_write, tty_poll, tty_ioctl, NULL };
static i64 cur_open(File *f) { if (!cur->p->tty) return -ENXIO; f->priv = cur->p->tty; cur->p->tty->ref++; return 0; } static const Ops curtty = { cur_open, tty_close, tty_read, tty_write, tty_poll, tty_ioctl, NULL };
void tty_hangup_session(Proc *p) { Tty *t = p->tty; if (p->pid == p->sid && t && t->sid == p->sid) { if (t->pgrp) sig_group(t->pgrp, SIGHUP); t->sid = t->pgrp = 0; EACH(i, &procs) { Proc *q = OF(i, Proc, all); if (q->tty == t && q->sid == p->sid) q->tty = NULL; } } }
/* the other end of a terminal window */
static i64 ptm_open(File *f) { int i = 0; while (i < 64 && ptys[i]) i++; if (i == 64) return -ENOSPC; Tty *t = tty_new(); t->pty = t->master_open = true; t->ob = kmalloc(OB); t->idx = i; ptys[i] = t; char b[24]; snprintf(b, sizeof b, "/dev/pts/%d", i); Node *n = mkdev(b, S_CHR | 0620, MKDEV(136, (u32)i), &tty_ops); n->priv = t; n->uid = cur->p->uid; n->gid = 5; t->node = node_get(n); f->priv = t; return 0; }
static void ptm_close(File *f) { Tty *t = f->priv; t->hup = true; t->master_open = false; if (t->pgrp) { sig_group(t->pgrp, SIGHUP); sig_group(t->pgrp, SIGCONT); } wq_wake(&t->rd); wq_wake(&t->wr); if (t->node && t->node->dent) dir_del(t->node->dent); tty_free(t); }
static i64 ptm_read(File *f, void *u, size_t n, u64 *pos) { (void)pos; Tty *t = f->priv; while (t->or_ == t->ow) { if (t->stopped) return -EIO; if (f->flags & O_NONBLOCK) return -EAGAIN; if (wq_sleep(&t->rd, 0, true) == -EINTR) return -ERESTART; } size_t d = 0; u8 z = 0; if (t->pkt && n) { if (PUT(u, z)) return -EFAULT; d = 1; } while (d < n && t->or_ != t->ow) { size_t k = MIN(n - d, (size_t)(t->ow > t->or_ ? t->ow - t->or_ : OB - t->or_)); if (copy_out((char *)u + d, t->ob + t->or_, k)) return -EFAULT; t->or_ = (u32)((t->or_ + k) & (OB - 1)); d += k; } wq_wake(&t->wr); return (i64)d; }
static i64 ptm_write(File *f, const void *u, size_t n, u64 *pos) { (void)pos; Tty *t = f->priv; char b[512]; size_t d = 0; while (d < n) { if (d && !(d & 4095)) { breathe(); if (sig_waiting(cur)) return (i64)d; } size_t k = MIN(n - d, sizeof b); if (copy_in(b, (const char *)u + d, k)) return -EFAULT; tty_input(t, b, k); d += k; } return (i64)n; }
static int ptm_poll(File *f, PollCtx *c) { Tty *t = f->priv; poll_on(c, &t->rd); return (t->or_ != t->ow ? POLLIN | POLLRDNORM : 0) | POLLOUT | POLLWRNORM | (t->stopped ? POLLHUP : 0); }
static i64 ptm_ioctl(File *f, u32 c, u64 a) { Tty *t = f->priv; i32 v; if (c == 0x80045430) { u32 i = (u32)t->idx; return PUT(a, i); } if (c == 0x40045431) return 0; if (c == 0x5420) { if (GET(v, a)) return -EFAULT; t->pkt = v; return 0; } if (c == 0x5441) { char b[24]; snprintf(b, sizeof b, "/dev/pts/%d", t->idx); File *s; i64 e = file_open(-100, b, (u32)a & ~(u32)O_CLOEXEC, 0, &s); if (e) return e; return fd_add(s, a & O_CLOEXEC, 0); } if (c == 0x541b) { v = (i32)((t->ow - t->or_) & (OB - 1)); return PUT(a, v); } return tty_ioctl(f, c, a); }
static const Ops ptm_ops = { ptm_open, ptm_close, ptm_read, ptm_write, ptm_poll, ptm_ioctl, NULL };
void tty_init(void) { tty0 = tty_new(); ttys = tty_new(); if (rows) { tty0->ws[0] = (u16)rows; tty0->ws[1] = (u16)cols; tty0->ws[2] = (u16)fb.w; tty0->ws[3] = (u16)fb.h; } }

/* ---- simple devices ---- */
u64 rnd(void);
static i64 null_rd(File *f, void *u, size_t n, u64 *p) { (void)f; (void)u; (void)n; (void)p; return 0; } static i64 null_wr(File *f, const void *u, size_t n, u64 *p) { (void)f; (void)u; (void)p; return (i64)n; }
static i64 zero_rd(File *f, void *u, size_t n, u64 *p) { (void)f; (void)p; static const u8 z[PG]; for (size_t d = 0; d < n; d += PG) { if (copy_out((u8 *)u + d, z, MIN(n - d, PG))) return -EFAULT; if (!(d & 0xfffff)) { breathe(); if (cur->killed) return -EINTR; } } return (i64)n; }
static i64 full_wr(File *f, const void *u, size_t n, u64 *p) { (void)f; (void)u; (void)n; (void)p; return -ENOSPC; }
i64 rand_out(u64 u, size_t n); i64 rand_out(u64 u, size_t n) { u8 b[256]; size_t d = 0; while (d < n) { size_t k = MIN(n - d, sizeof b); rng_get(b, k); if (copy_out((u8 *)u + d, b, k)) return d ? (i64)d : -EFAULT; d += k; if (!(d & 0xffff)) breathe(); } memset(b, 0, sizeof b); __asm__ volatile("" : : "r"(b) : "memory"); return (i64)n; }
static i64 rand_rd(File *f, void *u, size_t n, u64 *p) { (void)f; (void)p; return rand_out((u64)u, MIN(n, 1ul << 25)); }
static i64 rand_wr(File *f, const void *u, size_t n, u64 *p) { (void)f; (void)p; u8 b[64]; for (size_t d = 0; d < MIN(n, 4096ul); d += 64) { size_t k = MIN(n - d, 64ul); if (copy_in(b, (const u8 *)u + d, k)) return -EFAULT; rng_add(b, k); } return (i64)n; }
static int always(File *f, PollCtx *c) { (void)f; (void)c; return POLLIN | POLLOUT | POLLRDNORM | POLLWRNORM; }
static i64 kmsg_wr(File *f, const void *u, size_t n, u64 *p) { (void)f; (void)p; char b[256]; size_t k = MIN(n, 255ul); if (copy_in(b, u, k)) return -EFAULT; ser(b, k); return (i64)n; }
static const Ops null_ops = { .read = null_rd, .write = null_wr, .poll = always }, zero_ops = { .read = zero_rd, .write = null_wr, .poll = always }, full_ops = { .read = zero_rd, .write = full_wr, .poll = always }, rand_ops = { .read = rand_rd, .write = rand_wr, .poll = always }, kmsg_ops = { .read = null_rd, .write = kmsg_wr, .poll = always };

/* ---- screen memory for programs ---- */
static i64 fb_ioctl(File *f, u32 c, u64 a) {
    (void)f; if (c == 0x4600) { u32 v[40] = { fb.w, fb.h, fb.w, fb.h, 0, 0, fb.bpp, 0, fb.rp, 8, 0, fb.gp, 8, 0, fb.bp, 8, 0, 24, 8, 0, 0, 0, fb.w * 254 / 960, fb.h * 254 / 960, 0, 10000 }; v[17] = v[18] = v[19] = v[20] = v[21] = 0; v[22] = fb.h * 254 / 960; v[23] = fb.w * 254 / 960; v[24] = 0; v[25] = 10000; return copy_out((void *)a, v, 160); }
    if (c == 0x4601) return 0;
    if (c == 0x4602) { struct { char id[16]; u64 start; u32 len, type, aux, vis; u16 xp, yp, yw; u32 line; u64 mmio; u32 ml, accel; u16 cap, r[2]; } x = { "Krox FB", fb.phys, fb.pitch * fb.h, 0, 0, 2, 0, 0, 0, fb.pitch, 0, 0, 0, 0, { 0, 0 } }; return copy_out((void *)a, &x, 80); }
    if (c == 0x4604 || c == 0x4605 || c == 0x4606 || c == 0x4611) return 0;
    return -EINVAL;
}
static i64 fb_mmap(File *f, u64 *ph, u64 off, u64 len) { (void)f; u64 max = UP((u64)fb.pitch * fb.h, PG); if (off > max || len > max - off) return -EINVAL; *ph = fb.phys + off; return 0; }
static i64 fb_wr(File *f, const void *u, size_t n, u64 *p) { (void)f; u64 max = (u64)fb.pitch * fb.h; if (*p >= max) return -ENOSPC; n = MIN(n, max - *p); if (copy_in((u8 *)P2V(fb.phys) + *p, u, n)) return -EFAULT; *p += n; return (i64)n; }
static i64 fb_rd(File *f, void *u, size_t n, u64 *p) { (void)f; u64 max = (u64)fb.pitch * fb.h; if (*p >= max) return 0; n = MIN(n, max - *p); if (copy_out(u, (u8 *)P2V(fb.phys) + *p, n)) return -EFAULT; *p += n; return (i64)n; }
static const Ops fb_ops = { .read = fb_rd, .write = fb_wr, .ioctl = fb_ioctl, .mmap = fb_mmap, .poll = always };

/* ---- keyboard and mouse, as Linux "event" devices and as letters for the console ---- */
typedef struct { i64 s, us; u16 type, code; i32 val; } Ev; typedef struct { Ev q[256]; u32 r, w; List l; bool mono; int which; } Cli;
typedef struct { const char *name; List cl; Wq wq; u8 key[96]; bool abs; u16 id[4]; } Idev; static Idev idev[2]; bool kbd_off;
static void ev(int d, u16 t, u16 c, i32 v) {
    if (!idev[d].cl.n) return; u64 n = now_ns(); EACH(i, &idev[d].cl) { Cli *k = OF(i, Cli, l); u64 x = k->mono ? n : boot_real + n; u32 nx = (k->w + 1) % 256; if (nx == k->r) continue; k->q[k->w] = (Ev){ (i64)(x / SEC), (i64)(x % SEC / 1000), t, c, v }; k->w = nx; } if (t == 1) { if (v) idev[d].key[c / 8] |= (u8)(1 << c % 8); else idev[d].key[c / 8] &= (u8)~(1 << c % 8); } if (t == 0) wq_wake(&idev[d].wq); }
static i64 in_open(File *f) { Cli *k = kzalloc(sizeof *k); k->which = f->n->arg; laddt(&idev[k->which].cl, &k->l); f->priv = k; return 0; } static void in_close(File *f) { Cli *k = f->priv; ldel(&k->l); kfree(k); }
static i64 in_read(File *f, void *u, size_t n, u64 *p) { (void)p; Cli *k = f->priv; while (k->r == k->w) { if (f->flags & O_NONBLOCK) return -EAGAIN; if (wq_sleep(&idev[k->which].wq, 0, true) == -EINTR) return -ERESTART; } size_t d = 0; while (d + sizeof(Ev) <= n && k->r != k->w) { if (copy_out((u8 *)u + d, &k->q[k->r], sizeof(Ev))) return -EFAULT; k->r = (k->r + 1) % 256; d += sizeof(Ev); } return (i64)d; }
static int in_poll(File *f, PollCtx *c) { Cli *k = f->priv; poll_on(c, &idev[k->which].wq); return k->r != k->w ? POLLIN | POLLRDNORM : 0; }
static i64 in_ioctl(File *f, u32 c, u64 a) {
    Cli *k = f->priv; Idev *d = &idev[k->which]; u32 nr = c & 255, sz = c >> 16 & 0x3fff; u8 b[96]; memset(b, 0, sizeof b); if ((c >> 8 & 255) != 'E') return -EINVAL;
#define SET(n) b[(n) / 8] |= (u8)(1 << (n) % 8)
    if (nr == 1) { u32 v = 0x10001; return PUT(a, v); } if (nr == 2) return copy_out((void *)a, d->id, 8); if (nr == 6) { size_t l = MIN(strlen(d->name) + 1, (size_t)sz); return copy_out((void *)a, d->name, l) ? -EFAULT : (i64)l; } if (nr == 7 || nr == 8) return -ENOENT; if (nr == 0x90 || nr == 0x91) return 0; if (nr == 0xa0) { i32 v; if (GET(v, a)) return -EFAULT; k->mono = v == 1; return 0; }
    if (nr == 3) { i32 v[2] = { 250, 33 }; return c >> 30 == 1 ? 0 : PUT(a, v); }     /* repeat: X does its own */
    if (nr == 0x18) return copy_out((void *)a, d->key, MIN(sz, 96u)) ? -EFAULT : (i64)MIN(sz, 96u); if (nr == 9 || nr == 0x19 || nr == 0x1b) return copy_out((void *)a, b, MIN(sz, 96u)) ? -EFAULT : (i64)MIN(sz, 96u);
    if (nr >= 0x20 && nr < 0x40) { nr -= 0x20; if (!k->which) { if (nr == 0) { SET(0); SET(1); SET(4); SET(17); SET(20); } if (nr == 1) for (int i = 1; i < 128; i++) SET(i); if (nr == 17) { SET(0); SET(1); SET(2); } } else { if (nr == 0) { SET(0); SET(1); SET(2); if (d->abs) SET(3); } if (nr == 1) { SET(0x110); SET(0x111); SET(0x112); } if (nr == 2) { if (!d->abs) { SET(0); SET(1); } SET(8); } if (nr == 3 && d->abs) { SET(0); SET(1); } } return copy_out((void *)a, b, MIN(sz, 96u)) ? -EFAULT : (i64)MIN(sz, 96u); }
    if (nr >= 0x40 && nr < 0x80 && d->abs) { i32 v[6] = { 0, 0, 65535, 0, 0, 0 }; return copy_out((void *)a, v, 24); }
    return -EINVAL;
}
static i64 in_wr(File *f, const void *u, size_t n, u64 *p) { (void)f; (void)u; (void)p; return (i64)n; }
static const Ops in_ops = { in_open, in_close, in_read, in_wr, in_poll, in_ioctl, NULL };
/* Turkish Q on the console: plain, Shift, AltGr */
static const char *const km[3][58] = {
 { 0, "\33", "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "*", "-", "\177", "\t", "q", "w", "e", "r", "t", "y", "u", "ı", "o", "p", "ğ", "ü", "\r", 0, "a", "s", "d", "f", "g", "h", "j", "k", "l", "ş", "i", "\"", 0, ",", "z", "x", "c", "v", "b", "n", "m", "ö", "ç", ".", 0, "*", 0, " " },
 { 0, "\33", "!", "'", "^", "+", "%", "&", "/", "(", ")", "=", "?", "_", "\177", "\33[Z", "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "Ğ", "Ü", "\r", 0, "A", "S", "D", "F", "G", "H", "J", "K", "L", "Ş", "İ", "é", 0, ";", "Z", "X", "C", "V", "B", "N", "M", "Ö", "Ç", ":", 0, "*", 0, " " },
 { 0, 0, ">", "£", "#", "$", "½", 0, "{", "[", "]", "}", "\\", "|", 0, 0, "@", 0, "€", 0, 0, 0, 0, 0, 0, 0, 0, "~", 0, 0, 0, "ß", 0, 0, 0, 0, 0, 0, 0, 0, "'", "<", 0, "`", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 } };
void key(u16 code, bool down); void key(u16 code, bool down) {
    static bool sh, ct, al, gr, caps; bool rep = down && idev[0].key[code / 8] >> code % 8 & 1; if (code == 119 && !down) {} ev(0, 1, code, down ? rep ? 2 : 1 : 0); ev(0, 0, 0, 0);
    if (code == 42 || code == 54) sh = down; else if (code == 29 || code == 97) ct = down; else if (code == 56) al = down; else if (code == 100) gr = down; else if (code == 58 && down && !rep) caps = !caps;
    if (down && ct && al && code == 111) power_reset();
    if (!down || kbd_off || !tty0) return;
    const char *s = NULL; static const struct { u16 c; const char *s; } sp[] = { { 103, "\33[A" }, { 108, "\33[B" }, { 106, "\33[C" }, { 105, "\33[D" }, { 102, "\33[1~" }, { 107, "\33[4~" }, { 104, "\33[5~" }, { 109, "\33[6~" }, { 110, "\33[2~" }, { 111, "\33[3~" }, { 59, "\33[[A" }, { 60, "\33[[B" }, { 61, "\33[[C" }, { 62, "\33[[D" }, { 63, "\33[[E" }, { 64, "\33[17~" }, { 65, "\33[18~" }, { 66, "\33[19~" }, { 67, "\33[20~" }, { 68, "\33[21~" }, { 96, "\r" }, { 98, "/" }, { 86, "<" } };
    if (code < 58) { bool up = sh; s = km[gr ? 2 : up][code]; if (caps && s && !gr && (code >= 16 && code <= 50) && ((s[0] | 32) >= 'a' || (u8)s[0] > 127)) s = km[!up][code]; } else for (u32 i = 0; i < NEL(sp); i++) if (sp[i].c == code) s = sp[i].s;
    if (!s && code >= 71 && code <= 83) { static const char *const kp[] = { "7", "8", "9", "-", "4", "5", "6", "+", "1", "2", "3", "0", "." }; s = kp[code - 71]; }
    if (!s) return;
    char b[8]; size_t n = 0; if (al) b[n++] = 27; if (ct && !s[1]) { char c = s[0]; if (c >= 'a' && c <= 'z') c = (char)(c - 96); else if (c >= '[' && c <= '_') c = (char)(c - 64); else if (c == ' ') c = 0; b[n++] = c; } else while (*s && n < 8) b[n++] = *s++; tty_input(tty0, b, n);
}
void kbd_irq(void) {
    static bool ext; static int skip; { u8 st = inb(0x64); if (!(st & 1) || st == 0xff || st & 0x20 /* the mouse's */) return; } u8 c = inb(0x60); if (skip) { skip--; return; } if (c == 0xe0) { ext = true; return; } if (c == 0xe1) { skip = 2; return; } if (c == 0xfa || c == 0xfe) return; bool down = !(c & 0x80); u16 k = c & 0x7f;
    if (ext) { ext = false; static const struct { u8 a; u8 b; } m[] = { { 0x1c, 96 }, { 0x1d, 97 }, { 0x35, 98 }, { 0x37, 99 }, { 0x38, 100 }, { 0x47, 102 }, { 0x48, 103 }, { 0x49, 104 }, { 0x4b, 105 }, { 0x4d, 106 }, { 0x4f, 107 }, { 0x50, 108 }, { 0x51, 109 }, { 0x52, 110 }, { 0x53, 111 }, { 0x5b, 125 }, { 0x5c, 126 }, { 0x5d, 127 }, { 0x20, 113 }, { 0x2e, 114 }, { 0x30, 115 } }; u16 r = 0; for (u32 i = 0; i < NEL(m); i++) if (m[i].a == k) r = m[i].b; if (!r) return; k = r; }
    if (k) key(k, down);
}
void serial_irq(void) { while (inb(0x3fd) & 1) { char c = (char)inb(0x3f8); if (c == 29) { extern void debug_dump(void); debug_dump(); continue; } if (ttys) tty_input(ttys, &c, 1); } }
static bool ps2_wait(bool in) { for (int i = 0; i < 100000; i++) { u8 s = inb(0x64); if (in ? !(s & 2) : s & 1) return true; } return false; }
static void aux(u8 v) { ps2_wait(true); outb(0x64, 0xd4); ps2_wait(true); outb(0x60, v); if (ps2_wait(false)) inb(0x60); }
static u8 aux_get(void) { return ps2_wait(false) ? inb(0x60) : 0; }
/* QEMU and VMware tell where the pointer is, not only how it moved: no grabbing needed */
static bool vmabs; static u32 vmcmd(u32 cmd, u32 arg, u32 *b, u32 *c, u32 *d) { u32 a = 0x564d5868, bx = arg, cx = cmd, dx = 0x5658; __asm__ volatile("inl %%dx,%%eax" : "+a"(a), "+b"(bx), "+c"(cx), "+d"(dx)); if (b) *b = bx; if (c) *c = cx; if (d) *d = dx; return a; }
static void buttons(u32 b) { static u32 was; static const u8 bit[3] = { 1, 2, 4 }; for (int i = 0; i < 3; i++) if ((b ^ was) & bit[i]) ev(1, 1, (u16)(0x110 + i), (b & bit[i]) != 0); was = b; }
static bool wheel;
void mouse_irq(void) {
    static u8 pk[4]; static int n; if ((inb(0x64) & 0x21) != 0x21) return; u8 v = inb(0x60);
    if (vmabs) { u32 s = vmcmd(40, 0, 0, 0, 0); while ((s & 0xffff) >= 4 && s >> 16 != 0xffff) { u32 x, y, z, f = vmcmd(39, 4, &x, &y, &z); ev(1, 3, 0, (i32)(x & 0xffff)); ev(1, 3, 1, (i32)(y & 0xffff)); if ((signed char)z) ev(1, 2, 8, -(i32)(signed char)z); buttons((f & 0x20 ? 1 : 0) | (f & 0x10 ? 2 : 0) | (f & 8 ? 4 : 0)); ev(1, 0, 0, 0); s = vmcmd(40, 0, 0, 0, 0); } return; }
    if (!n && !(v & 8)) return; pk[n++] = v; if (n < (wheel ? 4 : 3)) return; n = 0; i32 dx = pk[1] - (pk[0] << 4 & 256), dy = pk[2] - (pk[0] << 3 & 256); if (dx) ev(1, 2, 0, dx); if (dy) ev(1, 2, 1, -dy); if (wheel && pk[3] & 15) { i32 z = (i32)(pk[3] << 28) >> 28; ev(1, 2, 8, -z); } buttons(pk[0] & 7); ev(1, 0, 0, 0);
}
/* From USB. A pointer that says where it is and one that says how far it went may both be there; X was told at the start which of the two ours is */
void pointer_abs(void); void pointer_abs(void) { if (!idev[1].cl.n || lempty(&idev[1].cl)) { idev[1].abs = true; idev[1].name = "Krox pointer"; } }      /* only before X has looked */
void pointer_say(bool abs, i32 x, i32 y, i32 wheel_, u32 b); void pointer_say(bool abs, i32 x, i32 y, i32 wheel_, u32 b) {
    static i32 px = 32768, py = 32768, lx = -1, ly; if (lx < 0) { lx = (i32)fb.w / 2; ly = (i32)fb.h / 2; } i32 w = (i32)MAX(fb.w, 1u), h = (i32)MAX(fb.h, 1u);
    if (idev[1].abs) { if (abs) { px = x; py = y; } else if (x || y) { px = MAX(0, MIN(65535, px + x * 65535 / w)); py = MAX(0, MIN(65535, py + y * 65535 / h)); } if (abs || x || y) { ev(1, 3, 0, px); ev(1, 3, 1, py); } }
    else { if (abs) { i32 ax = (i32)((i64)x * w / 65535), ay = (i32)((i64)y * h / 65535); x = ax - lx; y = ay - ly; lx = ax; ly = ay; } if (x) ev(1, 2, 0, x); if (y) ev(1, 2, 1, y); }
    if (wheel_) ev(1, 2, 8, wheel_); buttons(b); ev(1, 0, 0, 0);
}
void input_init(void) {
    bool ps2 = inb(0x64) != 0xff;      /* computers without the old controller answer nothing but ones */
    bool mouse = false;
    if (ps2) {
        ps2_wait(true); outb(0x64, 0xad); ps2_wait(true); outb(0x64, 0xa7); for (int i = 0; i < 64 && inb(0x64) & 1; i++) inb(0x60);      /* what was typed in the start menu is no answer to us */
        ps2_wait(true); outb(0x64, 0xa9); mouse = ps2_wait(false) && !inb(0x60);      /* laptops often have no second socket, and then the keyboard would hear what is meant for the mouse */
        ps2_wait(true); outb(0x64, 0x20); u8 c = aux_get(); c = (u8)((c | 0x41) & ~0x10); c = (u8)(mouse ? (c | 2) & ~0x20 : (c & ~2) | 0x20); ps2_wait(true); outb(0x64, 0x60); ps2_wait(true); outb(0x60, c);
        ps2_wait(true); outb(0x64, 0xae); ps2_wait(true); outb(0x60, 0xf4); if (ps2_wait(false)) inb(0x60);      /* nobody may have switched the keyboard on yet */
        if (mouse) { ps2_wait(true); outb(0x64, 0xa8); aux(0xf6); aux(0xf3); aux(200); aux(0xf3); aux(100); aux(0xf3); aux(80); aux(0xf2); wheel = aux_get() == 3; aux(0xf3); aux(100); }
    }
    u32 b = 0; if (vmcmd(10, 0, &b, 0, 0) != 0xffffffff && b == 0x564d5868) { vmcmd(41, 0x45414552, 0, 0, 0); if ((vmcmd(40, 0, 0, 0, 0) & 0xffff) > 0) { vmcmd(39, 1, 0, 0, 0); vmcmd(41, 0x53424152, 0, 0, 0); vmabs = true; } }
    if (ps2) { if (mouse) aux(0xf4); for (int i = 0; i < 1000 && inb(0x64) & 1; i++) inb(0x60); extern void irq_input(bool); irq_input(mouse); }
    idev[0].name = "Krox keyboard"; idev[1].abs |= vmabs; idev[1].name = idev[1].abs ? "Krox pointer" : "Krox mouse"; for (u16 i = 0; i < 2; i++) { li(&idev[i].cl); wq_init(&idev[i].wq); idev[i].id[0] = 0x11; idev[i].id[1] = 1; idev[i].id[2] = i + 1; char p[24]; snprintf(p, sizeof p, "/dev/input/event%d", i); mkdev(p, S_CHR | 0660, MKDEV(13, 64u + i), &in_ops)->arg = i; }
}
void dev_init(void) {
    static const struct { const char *p; u32 m, r; const Ops *o; } l[] = { { "/dev/null", 0666, MKDEV(1, 3), &null_ops }, { "/dev/zero", 0666, MKDEV(1, 5), &zero_ops }, { "/dev/full", 0666, MKDEV(1, 7), &full_ops }, { "/dev/random", 0666, MKDEV(1, 8), &rand_ops }, { "/dev/urandom", 0666, MKDEV(1, 9), &rand_ops }, { "/dev/kmsg", 0644, MKDEV(1, 11), &kmsg_ops }, { "/dev/krox-radar", 0444, MKDEV(10, 200), &radar_ops }, { "/dev/krox-save", 0666, MKDEV(10, 201), &save_ops }, { "/dev/tty", 0666, MKDEV(5, 0), &curtty }, { "/dev/console", 0600, MKDEV(5, 1), &tty_ops }, { "/dev/ptmx", 0666, MKDEV(5, 2), &ptm_ops }, { "/dev/tty0", 0620, MKDEV(4, 0), &tty_ops }, { "/dev/tty1", 0620, MKDEV(4, 1), &tty_ops }, { "/dev/tty7", 0620, MKDEV(4, 7), &tty_ops }, { "/dev/ttyS0", 0620, MKDEV(4, 64), &tty_ops } };
    for (u32 i = 0; i < NEL(l); i++) mkdev(l[i].p, S_CHR | l[i].m, l[i].r, l[i].o);
    if (fb.phys) mkdev("/dev/fb0", S_CHR | 0660, MKDEV(29, 0), &fb_ops);
    mkpath("/dev/pts", S_DIR | 0755)->live = true; mkpath("/dev/shm", S_DIR | 01777); mkpath("/tmp", S_DIR | 01777)->mode = S_DIR | 01777; mkpath("/run", S_DIR | 0755); static const char *ln[][2] = { { "/dev/fd", "/proc/self/fd" }, { "/dev/stdin", "/proc/self/fd/0" }, { "/dev/stdout", "/proc/self/fd/1" }, { "/dev/stderr", "/proc/self/fd/2" } }; for (int i = 0; i < 4; i++) { Node *n = mkpath(ln[i][0], S_LNK | 0777); n->link = kstrdup(ln[i][1]); n->size = strlen(n->link); }
}
