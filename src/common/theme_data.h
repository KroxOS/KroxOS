/* Themes: one table, read by every program from ~/.config/krox/look. */
#ifndef KROX_THEME_DATA_H
#define KROX_THEME_DATA_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct { const char *id, *name; unsigned base, panel, raised, line, text, muted, accent, accenthi, on; } Theme;
static const Theme krox_themes[] = {
    { "kor",   "Kor",   0x0c0a0b, 0x161213, 0x231c1e, 0x3a2e31, 0xf2ecea, 0xa89b9b, 0xd5122a, 0xf0283f, 0xffffff },
    { "buz",   "Buz",   0x090b0e, 0x10151b, 0x1a222b, 0x2c3946, 0xe9eff4, 0x95a3af, 0x1573d6, 0x2f8cf0, 0xffffff },
    { "zehir", "Zehir", 0x090b09, 0x111512, 0x1b221c, 0x2d392f, 0xebf1eb, 0x97a498, 0x17823a, 0x1f9a48, 0xffffff },
    { "mor",   "Mor",   0x0b090e, 0x14111a, 0x201b2a, 0x362d46, 0xefebf4, 0xa19aae, 0x7a35d8, 0x9150ee, 0xffffff },
    { "altin", "Alt\xc4\xb1n", 0x0c0b08, 0x16140f, 0x232019, 0x3b362a, 0xf3efe5, 0xa9a292, 0xe0a100, 0xf5b81f, 0x1a1400 },
    { "gunduz","G\xc3\xbcnd\xc3\xbcz", 0xece9e8, 0xf8f6f5, 0xffffff, 0xcfc8c6, 0x1d1718, 0x685d5e, 0xc80f26, 0xe0243a, 0xffffff },
};
enum { KROX_NTHEMES = sizeof krox_themes / sizeof *krox_themes };
typedef struct { const Theme *t; char wall[512]; int anim, tr; } Look;   /* tr: Turkish, else English */
static inline void krox_look_path(char *b, size_t n) { const char *h = getenv("HOME"); snprintf(b, n, "%s/.config/krox/look", h ? h : ""); }
static inline Look krox_look(void) {
    Look l = { &krox_themes[0], "", 1, 1 }; char p[600], s[600]; krox_look_path(p, sizeof p); FILE *f = fopen(p, "r");
    while (f && fgets(s, sizeof s, f)) {
        s[strcspn(s, "\n")] = 0;
        if (!strncmp(s, "theme=", 6)) { for (int i = 0; i < KROX_NTHEMES; i++) if (!strcmp(s + 6, krox_themes[i].id)) l.t = &krox_themes[i]; }
        else if (!strncmp(s, "wall=", 5)) snprintf(l.wall, sizeof l.wall, "%.510s", s + 5);
        else if (!strncmp(s, "anim=", 5)) l.anim = s[5] != '0';
        else if (!strncmp(s, "lang=", 5)) l.tr = !strcmp(s + 5, "tr");
    }
    if (f) fclose(f);
    return l;
}
#endif
