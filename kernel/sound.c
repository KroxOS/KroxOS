/* Sound: the Intel HDA card (the one QEMU gives the machine), and for programs the PCM devices they know from ALSA.
   The card always plays 48000 pictures of two 16-bit samples a second; what a program has in another form its library (plug) turns
   into that. Every program that opens the device gets a stream of its own, and they are added up here. Nothing playing: the card
   stands still and costs nothing. */
#include "k.h"
enum { RATE = 48000, PIECE = 480, NP = 8, MAXB = 65536, MAXS = 32 };        /* the card takes pieces of 10 ms, one interrupt each */
enum { ST_OPEN, ST_SETUP, ST_PREP, ST_RUN, ST_XRUN, ST_DRAIN, ST_PAUSE };
typedef struct { bool used; int state; u32 *ring; u32 size, period; u64 hw, appl, start, stop, bound, wake, peak; Ts t0; Wq wq; } Str;
static Str strs[MAXS]; static u8 *bar; static u32 sd; static int irq = -1; static i16 *pcm; static u64 pcm_p; static u32 head_; static bool runs, have; static u32 vol = 65536 * 3 / 4; static bool mute; u32 snd_level;
#define R32(o) (*(volatile u32 *)(bar + (o)))
#define R16(o) (*(volatile u16 *)(bar + (o)))
#define R8(o) (*(volatile u8 *)(bar + (o)))
extern void map_regs(u64, u64); extern void pic_open(int);
static u32 pr(u32 at, u32 o) { outl(0xcf8, at | o); return inl(0xcfc); } static void pw(u32 at, u32 o, u32 v) { outl(0xcf8, at | o); outl(0xcfc, v); }
static void rest_ms(u64 m) { for (u64 e = now_ns() + m * 1000000; now_ns() < e;) __asm__ volatile("pause"); }

