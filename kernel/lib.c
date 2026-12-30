#include "k.h"
void *memcpy(void *d, const void *s, size_t n) { void *r = d; __asm__ volatile("rep movsb" : "+D"(d), "+S"(s), "+c"(n) : : "memory"); return r; }
void *memset(void *d, int c, size_t n) { void *r = d; __asm__ volatile("rep stosb" : "+D"(d), "+c"(n) : "a"(c) : "memory"); return r; }
void *memmove(void *d, const void *s, size_t n) {
    if ((u64)d - (u64)s >= n) return memcpy(d, s, n);
    u8 *a = (u8 *)d + n; const u8 *b = (const u8 *)s + n;
    while (n >= 8) { a -= 8; b -= 8; n -= 8; u64 t; __builtin_memcpy(&t, b, 8); __builtin_memcpy(a, &t, 8); }
    while (n--) *--a = *--b;
    return d;
}
int memcmp(const void *a, const void *b, size_t n) { const u8 *x = a, *y = b; for (; n; n--, x++, y++) if (*x != *y) return *x - *y; return 0; }
size_t strlen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }
int strcmp(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return (u8)*a - (u8)*b; }
int strncmp(const char *a, const char *b, size_t n) { for (; n; n--, a++, b++) { if (*a != *b) return (u8)*a - (u8)*b; if (!*a) break; } return 0; }
char *strchr(const char *s, int c) { for (;; s++) { if (*s == (char)c) return (char *)s; if (!*s) return NULL; } }
char *strrchr(const char *s, int c) { const char *r = NULL; for (;; s++) { if (*s == (char)c) r = s; if (!*s) return (char *)r; } }
char *kstrdup(const char *s) { size_t n = strlen(s) + 1; char *r = kmalloc(n); return memcpy(r, s, n); }
u32 hash_str(const char *s, size_t n) { u32 h = 2166136261u; while (n--) h = (h ^ (u8)*s++) * 16777619u; return h; }
int vsnprintf(char *b, size_t cap, const char *f, va_list ap) {
    size_t n = 0;
#define OUT(c) do { if (n + 1 < cap) b[n] = (c); n++; } while (0)
    for (; *f; f++) {
        if (*f != '%') { OUT(*f); continue; }
        bool left = false, zero = false; int w = 0, l = 0, prec = -1; f++;
        for (;; f++) { if (*f == '-') left = true; else if (*f == '0') zero = true; else break; }
        if (*f == '*') { w = va_arg(ap, int); f++; } else while (*f >= '0' && *f <= '9') w = w * 10 + *f++ - '0';
        if (*f == '.') { f++; prec = 0; if (*f == '*') { prec = va_arg(ap, int); f++; } else while (*f >= '0' && *f <= '9') prec = prec * 10 + *f++ - '0'; }
        while (*f == 'l' || *f == 'z') { l++; f++; }
        char t[32]; const char *s = t; int len = 0; bool neg = false; u64 v;
        switch (*f) {
        case 'c': t[0] = (char)va_arg(ap, int); len = 1; break;
        case 's': s = va_arg(ap, const char *); if (!s) s = "(null)"; while ((prec < 0 || len < prec) && s[len]) len++; break;
        case 'd': { i64 d = l ? va_arg(ap, i64) : va_arg(ap, int); neg = d < 0; v = neg ? -(u64)d : (u64)d; goto num; }
        case 'u': v = l ? va_arg(ap, u64) : va_arg(ap, u32); goto num;
        case 'o': case 'x': case 'X': v = l ? va_arg(ap, u64) : va_arg(ap, u32); goto num;
        case 'p': v = va_arg(ap, u64); l = 1; goto num;
        num: { u32 base = *f == 'o' ? 8 : *f == 'd' || *f == 'u' ? 10 : 16; char *e = t + sizeof t; do { u32 q = (u32)(v % base); *--e = (char)(q < 10 ? '0' + q : 'a' + q - 10); v /= base; len++; } while (v); if (neg && !zero) { *--e = '-'; len++; neg = false; } s = e; break; }
        case '%': t[0] = '%'; len = 1; break;
        default: t[0] = *f; len = 1; break;
        }
        int pad = w - len - neg; if (neg) OUT('-');
        if (!left) while (pad-- > 0) OUT(zero ? '0' : ' ');
        for (int i = 0; i < len; i++) OUT(s[i]);
        if (left) while (pad-- > 0) OUT(' ');
    }
    if (cap) b[n < cap ? n : cap - 1] = 0;
    return (int)n;
}
int snprintf(char *b, size_t n, const char *f, ...) { va_list a; va_start(a, f); int r = vsnprintf(b, n, f, a); va_end(a); return r < (int)n ? r : (int)n - 1; }
static void ser(const char *s, size_t n) { while (n--) { if (*s == '\n') { for (int i = 0; i < 100000 && !(inb(0x3fd) & 32); i++) {} outb(0x3f8, '\r'); } for (int i = 0; i < 100000 && !(inb(0x3fd) & 32); i++) {} outb(0x3f8, (u8)*s++); } }
bool con_quiet;
void kprintf(const char *f, ...) { char b[512]; va_list a; va_start(a, f); int n = vsnprintf(b, sizeof b, f, a); va_end(a); n = MIN(n, 511); ser(b, (size_t)n); if (!con_quiet) for (int i = 0; i < n; i++) { if (b[i] == '\n') con_write("\r", 1); con_write(b + i, 1); } }
void panic(const char *f, ...) {
    char b[512]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a); con_quiet = false;
    kprintf("\n\033[41;97m Krox kernel stopped \033[0m\n%s\nThread: %s (%d)\nNothing on your disks was touched. Restart the computer.\n", b, cur ? cur->comm : "none", cur ? cur->tid : 0);
    u64 *bp = __builtin_frame_address(0); for (int i = 0; i < 12 && (u64)bp > KBASE - (1ul << 47) && bp; i++) { if ((u64)bp < PHYS) break; kprintf(" %lx", bp[1]); bp = (u64 *)bp[0]; }
    kprintf("\n"); for (;;) __asm__ volatile("cli; hlt");
}
