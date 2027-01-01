/* The installed apps, from their .desktop files. */
#include "../common/fold.h"
/* A value is written with \\ for \ and \s for a space; what Windows installers write is full of them. */
static void plain(char *s) { char *o = s; for (; *s; s++) { if (*s == '\\' && s[1]) { s++; *o++ = *s == 's' ? ' ' : *s == 't' ? '\t' : *s == 'n' || *s == 'r' ? ' ' : *s; } else *o++ = *s; } *o = 0; }
static bool pinned(const char *f) { for (int i = 0; i < NPIN; i++) if (!strcmp(pins[i], f)) return true; for (size_t i = 0; i < sizeof deskpins / sizeof *deskpins; i++) if (!strcmp(deskpins[i], f)) return true; return false; }
static void load_dir(const char *dir) {
    DIR *q = opendir(dir); struct dirent *e;
    while (q && (e = readdir(q)) && napp < MAXAPP) {
        size_t l = strlen(e->d_name); if (l < 9 || strcmp(e->d_name + l - 8, ".desktop")) continue;
        char p[700], line[1024]; snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        FILE *f = fopen(p, "r"); if (!f) continue;
        App a; memset(&a, 0, sizeof a); bool in = false, hide = false, app = false;
        while (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            if (line[0] == '[') { in = !strcmp(line, "[Desktop Entry]"); continue; }
            if (!in) continue;
            plain(line);
            if (!strncmp(line, "Name=", 5)) snprintf(a.name, sizeof a.name, "%.90s", line + 5);
            else if (!strncmp(line, "Comment=", 8)) snprintf(a.hint, sizeof a.hint, "%.90s", line + 8);
            else if (!strncmp(line, "Icon=", 5)) snprintf(a.icon, sizeof a.icon, "%.190s", line + 5);
            else if (!strncmp(line, "Exec=", 5)) {
                size_t j = 0; bool cut = false; /* drop %f, %U and the like */
                for (char *c = line + 5; *c; c++) {
                    if (j + 1 >= sizeof a.exec) { cut = true; break; }
                    if (*c == '%' && c[1]) { if (c[1] == '%') a.exec[j++] = '%'; c++; continue; }
                    a.exec[j++] = *c;
                }
                a.exec[j] = 0; if (cut) a.exec[0] = 0; /* never run half a command */
            } else if (!strcmp(line, "NoDisplay=true") || !strcmp(line, "Hidden=true")) hide = true;
            else if (!strcmp(line, "Terminal=true")) a.term = true;
            else if (!strcmp(line, "Type=Application")) app = true;
        }
        fclose(f); utf8_fix(a.name); utf8_fix(a.hint); { char q[2][96]; snprintf(q[0], 96, "%s", T(a.name)); snprintf(q[1], 96, "%s", T(a.hint)); snprintf(a.name, sizeof a.name, "%s", q[0]); snprintf(a.hint, sizeof a.hint, "%s", q[1]); }
        snprintf(a.file, sizeof a.file, "%.90s", e->d_name);
        if (!app || hide || !a.name[0] || !a.exec[0]) continue;
        fold(a.key, a.name, sizeof a.key); bool dup = false;
        for (int i = 0; i < napp; i++) dup |= !strcmp(apps[i].name, a.name) && (!pinned(a.file) || !strcmp(apps[i].file, a.file)); /* ours stays where it is when a program of the same name is installed */
        if (!dup) apps[napp++] = a;
    }
    if (q) closedir(q);
}
/* Native apps: a folder with app.txt in it. Nothing about them is written anywhere else. */
static void load_krx(const char *dir) {
    DIR *q = opendir(dir); struct dirent *e; while (q && (e = readdir(q)) && napp < MAXAPP) { if (*e->d_name == '.') continue; char p[700], l[300], id[40] = ""; snprintf(p, sizeof p, "%s/%s/app.txt", dir, e->d_name); FILE *f = fopen(p, "re"); if (!f) continue; App a; memset(&a, 0, sizeof a); while (fgets(l, sizeof l, f)) { l[strcspn(l, "\r\n")] = 0; if (!strncmp(l, "name=", 5)) snprintf(a.name, sizeof a.name, "%.60s", l + 5); else if (!strncmp(l, "about=", 6)) snprintf(a.hint, sizeof a.hint, "%.90s", l + 6); else if (!strncmp(l, "id=", 3)) snprintf(id, sizeof id, "%s", l + 3); } fclose(f); if (!a.name[0] || strcmp(id, e->d_name) || strspn(id, "abcdefghijklmnopqrstuvwxyz0123456789-") != strlen(id)) continue; utf8_fix(a.name); utf8_fix(a.hint); snprintf(a.exec, sizeof a.exec, "krox-app run %s", id); snprintf(a.icon, sizeof a.icon, "%.200s/%.40s/icon.svg", dir, id); snprintf(a.file, sizeof a.file, "%s.desktop", id); fold(a.key, a.name, sizeof a.key); bool dup = false; for (int i = 0; i < napp; i++) dup |= !strcmp(apps[i].name, a.name); if (!dup) apps[napp++] = a; } if (q) closedir(q);
}
static int by_name(const void *a, const void *b) { return strcmp(((const App *)a)->key, ((const App *)b)->key); }
/* An installed Windows program has a folder, and some makers put one more around it. */
static void load_win(const char *p, int deep) {
    load_dir(p); DIR *q = opendir(p); struct dirent *e; char s[900];
    while (deep < 3 && q && (e = readdir(q))) if (e->d_name[0] != '.' && e->d_type == DT_DIR && (size_t)snprintf(s, sizeof s, "%s/%s", p, e->d_name) < sizeof s) load_win(s, deep + 1);
    if (q) closedir(q);
}
static void load_apps(void) {
    const char *h = getenv("HOME"); char p[600]; napp = 0;
    if (h) { snprintf(p, sizeof p, "%s/.local/share/applications", h); load_dir(p);
             snprintf(p, sizeof p, "%s/.local/share/applications/wine/Programs", h); load_win(p, 0); }
    const char *sys = getenv("KROX_APPS"); load_dir(sys ? sys : "/usr/share/applications");
    if (h) { snprintf(p, sizeof p, "%s/Apps", h); load_krx(p); } load_krx("/usr/share/krox/apps");
    qsort(apps, (size_t)napp, sizeof *apps, by_name);
}