/* ---- the card ---- */
static u32 codec; static u32 verb(u32 node, u32 v) { for (int i = 0; i < 1000 && R16(0x68) & 1; i++) rest_ms(0); R16(0x68) = 2; R32(0x60) = codec << 28 | node << 20 | v; R16(0x68) = 1; for (u64 e = now_ns() + 20000000; now_ns() < e;) if ((R16(0x68) & 3) == 2) return R32(0x64); return 0; }
static u32 param(u32 node, u32 p) { return verb(node, 0xf0000 | p); }
static void loud(u32 n, u32 caps) { if (caps & 4) { u32 a = param(n, 0x12); verb(n, 0x30000 | 0xb000 | (a & 0x7f)); } if (caps & 2) verb(n, 0x30000 | 0x7000); }
/* From a socket back to what makes the signal: every part on the way is opened. */
static u32 way(u32 n, int deep) { u32 c = param(n, 9), t = c >> 20 & 15; if (!t) { loud(n, c); return n; } if (deep > 5 || !(c & 0x100)) return 0; u32 k = param(n, 14), cnt = k & 0x7f; for (u32 i = 0; i < cnt; i++) { u32 l = verb(n, 0xf0200 | (i & ~3u)) >> (i & 3) * 8 & 0xff, d = way(l, deep + 1); if (d) { if (cnt > 1) verb(n, 0x70100 | i); loud(n, c); return d; } } return 0; }
/* Its interrupt straight to the processor; the old numbered lines are dead on newer machines. */
bool msi_to(u32 *dest);
static bool msi(u32 at) { u32 dest; if (!(pr(at, 4) >> 16 & 16) || !msi_to(&dest)) return false; for (u32 p = pr(at, 0x34) & 0xfc, k = 0; p && k < 48; k++) { u32 w = pr(at, p); if ((w & 255) == 5) { bool b = w & 1 << 23; pw(at, p + 4, 0xfee00000u | dest << 12); if (b) pw(at, p + 8, 0); pw(at, p + (b ? 12 : 8), 0x46); pw(at, p, (w & ~(7u << 20)) | 1u << 16); return true; } p = w >> 8 & 0xfc; } return false; }
static void wake(u32 n) { if (param(n, 9) & 1 << 10) verb(n, 0x70500); }
static bool card(u32 at) {
    u64 b = pr(at, 0x10) & ~15u; if ((pr(at, 0x10) & 6) == 4) b |= (u64)pr(at, 0x14) << 32; if (!b) return false; pw(at, 4, ((pr(at, 4) & 0xffff) | 6) & ~(1u << 10)); map_regs(b, 0x4000); bar = P2V(b);
    if (pr(at, 4) >> 16 & 16) for (u32 p = pr(at, 0x34) & 0xfc, k = 0; p && k < 48; k++) { u32 w = pr(at, p); if ((w & 255) == 1) { if (pr(at, p + 4) & 3) { pw(at, p + 4, pr(at, p + 4) & ~3u); rest_ms(12); } break; } p = w >> 8 & 0xfc; }      /* it may be asleep */
    if ((pr(at, 0) & 0xffff) == 0x8086) pw(at, 0x78, pr(at, 0x78) & ~0x800u);      /* Intel's: it reads what we wrote, not what memory still has */
    R32(8) &= ~1u; for (int i = 0; i < 50 && R32(8) & 1; i++) rest_ms(1); rest_ms(1); R32(8) |= 1; for (int i = 0; i < 100 && !(R32(8) & 1); i++) rest_ms(1); rest_ms(2); for (int i = 0; i < 100 && !R16(14); i++) rest_ms(1); rest_ms(2); u32 got = R16(14); if (!got) return false; codec = 0; while (!(got >> codec & 1)) codec++;
    u32 r = param(0, 4), afg = 0, dac = 0; for (u32 i = r >> 16 & 255, e = i + (r & 255); i < e; i++) if ((param(i, 5) & 255) == 1) afg = i; if (!afg) return false; verb(afg, 0x70500); rest_ms(10); r = param(afg, 4); for (u32 i = r >> 16 & 255, e = i + (r & 255); i < e; i++) wake(i); rest_ms(10);
    for (u32 i = r >> 16 & 255, e = i + (r & 255); i < e; i++) { u32 c = param(i, 9); if ((c >> 20 & 15) != 4 || !(param(i, 12) & 0x10)) continue; u32 cfg = verb(i, 0xf1c00); if (cfg >> 30 == 1 || (cfg >> 20 & 15) > 2) continue; u32 d = way(i, 0); if (!d) continue; verb(i, 0x707c0); verb(i, 0x70c02); dac = d; verb(d, 0x70610); verb(d, 0x20011); }
    if (!dac) return false; u32 n = UP(PIECE * 4 * NP + 256, PG) / PG; pcm_p = pcontig(n); pcm = P2V(pcm_p); memset(pcm, 0, n * PG); u32 *l = (u32 *)((u8 *)pcm + PIECE * 4 * NP); for (u32 i = 0; i < NP; i++) { u64 a = pcm_p + i * PIECE * 4; l[i * 4] = (u32)a; l[i * 4 + 1] = (u32)(a >> 32); l[i * 4 + 2] = PIECE * 4; l[i * 4 + 3] = 1; }
    sd = 0x80 + (R16(0) >> 8 & 15) * 0x20; if (msi(at)) { irq = -2; return true; } irq = (int)(pr(at, 0x3c) & 255); if (irq <= 0 || irq > 15) return false; pic_open(irq); return true;
}
static void mix(u32 k) {
    i16 *o = pcm + k * PIECE * 2; static i32 sum[PIECE * 2]; memset(sum, 0, sizeof sum); u32 top = 0;
    for (int i = 0; i < MAXS; i++) { Str *s = &strs[i]; if (!s->used || (s->state != ST_RUN && s->state != ST_DRAIN)) continue; u64 left = s->appl - s->hw; u32 n = (u32)MIN(left, (u64)PIECE); u32 at = (u32)(s->hw % s->size); for (u32 j = 0; j < n; j++) { u32 v = s->ring[at]; if (++at == s->size) at = 0; sum[j * 2] += (i16)v; sum[j * 2 + 1] += (i16)(v >> 16); } s->hw += n; if (s->state == ST_DRAIN ? s->hw == s->appl : n < PIECE && s->stop < s->bound) s->state = s->state == ST_DRAIN ? ST_SETUP : ST_XRUN; if (s->state != ST_RUN || s->size - (s->appl - s->hw) >= s->wake) wq_wake(&s->wq); }
    i64 g = mute ? 0 : vol; for (u32 j = 0; j < PIECE * 2; j++) { i32 v = (i32)(sum[j] * g >> 16); v = v > 32767 ? 32767 : v < -32768 ? -32768 : v; o[j] = (i16)v; u32 a = (u32)(v < 0 ? -v : v); if (a > top) top = a; } snd_level = top;
}
static bool any(void) { for (int i = 0; i < MAXS; i++) if (strs[i].used && (strs[i].state == ST_RUN || strs[i].state == ST_DRAIN)) return true; return false; }
static int quiet; static void go(void) {
    if (runs || !have) return; R8(sd) = 1; for (int i = 0; i < 100 && !(R8(sd) & 1); i++) rest_ms(0); R8(sd) = 0; for (int i = 0; i < 100 && R8(sd) & 1; i++) rest_ms(0); head_ = 0; for (u32 i = 0; i < 3; i++) mix(head_++); memset(pcm + head_ * PIECE * 2, 0, (NP - head_) * PIECE * 4ul); quiet = 0;
    u64 l = pcm_p + PIECE * 4 * NP; R32(sd + 8) = PIECE * 4 * NP; R16(sd + 12) = NP - 1; R16(sd + 0x12) = 0x11; R32(sd + 0x18) = (u32)l; R32(sd + 0x1c) = (u32)(l >> 32); R8(sd + 2) = 1 << 4; R8(sd + 3) = 0x1c; R32(0x20) = 1u << 31 | 1u << ((sd - 0x80) / 0x20); runs = true; R8(sd) = 4 | 2;
}
/* A piece is played: the one three further on is made. */
void snd_irq(int n) {
    if (n != irq || !have) return; u8 s = R8(sd + 3); if (!(s & 0x1c)) return; R8(sd + 3) = s & 0x1c; if (!runs) return; u32 now = R32(sd + 4) / (PIECE * 4) % NP;
    for (u32 i = 0; i < NP && (head_ + NP - now) % NP < 3; i++) { mix(head_); head_ = (head_ + 1) % NP; } if (any()) quiet = 0; else if (++quiet > NP) { R8(sd) = 0; runs = false; snd_level = 0; }
}

