/* Themes: one table, read by every program from ~/.config/krox/look. */
#ifndef KROX_THEME_DATA_H
#define KROX_THEME_DATA_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct { const char *id, *name; unsigned base, panel, raised, line, text, muted, accent, accenthi, on; int light; unsigned wall0, wall1, wall2; } Theme;
static const Theme krox_themes[] = {
    { "obsidian",  "Obsidian Dark",    0x0f1013, 0x17181d, 0x22242b, 0x343741, 0xf1f2f5, 0x9a9fac, 0xff5a43, 0xff7862, 0xffffff, 0, 0x0b0c10, 0x23262f, 0xff5a43 },
    { "alabaster", "Alabaster Light",  0xf3f3f0, 0xffffff, 0xeaeae6, 0xd4d4ce, 0x191a1d, 0x64666e, 0x2457f5, 0x3f6dff, 0xffffff, 1, 0xf5f4ef, 0xd9dfec, 0x2457f5 },
    { "emerald",   "Midnight Emerald", 0x081210, 0x0e1c19, 0x172a25, 0x254039, 0xeaf6f1, 0x8fada3, 0x1fbf83, 0x3dd99d, 0x04130d, 0, 0x050d0b, 0x103a30, 0x1fbf83 },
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
