#ifndef FOLD_H
#define FOLD_H
#include <glib.h>
#include <string.h>
static void fold(char *out, const char *in, size_t n) { /* lower case, Turkish letters as their plain ones */
    size_t j = 0;
    for (const char *p = in; *p && j + 1 < n; p = g_utf8_next_char(p)) {
        gunichar c = g_unichar_tolower(g_utf8_get_char(p));
        switch (c) { case 0x131: c = 'i'; break; case 0x11f: c = 'g'; break; case 0xfc: c = 'u'; break; case 0x15f: c = 's'; break;
                     case 0xf6: c = 'o'; break; case 0xe7: c = 'c'; break; case 0x307: continue; default: break; }
        char u[6]; int l = g_unichar_to_utf8(c, u); if (j + (size_t)l >= n) break;
        memcpy(out + j, u, (size_t)l); j += (size_t)l;
    }
    out[j] = 0;
}
#endif
