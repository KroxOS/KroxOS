/* krox.h: the whole SDK for native KroxOS apps, in one file and without a C library.
   An app is one static ELF file for x86-64. It talks to the system only through the calls listed in ABI.md, which are the same on
   both kernels of KroxOS, so the same file runs on each of them, loaded from the folder it lies in.

     #include "krox.h"
     int main(void) {
         kx_open("Merhaba", 480, 320);
         for (KxEvent e; kx_running(); kx_show()) {
             while (kx_event(&e)) if (e.type == KX_KEY && e.key == KX_ESC) kx_close();
             kx_clear(kx_theme.base); kx_text(40, 140, 32, kx_theme.text, "Merhaba!");
         }
     }

   Colours are 0xRRGGBB. Sizes and places are in points of the screen. Text is UTF-8 (Turkish letters are there). */
#ifndef KROX_H
#define KROX_H
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define KX_ABI 1
/* The loader reads this note: "KroxOS", the version of the ABI. */
__asm__(".pushsection .note.krox,\"a\",@note\n.balign 4\n.long 7, 4, 1\n.asciz \"KroxOS\"\n.balign 4\n.long 1\n.popsection");

/* ================= calls ================= */
static inline long kx_sys(long n, long a, long b, long c, long d, long e, long f) { long r; register long r10 __asm__("r10") = d, r8 __asm__("r8") = e, r9 __asm__("r9") = f; __asm__ volatile("syscall" : "=a"(r) : "a"(n), "D"(a), "S"(b), "d"(c), "r"(r10), "r"(r8), "r"(r9) : "rcx", "r11", "memory"); return r; }
#define KX3(n, a, b, c) kx_sys(n, (long)(a), (long)(b), (long)(c), 0, 0, 0)
enum { SYS_read = 0, SYS_write, SYS_open, SYS_close, SYS_poll = 7, SYS_mmap = 9, SYS_munmap = 11, SYS_shmget = 29, SYS_shmat, SYS_shmctl, SYS_nanosleep = 35, SYS_getpid = 39, SYS_socket = 41, SYS_connect, SYS_uname = 63, SYS_fsync = 74, SYS_rename = 82, SYS_mkdir = 83, SYS_clock_gettime = 228, SYS_exit_group = 231, SYS_getrandom = 318 };
void *memset(void *d, int c, size_t n); void *memcpy(void *d, const void *s, size_t n); void *memmove(void *d, const void *s, size_t n); int memcmp(const void *a, const void *b, size_t n);
__attribute__((weak)) void *memset(void *d, int c, size_t n) { void *r = d; __asm__ volatile("rep stosb" : "+D"(d), "+c"(n) : "a"(c) : "memory"); return r; }
__attribute__((weak)) void *memcpy(void *d, const void *s, size_t n) { void *r = d; __asm__ volatile("rep movsb" : "+D"(d), "+S"(s), "+c"(n) : : "memory"); return r; }
__attribute__((weak)) void *memmove(void *d, const void *s, size_t n) { if (d <= s || (char *)d >= (const char *)s + n) return memcpy(d, s, n); unsigned char *a = d; const unsigned char *b = s; while (n--) a[n] = b[n]; return d; }
__attribute__((weak)) int memcmp(const void *a, const void *b, size_t n) { const unsigned char *x = a, *y = b; for (; n; n--, x++, y++) if (*x != *y) return *x - *y; return 0; }
static inline size_t kx_len(const char *s) { size_t n = 0; while (s[n]) n++; return n; }
static inline bool kx_same(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }
static char **kx_envp;
static inline const char *kx_env(const char *k) { size_t n = kx_len(k); for (char **e = kx_envp; e && *e; e++) if (!memcmp(*e, k, n) && (*e)[n] == '=') return *e + n + 1; return NULL; }
__attribute__((noreturn)) static inline void kx_exit(int c) { for (;;) kx_sys(SYS_exit_group, c, 0, 0, 0, 0, 0); }
static inline void *kx_alloc(size_t n) { long p = kx_sys(SYS_mmap, 0, (long)n, 3, 0x22, -1, 0); return p < 0 && p > -4096 ? NULL : (void *)p; }      /* zeroed; give it back with kx_free */
static inline void kx_free(void *p, size_t n) { KX3(SYS_munmap, p, n, 0); }
static inline double kx_time(void) { long t[2] = { 0, 0 }; KX3(SYS_clock_gettime, 1, t, 0); return (double)t[0] * 1000 + (double)t[1] / 1e6; }      /* ms */
static inline void kx_sleep(double ms) { if (ms <= 0) return; long t[2] = { (long)(ms / 1000), (long)(ms * 1e6) % 1000000000 }; KX3(SYS_nanosleep, t, 0, 0); }
static inline uint32_t kx_rand(void) { static uint32_t s; if (!s) { KX3(SYS_getrandom, &s, 4, 0); s |= 1; } s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
static inline double kx_random(double a, double b) { return a + (b - a) * (kx_rand() >> 8) / 16777215.; }

/* ================= text without a library ================= */
/* %s %d %u %c %x %f (with .N) %% and widths. */
static inline int kx_vprint(char *o, size_t n, const char *f, va_list v) {
    size_t k = 0;
#define KXP(c) do { if (k + 1 < n) o[k++] = (char)(c); } while (0)
    for (; *f; f++) { if (*f != '%') { KXP(*f); continue; } f++; bool z = *f == '0', left = *f == '-'; if (left) f++; int w = 0, p = -1; while (*f >= '0' && *f <= '9') w = w * 10 + *f++ - '0'; if (*f == '.') { p = 0; f++; while (*f >= '0' && *f <= '9') p = p * 10 + *f++ - '0'; } bool l = false; while (*f == 'l') { l = true; f++; } char b[400]; const char *s = b; size_t m = 0;
        if (*f == 's') { s = va_arg(v, const char *); if (!s) s = "-"; m = kx_len(s); if (p >= 0 && m > (size_t)p) m = (size_t)p; } else if (*f == 'c') { b[m++] = (char)va_arg(v, int); } else if (*f == '%') b[m++] = '%';
        else if (*f == 'f') { double d = va_arg(v, double); if (p < 0) p = 2; if (p > 12) p = 12; bool neg = d < 0; if (neg) d = -d; if (d != d || d > 9e17) { b[m++] = d != d ? '?' : '*'; } else { double h = .5; for (int i = 0; i < p; i++) h /= 10; d += h; uint64_t i = (uint64_t)d; double r = d - (double)i; char t[24]; int q = 0; do t[q++] = (char)('0' + i % 10); while (i /= 10); if (neg) b[m++] = '-'; while (q) b[m++] = t[--q]; if (p) b[m++] = '.'; while (p--) { r *= 10; int g = (int)r; if (g > 9) g = 9; b[m++] = (char)('0' + g); r -= g; } } }
        else if (*f == 'd' || *f == 'u' || *f == 'x') { uint64_t u; bool neg = false; if (*f == 'd') { long x = l ? va_arg(v, long) : va_arg(v, int); neg = x < 0; u = neg ? 0 - (uint64_t)x : (uint64_t)x; } else u = l ? va_arg(v, unsigned long) : va_arg(v, unsigned); unsigned base = *f == 'x' ? 16 : 10; char t[24]; int q = 0; do t[q++] = "0123456789abcdef"[u % base]; while (u /= base); if (neg) b[m++] = '-'; while (q) b[m++] = t[--q]; } else { KXP('%'); if (*f) KXP(*f); else break; continue; }
        if (!left) for (int i = (int)m; i < w; i++) KXP(z ? '0' : ' '); for (size_t i = 0; i < m; i++) KXP(s[i]); if (left) for (int i = (int)m; i < w; i++) KXP(' '); }
    if (n) o[k] = 0; return (int)k;
}
__attribute__((format(printf, 3, 4))) static inline int kx_print(char *o, size_t n, const char *f, ...) { va_list v; va_start(v, f); int r = kx_vprint(o, n, f, v); va_end(v); return r; }
__attribute__((format(printf, 1, 2))) static inline void kx_log(const char *f, ...) { char b[1024]; va_list v; va_start(v, f); int r = kx_vprint(b, sizeof b, f, v); va_end(v); KX3(SYS_write, 2, b, r); }
static inline double kx_number(const char **s) { double v = 0, k = 1; while (**s >= '0' && **s <= '9') v = v * 10 + *(*s)++ - '0'; if (**s == '.' || **s == ',') { (*s)++; while (**s >= '0' && **s <= '9') v += (k /= 10) * (*(*s)++ - '0'); } return v; }

/* ================= files of the app ================= */
/* An app keeps its files in one folder that the loader names in KROX_DATA; with the app they are gone. */
static inline bool kx_data_path(char *o, size_t n, const char *name) { const char *d = kx_env("KROX_DATA"); if (!d) return false; kx_print(o, n, "%s/%s", d, name); return true; }
static inline long kx_load(const char *name, void *b, size_t n) { char p[600]; if (!kx_data_path(p, sizeof p, name)) return -1; long f = KX3(SYS_open, p, 0x80000, 0); if (f < 0) return f; size_t k = 0; long r; while (k < n && (r = KX3(SYS_read, f, (char *)b + k, n - k)) > 0) k += (size_t)r; KX3(SYS_close, f, 0, 0); return (long)k; }
/* Whole or not at all: a new file, on the disk, then in the place of the old one. */
static inline bool kx_save(const char *name, const void *b, size_t n) { char p[600], t[610]; if (!kx_data_path(p, sizeof p, name)) return false; kx_print(t, sizeof t, "%s.new", p); long f = KX3(SYS_open, t, 0x80000 | 0101 | 01000, 0600); if (f < 0) return false; size_t k = 0; while (k < n) { long r = KX3(SYS_write, f, (const char *)b + k, n - k); if (r <= 0) break; k += (size_t)r; } KX3(SYS_fsync, f, 0, 0); KX3(SYS_close, f, 0, 0); return k == n && KX3(SYS_rename, t, p, 0) == 0; }

/* ================= numbers ================= */
static inline double kx_abs(double x) { return x < 0 ? -x : x; } static inline double kx_min(double a, double b) { return a < b ? a : b; } static inline double kx_max(double a, double b) { return a > b ? a : b; } static inline double kx_clamp(double x, double a, double b) { return x < a ? a : x > b ? b : x; }
static inline double kx_sqrt(double x) { __asm__("sqrtsd %0, %0" : "+x"(x)); return x; }
static inline double kx_sin(double x) { double r; __asm__("fldl %1; fsin; fstpl %0" : "=m"(r) : "m"(x)); return r; } static inline double kx_cos(double x) { double r; __asm__("fldl %1; fcos; fstpl %0" : "=m"(r) : "m"(x)); return r; }

/* ================= the window ================= */
typedef enum { KX_NONE, KX_KEY, KX_KEYUP, KX_DOWN, KX_UP, KX_MOVE, KX_WHEEL, KX_SIZE, KX_FOCUS, KX_CLOSE } KxType;
enum { KX_ESC = 0xff1b, KX_ENTER = 0xff0d, KX_BACK = 0xff08, KX_TAB = 0xff09, KX_LEFT = 0xff51, KX_UPKEY, KX_RIGHT, KX_DOWNKEY, KX_DEL = 0xffff, KX_SPACE = ' ' };
typedef struct { KxType type; int x, y, button; uint32_t key; /* the letter, or one of the names above */ bool shift, ctrl; } KxEvent;
typedef struct { uint32_t base, panel, raised, line, text, muted, accent, on; bool light; } KxTheme;
static KxTheme kx_theme = { 0x0e1014, 0x15171c, 0x1d2027, 0x2a2e37, 0xf2f3f5, 0x9aa0aa, 0xff5a43, 0xffffff, false };
static uint32_t *kx_px; static int kx_w, kx_h; static struct { int fd; uint32_t id, win, gc, base, mask, shmseg, proto, del, look, root, utf8; uint8_t depth, shm, shmev; uint32_t visual, map[256][4]; uint8_t in[65536]; size_t n; KxEvent q[256]; int qa, qb; bool on, dead, busy; int shmid; size_t room; double next; uint16_t seq; } kx_x;
static inline void kx_send(const void *b, size_t n) { while (n) { long r = KX3(SYS_write, kx_x.fd, b, n); if (r <= 0) { if (r == -4) continue; kx_x.dead = true; return; } b = (const char *)b + r; n -= (size_t)r; } }
#define KX_REQ(op, extra, ...) do { uint32_t q_[] = { 0, __VA_ARGS__ }; q_[0] = (uint32_t)(op) | (uint32_t)(sizeof q_ / 4 + (extra)) << 16; kx_x.seq++; kx_send(q_, sizeof q_); } while (0)
static inline void kx_pad(size_t n) { static const char z[4]; if (n & 3) kx_send(z, 4 - (n & 3)); }
static inline void kx_push(KxEvent e) { int n = (kx_x.qb + 1) & 255; if (n != kx_x.qa) { kx_x.q[kx_x.qb] = e; kx_x.qb = n; } }
static inline uint32_t kx_u32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; } static inline uint16_t kx_u16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static inline uint32_t kx_sym(uint32_t s) { if (s >= 0x1000100 && s < 0x1110000) return s - 0x1000000; static const uint16_t l9[][2] = { { 0x2b9, 0x131 }, { 0x2bb, 0x11f }, { 0x2ab, 0x11e }, { 0x2a9, 0x130 }, { 0x1ba, 0x15f }, { 0x1aa, 0x15e }, { 0x20ac, 0x20ac } }; for (int i = 0; i < 7; i++) if (l9[i][0] == s) return l9[i][1]; if (s >= 0xffaa && s <= 0xffb9) return s - 0xff80; if (s == 0xff8d) return KX_ENTER; return s; }
static inline void kx_reply(uint32_t *r32); static inline void kx_took(const uint8_t *e);
/* Takes what has arrived from the screen. want: the number of an answer to wait for; it is left in out. */
static inline size_t kx_pump(int wait, int want, uint8_t *out, size_t max) {
    for (;;) {
        size_t at = 0, got = 0; while (kx_x.n - at >= 32) { uint8_t *p = kx_x.in + at; size_t len = 32; if (p[0] == 1 || (p[0] & 127) == 35) len += (size_t)kx_u32(p + 4) * 4; if (kx_x.n - at < len) { if (len > sizeof kx_x.in) kx_x.dead = true; break; } if (p[0] == 1) { if (want >= 0 && kx_u16(p + 2) == (uint16_t)want) { got = len < max ? len : max; memcpy(out, p, got); at += len; break; } } else if (p[0] == 0) { if (want >= 0 && kx_u16(p + 2) == (uint16_t)want) { at += len; got = 1; break; } } else kx_took(p); at += len; }
        memmove(kx_x.in, kx_x.in + at, kx_x.n - at); kx_x.n -= at; if (got || kx_x.dead) return got; struct { int fd; short ev, re; } f = { kx_x.fd, 1, 0 }; if (KX3(SYS_poll, &f, 1, want >= 0 ? 5000 : wait) <= 0) return 0; long r = KX3(SYS_read, kx_x.fd, kx_x.in + kx_x.n, sizeof kx_x.in - kx_x.n); if (r <= 0) { if (r == -4) continue; kx_x.dead = true; return 0; } kx_x.n += (size_t)r; if (want < 0) wait = 0;
    }
}
static inline uint32_t kx_atom(const char *n) { size_t l = kx_len(n); uint32_t q[2] = { 16u | (uint32_t)(2 + (l + 3) / 4) << 16, (uint32_t)l }; kx_x.seq++; kx_send(q, 8); kx_send(n, l); kx_pad(l); uint8_t r[32]; return kx_pump(0, kx_x.seq, r, 32) == 32 ? kx_u32(r + 8) : 0; }
static inline void kx_prop(uint32_t win, uint32_t prop, uint32_t type, int fmt, const void *d, size_t bytes) { uint32_t q[6] = { 18u | (uint32_t)(6 + (bytes + 3) / 4) << 16, win, prop, type, (uint32_t)fmt, (uint32_t)(bytes / (size_t)(fmt / 8)) }; kx_x.seq++; kx_send(q, 24); kx_send(d, bytes); kx_pad(bytes); }
/* The look of the desktop: its colours, now and whenever they change. */
static inline void kx_look(void) { static const KxTheme t[3] = { { 0x0e1014, 0x15171c, 0x1d2027, 0x2a2e37, 0xf2f3f5, 0x9aa0aa, 0xff5a43, 0xffffff, false }, { 0xf4f5f7, 0xffffff, 0xe9ebef, 0xd5d8de, 0x17191d, 0x646a75, 0x2f6bff, 0xffffff, true }, { 0x07120e, 0x0c1a15, 0x12251e, 0x1d382e, 0xe9f7f0, 0x86a598, 0x2ecc8f, 0x04120c, false } }; const char *h = kx_env("HOME"); char p[300], b[600]; int n = 0; if (h) { kx_print(p, sizeof p, "%s/.config/krox/look", h); long f = KX3(SYS_open, p, 0x80000, 0); if (f >= 0) { long k = KX3(SYS_read, f, b, sizeof b - 1); KX3(SYS_close, f, 0, 0); b[k > 0 ? k : 0] = 0; for (char *s = b; *s; s++) if (!memcmp(s, "theme=", 6)) { n = s[6] == 'a' ? 1 : s[6] == 'e' ? 2 : 0; break; } } } kx_theme = t[n]; }
static inline void kx_took(const uint8_t *e) {
    int t = e[0] & 127, st = kx_u16(e + 28); KxEvent v = { .x = (short)kx_u16(e + 24), .y = (short)kx_u16(e + 26), .shift = st & 1, .ctrl = st & 4 };
    if (t == 2 || t == 3) { uint32_t *m = kx_x.map[e[1]]; int lv = ((st & 1) ^ ((st & 2) && kx_sym(m[0]) >= 'a' && m[0] < 0xff00)) + (st & 128 && m[2] ? 2 : 0); uint32_t s = m[lv] ? m[lv] : m[0]; v.type = t == 2 ? KX_KEY : KX_KEYUP; v.key = kx_sym(s); if (v.key) kx_push(v); }
    else if (t == 4 || t == 5) { if (e[1] == 4 || e[1] == 5) { if (t == 4) { v.type = KX_WHEEL; v.button = e[1] == 4 ? 1 : -1; kx_push(v); } } else { v.type = t == 4 ? KX_DOWN : KX_UP; v.button = e[1]; kx_push(v); } }
    else if (t == 6) { v.type = KX_MOVE; if (kx_x.qa != kx_x.qb && kx_x.q[(kx_x.qb + 255) & 255].type == KX_MOVE) kx_x.q[(kx_x.qb + 255) & 255] = v; else kx_push(v); }
    else if (t == 22) { int w = kx_u16(e + 20), h = kx_u16(e + 22); if (w != kx_w || h != kx_h) { kx_w = w; kx_h = h; v = (KxEvent){ .type = KX_SIZE, .x = w, .y = h }; kx_push(v); kx_x.room = 0; } }
    else if (t == 9 || t == 10) { v = (KxEvent){ .type = KX_FOCUS, .button = t == 9 }; kx_push(v); } else if (t == 28 && kx_u32(e + 8) == kx_x.look) kx_look(); else if (t == 33 && kx_u32(e + 12) == kx_x.del) { v = (KxEvent){ .type = KX_CLOSE }; kx_push(v); kx_x.on = false; } else if (kx_x.shm && t == kx_x.shmev) kx_x.busy = false;
}
/* The memory both sides see; where the server cannot share it the picture goes over the line. */
static inline void kx_canvas(void) {
    size_t n = (size_t)kx_w * 4 * (size_t)kx_h; if (kx_x.room == n && kx_px) return; while (kx_x.shm && kx_x.busy && !kx_x.dead) kx_pump(100, -1, NULL, 0); if (kx_x.shm && kx_x.shmseg) KX_REQ(kx_x.shm | 2 << 8, 0, kx_x.shmseg);
    if (kx_x.shm) { long id = KX3(SYS_shmget, 0, n, 0600 | 01000); long p = id >= 0 ? KX3(SYS_shmat, id, 0, 0) : -1; if (p < 0 && p > -4096) kx_x.shm = 0; else { kx_px = (uint32_t *)p; kx_x.shmseg = kx_x.base | ++kx_x.id; KX_REQ(kx_x.shm | 1 << 8, 0, kx_x.shmseg, (uint32_t)id, 0); uint32_t q = 43u | 1u << 16; kx_x.seq++; kx_send(&q, 4); uint8_t r[32]; kx_pump(0, kx_x.seq, r, 32); KX3(SYS_shmctl, id, 0, 0); } } if (!kx_x.shm) kx_px = kx_alloc(n); kx_x.room = n; kx_x.busy = false;
}
static inline bool kx_open(const char *title, int w, int h) {
    kx_look(); const char *dp = kx_env("DISPLAY"); int no = 0; if (!dp) { kx_log("no screen: DISPLAY is not set\n"); return false; } while (*dp && *dp != ':') dp++; if (*dp) dp++; while (*dp >= '0' && *dp <= '9') no = no * 10 + *dp++ - '0'; struct { uint16_t f; char p[108]; } a = { 1, "" }; int l = kx_print(a.p, sizeof a.p, "/tmp/.X11-unix/X%d", no); kx_x.fd = (int)KX3(SYS_socket, 1, 0x80001, 0); if (kx_x.fd < 0 || KX3(SYS_connect, kx_x.fd, &a, 2 + l + 1) < 0) { kx_log("the screen does not answer\n"); return false; }
    /* the key to the screen lies in the file that XAUTHORITY names */
    static uint8_t au[4096]; const char *ap = kx_env("XAUTHORITY"), *hm = kx_env("HOME"); char pt[300]; if (!ap && hm) { kx_print(pt, sizeof pt, "%s/.Xauthority", hm); ap = pt; } long f = ap ? KX3(SYS_open, ap, 0x80000, 0) : -1, k = 0; if (f >= 0) { k = KX3(SYS_read, f, au, sizeof au); KX3(SYS_close, f, 0, 0); } const uint8_t *nm = NULL, *dt = NULL; int nl = 0, dl = 0; for (long i = 0; i + 10 < k && !nm;) { long o = i + 2; int al = au[o] << 8 | au[o + 1]; o += 2 + al; int nn = au[o] << 8 | au[o + 1]; o += 2 + nn; nl = au[o] << 8 | au[o + 1]; o += 2; const uint8_t *q = au + o; o += nl; dl = au[o] << 8 | au[o + 1]; o += 2; if (o + dl <= k && nl == 18) { nm = q; dt = au + o; } i = o + dl; } if (!nm) nl = dl = 0;
    uint8_t s[12] = { 'l', 0, 11, 0, 0, 0, (uint8_t)nl, 0, (uint8_t)dl, 0, 0, 0 }; kx_send(s, 12); if (nl) { kx_send(nm, (size_t)nl); kx_pad((size_t)nl); kx_send(dt, (size_t)dl); kx_pad((size_t)dl); } uint8_t *b = kx_x.in; size_t n = 0, all = 8; while (n < all) { long r = KX3(SYS_read, kx_x.fd, b + n, all - n); if (r <= 0) return false; n += (size_t)r; if (n >= 8) all = 8 + (size_t)kx_u16(b + 6) * 4; if (all > sizeof kx_x.in) return false; } if (b[0] != 1) { kx_log("the screen refused\n"); return false; }
    kx_x.base = kx_u32(b + 12); kx_x.mask = kx_u32(b + 16); int vl = kx_u16(b + 24), pf = b[29], km = b[34], kM = b[35]; const uint8_t *r = b + 40 + ((vl + 3) & ~3) + pf * 8; kx_x.root = kx_u32(r); kx_x.visual = kx_u32(r + 32); kx_x.depth = r[38]; int sw = kx_u16(r + 20), sh = kx_u16(r + 22); if (kx_x.depth != 24 && kx_x.depth != 32) return false; if (w > sw - 40) w = sw - 40; if (h > sh - 100) h = sh - 100; kx_x.n = 0;
    kx_x.win = kx_x.base | ++kx_x.id; kx_x.gc = kx_x.base | ++kx_x.id; kx_w = w; kx_h = h; KX_REQ(1 | 0 << 8, 0, kx_x.win, kx_x.root, 0, (uint32_t)w | (uint32_t)h << 16, 1u << 16, 0, 0x802, kx_theme.base, 0x1 | 0x2 | 0x4 | 0x8 | 0x40 | 0x20000 | 0x200000); KX_REQ(55, 0, kx_x.gc, kx_x.win, 0);
    kx_x.proto = kx_atom("WM_PROTOCOLS"); kx_x.del = kx_atom("WM_DELETE_WINDOW"); kx_x.utf8 = kx_atom("UTF8_STRING"); kx_x.look = kx_atom("_KROX_LOOK"); kx_prop(kx_x.win, kx_x.proto, 4, 32, &kx_x.del, 4); kx_prop(kx_x.win, kx_atom("_NET_WM_NAME"), kx_x.utf8, 8, title, kx_len(title)); uint32_t pid = (uint32_t)KX3(SYS_getpid, 0, 0, 0); kx_prop(kx_x.win, kx_atom("_NET_WM_PID"), 6, 32, &pid, 4); { const char *id = kx_env("KROX_APP"); char c[130]; int m = kx_print(c, 60, "%s", id ? id : "krox-app") + 1; memcpy(c + m, c, (size_t)m); kx_prop(kx_x.win, 67, 31, 8, c, (size_t)m * 2); } KX_REQ(2, 0, kx_x.root, 0x800, 0x400000);
    { uint32_t q[2] = { 101u | 2u << 16, (uint32_t)km | (uint32_t)(kM - km + 1) << 8 }; kx_x.seq++; kx_send(q, 8); static uint8_t m[65536]; size_t g = kx_pump(0, kx_x.seq, m, sizeof m); int per = g > 32 ? m[1] : 0; for (int c = km; c <= kM && per; c++) for (int i = 0; i < 4; i++) { int c4 = i < 2 ? i : per > 4 ? i + 2 : i; size_t o = 32 + ((size_t)(c - km) * (size_t)per + (size_t)c4) * 4; if (c4 < per && o + 4 <= g) kx_x.map[c][i] = kx_u32(m + o); } }
    { const char *e = "MIT-SHM"; uint32_t q[2] = { 98u | 4u << 16, 7 }; kx_x.seq++; kx_send(q, 8); kx_send(e, 7); kx_pad(7); uint8_t z[32]; if (kx_pump(0, kx_x.seq, z, 32) == 32 && z[8]) { kx_x.shm = z[9]; kx_x.shmev = z[10]; } } KX_REQ(8, 0, kx_x.win); kx_canvas(); kx_x.on = true; kx_x.next = kx_time(); return true;
}
static inline bool kx_running(void) { return kx_x.on && !kx_x.dead; } static inline void kx_close(void) { kx_x.on = false; }
/* The next thing that happened; false when there is nothing left. */
static inline bool kx_event(KxEvent *e) { if (kx_x.qa == kx_x.qb) kx_pump(0, -1, NULL, 0); if (kx_x.qa == kx_x.qb) return false; *e = kx_x.q[kx_x.qa]; kx_x.qa = (kx_x.qa + 1) & 255; if (e->type == KX_SIZE) kx_canvas(); return true; }
/* For programs that stand still most of the time: sleeps until something happens, at most ms. */
static inline void kx_wait(int ms) { if (kx_x.qa == kx_x.qb) kx_pump(ms, -1, NULL, 0); kx_x.next = kx_time(); }
/* Puts the picture on the screen and waits for the time of the next one, 60 in a second. */
static inline void kx_show(void) {
    if (!kx_running() || !kx_px || kx_x.room != (size_t)kx_w * 4 * (size_t)kx_h) return; while (kx_x.busy && !kx_x.dead) kx_pump(100, -1, NULL, 0);
    if (kx_x.shm) { KX_REQ(kx_x.shm | 3 << 8, 0, kx_x.win, kx_x.gc, (uint32_t)kx_w | (uint32_t)kx_h << 16, 0, (uint32_t)kx_w | (uint32_t)kx_h << 16, 0, (uint32_t)kx_x.depth | 2u << 8 | 1u << 16, kx_x.shmseg, 0); kx_x.busy = true; }
    else for (int y = 0; y < kx_h;) { int m = 200000 / (kx_w * 4); if (m > kx_h - y) m = kx_h - y; if (m < 1) m = 1; size_t bn = (size_t)kx_w * 4 * (size_t)m; uint32_t q[6] = { 72u | 2u << 8 | (uint32_t)(6 + bn / 4) << 16, kx_x.win, kx_x.gc, (uint32_t)kx_w | (uint32_t)m << 16, (uint32_t)y << 16, (uint32_t)kx_x.depth << 8 }; kx_x.seq++; kx_send(q, 24); kx_send(kx_px + (size_t)y * (size_t)kx_w, bn); y += m; }
    double t = kx_time(); kx_x.next += 1000 / 60.; if (kx_x.next < t - 100) kx_x.next = t; while (kx_x.next - t > .3) { int l = (int)(kx_x.next - t); if (l >= 2) kx_pump(l - 1, -1, NULL, 0); else kx_sleep(kx_x.next - t); t = kx_time(); } while (kx_x.busy && !kx_x.dead) kx_pump(50, -1, NULL, 0);
}