/* ---- what ALSA programs expect ---- */
typedef struct { u32 min, max, fl; } Iv; enum { IO_MIN = 1, IO_MAX = 2, IV_INT = 4, IV_NONE = 8 };
typedef struct { u32 flags; u32 mask[8][8]; Iv iv[21]; u32 rmask, cmask, info, msbits, rnum, rden; u64 fifo; u8 sync[16], z[48]; } Hw;
enum { PT = 4, PS, PB, PN, BT, BS, BB, TT };                                  /* intervals: 0 bits, 1 bits of both, 2 channels, 3 rate */
static bool cut(Iv *a, u64 lo, bool ol, u64 hi, bool oh, bool whole) {
    Iv b = *a; if (lo > b.min || (lo == b.min && ol)) { if (lo > 0xffffffff) return false; if (lo > b.min) b.fl &= ~(u32)IO_MIN; b.min = (u32)lo; if (ol) b.fl |= IO_MIN; } if (hi < b.max || (hi == b.max && oh)) { if (hi < b.max) b.fl &= ~(u32)IO_MAX; b.max = (u32)hi; if (oh) b.fl |= IO_MAX; }
    if (whole) b.fl |= IV_INT; if (b.fl & IV_INT) { if (b.fl & IO_MIN) { b.min++; b.fl &= ~(u32)IO_MIN; } if (b.fl & IO_MAX) { if (!b.max) return false; b.max--; b.fl &= ~(u32)IO_MAX; } } if (b.min > b.max || (b.min == b.max && b.fl & (IO_MIN | IO_MAX))) { a->fl |= IV_NONE; return false; } *a = b; return true;
}
/* time in microseconds = pictures * 125 / 6 */
static bool t_of(Iv *t, const Iv *s) { return cut(t, s->min * 125ul / 6, s->min * 125ul % 6, UP(s->max * 125ul, 1) / 6 + (s->max * 125ul % 6 != 0), s->max * 125ul % 6, false); }
static bool s_of(Iv *s, const Iv *t) { u64 lo = t->min * 6ul, hi = t->max * 6ul; u64 a = lo / 125 + (lo % 125 || t->fl & IO_MIN), b = hi / 125; if (!(hi % 125) && t->fl & IO_MAX && b) b--; if (lo % 125 == 0 && !(t->fl & IO_MIN)) a = lo / 125; return cut(s, a, false, b, false, true); }
static i64 refine(Hw *h) {
    static const u8 bit[3] = { 9 /* in turns, through memory or by write */, 4 /* S16_LE */, 1 }; for (int i = 0; i < 3; i++) { u32 b = h->mask[i][0] & bit[i]; memset(h->mask[i], 0, 32); h->mask[i][0] = b; if (!b) return -EINVAL; } Iv *v = h->iv; static const u32 fix[4] = { 16, 32, 2, RATE }; for (int i = 0; i < 4; i++) if (!cut(&v[i], fix[i], false, fix[i], false, true)) return -EINVAL;
    if (!cut(&v[PS], 128, false, MAXB / 2, false, true) || !cut(&v[BS], 2 * PIECE, false, MAXB, false, true) || !cut(&v[PN], 2, false, 64, false, true)) return -EINVAL;
    for (int k = 0; k < 12; k++) { Iv was[8]; memcpy(was, v + PT, sizeof was); bool ok = true;
        for (int b = 0; b < 2; b++) { Iv *t = &v[b ? BT : PT], *s = &v[b ? BS : PS], *y = &v[b ? BB : PB]; ok = ok && s_of(s, t) && cut(s, UP(y->min, 4) / 4, false, y->max / 4, false, true) && cut(y, s->min * 4ul, false, s->max * 4ul, false, true) && t_of(t, s); }
        Iv *p = &v[PS], *b = &v[BS], *n = &v[PN]; ok = ok && cut(n, (b->min + (u64)p->max - 1) / p->max, false, b->max / MAX(p->min, 1u), false, true) && cut(b, (u64)p->min * n->min, false, (u64)p->max * n->max, false, true) && cut(p, (b->min + (u64)n->max - 1) / n->max, false, b->max / n->min, false, true); if (!ok) return -EINVAL; if (!memcmp(was, v + PT, sizeof was)) break; }
    h->info = 0x00010000 | 0x00000100 | 0x00080000 | 3; h->msbits = 16; h->rnum = RATE; h->rden = 1; h->fifo = 0; h->cmask = h->rmask; h->rmask = 0; return 0;      /* in turns, whole blocks, may pause */
}
static i64 choose(Hw *h) { i64 e = refine(h); if (e) return e; if (h->mask[0][0] & 1) h->mask[0][0] = 1; Iv *v = h->iv; for (u32 p = v[PS].min; p <= v[PS].max; p++) { Hw *t = kmalloc(sizeof *t); *t = *h; if (cut(&t->iv[PS], p, false, p, false, true) && !refine(t)) { u32 n = MIN(t->iv[PN].max, t->iv[BS].max / p); if (n >= t->iv[PN].min && cut(&t->iv[BS], (u64)p * n, false, (u64)p * n, false, true) && !refine(t)) { *h = *t; kfree(t); return 0; } } kfree(t); if (p - v[PS].min > 512) break; } return -EINVAL; }
static u64 avail(Str *s) { return s->size - (s->appl - s->hw); }
static i64 state_err(Str *s) { return s->state == ST_XRUN ? -EPIPE : s->state < ST_PREP ? -77 /* EBADFD */ : 0; }
static i64 start(Str *s) { if (s->state != ST_PREP) return s->state == ST_XRUN ? -EPIPE : -77; if (s->appl == s->hw) return -EPIPE; s->state = ST_RUN; s->t0 = ns_ts(now_ns()); go(); return 0; }
static i64 pour(Str *s, u64 u, u64 n, bool nb) {
    u64 done = 0; while (done < n) { i64 e = state_err(s); if (e) return done ? (i64)done : e; u64 a = avail(s); if (!a) { if (s->state == ST_PREP && s->appl > s->hw) { start(s); } if (nb) return done ? (i64)done : -EAGAIN; if (wq_sleep(&s->wq, now_ns() + 10 * SEC, true) == -EINTR) return done ? (i64)done : -EINTR; if (!avail(s) && s->state == ST_RUN && !runs) return -EIO; continue; }
        u32 at = (u32)(s->appl % s->size); u64 k = MIN(MIN(a, n - done), (u64)(s->size - at)); if (copy_in(s->ring + at, (const void *)(u + done * 4), k * 4)) return done ? (i64)done : -EFAULT; s->appl += k; done += k; if (s->state == ST_PREP && s->appl - s->hw >= s->start) start(s); }
    return (i64)done;
}
static i64 p_open(File *f) { if (!have) return -ENODEV; if ((f->flags & O_ACC) == 0) return -EINVAL; for (int i = 0; i < MAXS; i++) if (!strs[i].used) { u32 *r = strs[i].ring; memset(&strs[i], 0, sizeof strs[i]); strs[i].ring = r ? r : P2V(pcontig(MAXB * 4 / PG)); strs[i].used = true; wq_init(&strs[i].wq); f->priv = &strs[i]; return 0; } return -EBUSY; }
static void p_close(File *f) { Str *s = f->priv; if (!s) return; s->used = false; wq_free(&s->wq); }      /* the memory stays with the place: a program may still see it */
static i64 p_mmap(File *f, u64 *phys, u64 off, u64 len) { Str *s = f->priv; if (off >= 0x80000000ul || off & (PG - 1) || off + len > MAXB * 4ul || !s->size) return -ENXIO; *phys = (V2P(s->ring) + off) | 1; return 0; }      /* the state is asked for instead (SYNC_PTR) */
static int p_poll(File *f, PollCtx *c) { Str *s = f->priv; if (c) poll_on(c, &s->wq); if (s->state < ST_PREP || s->state == ST_XRUN) return POLLOUT | POLLWRNORM | POLLERR; return avail(s) >= MAX(s->wake, 1ul) ? POLLOUT | POLLWRNORM : 0; }
static void p_info(u8 *b, u32 dev) { memset(b, 0, 288); ((u32 *)b)[0] = dev; memcpy(b + 16, "Krox", 5); memcpy(b + 80, "KroxOS mixer", 13); memcpy(b + 160, "subdevice #0", 13); u32 n = MAXS; memcpy(b + 200, &n, 4); memcpy(b + 204, &n, 4); }
static i64 p_ioctl(File *f, u32 c, u64 u) {
    Str *s = f->priv; switch (c) {
    case 0x80044100: { u32 v = 0x02000f; return PUT(u, v); } case 0x81204101: { u8 b[288]; p_info(b, 0); return copy_out((void *)u, b, 288); } case 0x40044102: case 0x40044103: case 0x40044104: return 0;
    case 0xc2604110: case 0xc2604111: { Hw *h = kmalloc(sizeof *h); i64 e = copy_in(h, (void *)u, sizeof *h); if (!e) e = c & 1 ? choose(h) : refine(h); if (!e && c & 1) { if (s->state == ST_RUN || s->state == ST_DRAIN) e = -77; else { s->size = h->iv[BS].min; s->period = h->iv[PS].min; memset(s->ring, 0, MAXB * 4ul); s->hw = s->appl = 0; s->state = ST_SETUP; s->wake = s->period; s->start = 1; s->stop = s->size; s->bound = s->size; while (s->bound * 2 <= 0x7ffffffffffffffful - s->size) s->bound *= 2; } } if (!e || e == -EINVAL) if (copy_out((void *)u, h, sizeof *h)) e = -EFAULT; kfree(h); return e; }
    case 0x4112: if (s->state != ST_SETUP && s->state != ST_PREP) return -77; s->state = ST_OPEN; return 0;
    case 0xc0884113: { struct { i32 ts; u32 step, slp, pad; u64 amin, align, start, stop, sth, ssz, bound; u32 proto, tt; u8 z[56]; } w; if (GET(w, u)) return -EFAULT; if (s->state == ST_OPEN) return -77; if (!w.amin) return -EINVAL; s->wake = w.amin; s->start = w.start; s->stop = w.stop; w.bound = s->bound; return PUT(u, w); }
    case 0x80984120: case 0xc0984124: { u8 b[152]; memset(b, 0, 152); Ts n = ns_ts(now_ns()); u64 a = s->size ? avail(s) : 0, dl = s->appl - s->hw + (s->state == ST_RUN ? 2 * PIECE : 0); *(i32 *)b = s->state; memcpy(b + 8, &s->t0, 16); memcpy(b + 24, &n, 16); memcpy(b + 40, &s->appl, 8); memcpy(b + 48, &s->hw, 8); memcpy(b + 56, &dl, 8); memcpy(b + 64, &a, 8); memcpy(b + 72, &a, 8); memcpy(b + 96, &n, 16); return copy_out((void *)u, b, 152); }
    case 0x80184132: { struct { u32 ch, pad; i64 off; u32 first, step; } y; if (GET(y, u)) return -EFAULT; if (y.ch > 1) return -EINVAL; y.off = 0; y.first = y.ch * 16; y.step = 32; return PUT(u, y); }
    case 0x80084121: { i64 e = state_err(s); if (e) return e; u64 d = s->appl - s->hw + (s->state == ST_RUN ? 2 * PIECE : 0); return PUT(u, d); } case 0x4122: return state_err(s);
    case 0xc0884123: { struct { u32 fl, pad; i32 state, p1; u64 hw; Ts ts; i32 sus, p2; Ts at; u64 z1; u64 appl, amin; u64 z2[6]; } y; if (sizeof y != 136) return -EINVAL; if (GET(y, u)) return -EFAULT; if (!(y.fl & 2)) { if (s->size && y.appl - s->hw <= s->size) s->appl = y.appl; } else y.appl = s->appl; if (!(y.fl & 4)) s->wake = MAX(y.amin, 1ul); else y.amin = s->wake; y.state = s->state; y.hw = s->hw; y.ts = y.at = ns_ts(now_ns()); y.sus = 0; i64 e = PUT(u, y); return e ? e : y.fl & 1 && s->state == ST_XRUN ? -EPIPE : 0; }
    case 0x4140: case 0x4147: if (s->state == ST_OPEN) return -77; s->hw = s->appl = 0; s->state = ST_PREP; return 0; case 0x4141: s->appl = s->hw; return 0; case 0x4142: return start(s);
    case 0x4143: if (s->state == ST_OPEN) return -77; s->state = ST_SETUP; s->appl = s->hw; wq_wake(&s->wq); return 0;
    case 0x4144: if (s->state == ST_OPEN) return -77; if (s->state == ST_PREP && s->appl > s->hw) start(s); if (s->state == ST_RUN) s->state = ST_DRAIN; if (f->flags & O_NONBLOCK) return s->state == ST_DRAIN ? -EAGAIN : 0; while (s->state == ST_DRAIN) if (wq_sleep(&s->wq, now_ns() + 5 * SEC, true) == -EINTR) return -EINTR; s->state = ST_SETUP; return 0;
    case 0x40044145: if (u && s->state == ST_RUN) s->state = ST_PAUSE; else if (!u && s->state == ST_PAUSE) { s->state = ST_RUN; go(); } else return -77; return 0; case 0x4148: if (s->state < ST_PREP) return -77; s->state = ST_XRUN; return 0;
    case 0x40084146: case 0x40084149: { u64 n; if (GET(n, u)) return -EFAULT; n = MIN(n, c == 0x40084146 ? s->appl - s->hw : avail(s)); if (c == 0x40084146) s->appl -= n; else s->appl += n; return PUT(u, n) ? -EFAULT : (i64)n; }
    case 0x40184150: { struct { i64 r; u64 b, n; } x; if (GET(x, u)) return -EFAULT; i64 r = state_err(s); if (!r) r = pour(s, x.b, x.n, f->flags & O_NONBLOCK); x.r = r < 0 ? 0 : r; if (PUT(u, x)) return -EFAULT; return r < 0 ? r : 0; }
    } return -ENOTTY;
}
static i64 c_ioctl(File *f, u32 c, u64 u) {
    (void)f; if (!have) return -ENODEV; switch (c) { case 0x80045500: { u32 v = 0x020009; return PUT(u, v); } case 0x81785501: { u8 b[376]; memset(b, 0, 376); memcpy(b + 8, "Krox", 5); memcpy(b + 24, "krox", 5); memcpy(b + 40, "KroxOS", 7); memcpy(b + 72, "KroxOS sound on Intel HDA", 26); memcpy(b + 168, "KroxOS", 7); return copy_out((void *)u, b, 376); }
    case 0x80045530: { i32 d; if (GET(d, u)) return -EFAULT; d = d < 0 ? 0 : -1; return PUT(u, d); } case 0xc1205531: { u8 b[288]; if (copy_in(b, (void *)u, 288)) return -EFAULT; u32 *q = (u32 *)b; if (q[0] || q[2]) return -ENOENT; p_info(b, 0); return copy_out((void *)u, b, 288); } case 0x40045532: case 0xc0045516: return 0; case 0xc0505510: { u32 z[4] = { 0 }; u32 h[4]; if (GET(h, u)) return -EFAULT; h[2] = h[3] = 0; (void)z; return PUT(u, h); } case 0xc0045520: case 0xc0045540: { i32 d = -1; return PUT(u, d); } } return -ENOTTY;
}
static int c_poll(File *f, PollCtx *c) { (void)f; (void)c; return 0; } static const Ops pcm_ops = { .open = p_open, .close = p_close, .poll = p_poll, .ioctl = p_ioctl, .mmap = p_mmap }, ctl_ops = { .poll = c_poll, .ioctl = c_ioctl };
/* /dev/krox-volume: "VOLUME MUTED LEVEL", and the same to write: 0..100, or "mute 1" */
static i64 v_read(File *f, void *u, size_t n, u64 *pos) { (void)f; char b[40]; int k = snprintf(b, sizeof b, "%u %d %u\n", (vol * 100 + 32768) >> 16, mute, snd_level); if (*pos >= (u64)k) return 0; n = MIN(n, (size_t)k - *pos); if (copy_out(u, b + *pos, n)) return -EFAULT; *pos += n; return (i64)n; }
static i64 v_write(File *f, const void *u, size_t n, u64 *pos) { (void)f; (void)pos; char b[16] = ""; if (copy_in(b, u, MIN(n, sizeof b - 1))) return -EFAULT; if (!strncmp(b, "mute ", 5)) { mute = b[5] == '1'; return (i64)n; } u32 v = 0; const char *p = b; if (*p < '0' || *p > '9') return -EINVAL; while (*p >= '0' && *p <= '9') v = v * 10 + (u32)(*p++ - '0'); vol = MIN(v, 100u) * 65536 / 100; return (i64)n; }
static const Ops vol_ops = { .read = v_read, .write = v_write };
static void look(u32 bus, int deep) { for (u32 d = 0; d < 32 && !have; d++) for (u32 fn = 0; fn < 8 && !have; fn++) { u32 at = 1u << 31 | bus << 16 | d << 11 | fn << 8, id = pr(at, 0); if (id == ~0u) { if (!fn) break; continue; } u32 cls = pr(at, 8) >> 16, hdr = pr(at, 12) >> 16 & 255; if (cls == 0x604 && deep < 8) { u32 sub = pr(at, 0x18) >> 8 & 255; if (sub > bus) look(sub, deep + 1); } if (cls == 0x403 && card(at)) have = true; if (!fn && !(hdr & 0x80)) break; } }
void snd_init(void) { look(0, 0); if (!have) return; mkdev("/dev/snd/controlC0", S_CHR | 0666, MKDEV(116, 0), &ctl_ops); mkdev("/dev/snd/pcmC0D0p", S_CHR | 0666, MKDEV(116, 16), &pcm_ops); mkdev("/dev/krox-volume", S_CHR | 0666, MKDEV(10, 202), &vol_ops); if (irq == -2) kprintf("Sound: Intel HDA\n"); else kprintf("Sound: Intel HDA, interrupt %d\n", irq); }