/* ================= drawing ================= */
static inline uint32_t kx_mix(uint32_t a, uint32_t b, int t) { uint32_t rb = (((b & 0xff00ff) * (uint32_t)t + (a & 0xff00ff) * (uint32_t)(256 - t)) >> 8) & 0xff00ff, g = (((b & 0xff00) * (uint32_t)t + (a & 0xff00) * (uint32_t)(256 - t)) >> 8) & 0xff00; return rb | g; }      /* t: 0 a, 256 b */
static inline void kx_clear(uint32_t c) { for (size_t i = 0, n = (size_t)kx_w * (size_t)kx_h; i < n; i++) kx_px[i] = c; }
static inline void kx_dot(int x, int y, uint32_t c, int a) { if ((unsigned)x < (unsigned)kx_w && (unsigned)y < (unsigned)kx_h) { uint32_t *p = kx_px + (size_t)y * (size_t)kx_w + x; *p = kx_mix(*p, c, a); } }
static inline void kx_glow(int x, int y, uint32_t c, int a) { if ((unsigned)x < (unsigned)kx_w && (unsigned)y < (unsigned)kx_h) { uint32_t *p = kx_px + (size_t)y * (size_t)kx_w + x, r = (*p >> 16 & 255) + (c >> 16 & 255) * (uint32_t)a / 256, g = (*p >> 8 & 255) + (c >> 8 & 255) * (uint32_t)a / 256, b = (*p & 255) + (c & 255) * (uint32_t)a / 256; *p = (r > 255 ? 255 : r) << 16 | (g > 255 ? 255 : g) << 8 | (b > 255 ? 255 : b); } }
/* A box with round corners and soft edges; a: 0..256. */
static inline void kx_box(double x, double y, double w, double h, double r, uint32_t c, int a) { int x0 = (int)kx_max(0, x), y0 = (int)kx_max(0, y), x1 = (int)kx_min(kx_w, x + w + 1), y1 = (int)kx_min(kx_h, y + h + 1); if (r > w / 2) r = w / 2; if (r > h / 2) r = h / 2; for (int j = y0; j < y1; j++) { double cy = j + .5, dy = cy < y + r ? y + r - cy : cy > y + h - r ? cy - y - h + r : 0; for (int i = x0; i < x1; i++) { double cx = i + .5, dx = cx < x + r ? x + r - cx : cx > x + w - r ? cx - x - w + r : 0, k = r > 0 ? r - kx_sqrt(dx * dx + dy * dy) + .5 : kx_min(kx_min(cx - x, x + w - cx), kx_min(cy - y, y + h - cy)) + .5; if (k <= 0) continue; uint32_t *p = kx_px + (size_t)j * (size_t)kx_w + i; *p = kx_mix(*p, c, k >= 1 ? a : (int)(a * k)); } } }
static inline void kx_disc(double x, double y, double r, uint32_t c, int a) { kx_box(x - r, y - r, r * 2, r * 2, r, c, a); }
/* A light that fades out from its middle, added to what is there. */
static inline void kx_light(double x, double y, double r, uint32_t c, int a) { for (int j = (int)(y - r); j <= y + r; j++) for (int i = (int)(x - r); i <= x + r; i++) { double d = ((i - x) * (i - x) + (j - y) * (j - y)) / (r * r); if (d < 1) { d = 1 - d; kx_glow(i, j, c, (int)(a * d * d)); } } }
#include "kxfont.h"
static inline int kx_letter(const char **s) { const uint8_t *p = (const uint8_t *)*s; uint32_t c = *p++; if (c >= 0xf0 && p[0] && p[1] && p[2]) { c = (c & 7) << 18 | (p[0] & 63u) << 12 | (p[1] & 63u) << 6 | (p[2] & 63u); p += 3; } else if (c >= 0xe0 && p[0] && p[1]) { c = (c & 15) << 12 | (p[0] & 63u) << 6 | (p[1] & 63u); p += 2; } else if (c >= 0xc0 && p[0]) { c = (c & 31) << 6 | (p[0] & 63u); p++; } *s = (const char *)p; if (c >= 32 && c < 127) return (int)c - 32; for (int i = 95; i < KXF_N; i++) if (kxf_i[i].c == c) return i; return '?' - 32; }
static inline double kx_text_width(double size, const char *s) { double w = 0; while (*s) w += kxf_i[kx_letter(&s)].adv / 16. * size / KXF_SIZE; return w; }
/* Text with its upper left corner at x, y; size is the height of the letters in points. Gives the place behind it. */
static inline double kx_text(double x, double y, double size, uint32_t c, const char *s) {
    double k = size / KXF_SIZE, inv = 1 / k; while (*s) { int g = kx_letter(&s), W = kxf_i[g].w, st = (W + 1) / 2; const uint8_t *d = kxf_d + kxf_i[g].at; int x0 = (int)(x - 2 * k), x1 = (int)(x + W * k) + 1, y0 = (int)y, y1 = (int)(y + KXF_H * k) + 1; if (k > .7 || 1) for (int j = y0 < 0 ? 0 : y0; j < y1 && j < kx_h; j++) for (int i = x0 < 0 ? 0 : x0; i < x1 && i < kx_w; i++) { double fx = (i + .5 - x) * inv + 2 - .5, fy = (j + .5 - y) * inv - .5; int n = inv > 1.4 ? 2 : 1, sum = 0; for (int sy = 0; sy < n; sy++) for (int sx = 0; sx < n; sx++) { double ux = fx + (n == 2 ? (sx - .5) * inv / 2 : 0), uy = fy + (n == 2 ? (sy - .5) * inv / 2 : 0); int ix = (int)(ux + 64) - 64, iy = (int)(uy + 64) - 64; double tx = ux - ix, ty = uy - iy, v = 0; for (int q = 0; q < 4; q++) { int px = ix + (q & 1), py = iy + (q >> 1); if (px < 0 || py < 0 || px >= W || py >= KXF_H) continue; int b = d[py * st + px / 2] >> (px & 1) * 4 & 15; v += b * (q & 1 ? tx : 1 - tx) * (q >> 1 ? ty : 1 - ty); } sum += (int)(v * 17); } sum /= n * n; if (sum > 2) kx_dot(i, j, c, sum + (sum >> 7)); } x += kxf_i[g].adv / 16. * k; }
    return x;
}
static inline void kx_text_mid(double x, double y, double size, uint32_t c, const char *s) { kx_text(x - kx_text_width(size, s) / 2, y, size, c, s); }

/* ================= the start ================= */
int main(void);
__attribute__((used, noreturn)) static void kx_start(long *sp) { kx_envp = (char **)(sp + 1 + sp[0] + 1); kx_exit(main()); }
__asm__(".globl _start\n_start: xor %ebp, %ebp\n mov %rsp, %rdi\n and $-16, %rsp\n call kx_start\n");
#endif
