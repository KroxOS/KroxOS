/* krox-do: small wishes from scripts and the terminal to the desktop. Also called krox-say.
     krox-do palette | centre | hud | mode float|tile|zen|next | desk 1..4 | theme obsidian|alabaster|emerald
     krox-say HEAD [TEXT [BUTTON COMMAND]] */
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../common/theme_data.h"
static Display *d; static Window root;
static void send(const char *m, long a, long b) { XEvent e; memset(&e, 0, sizeof e); e.xclient.type = ClientMessage; e.xclient.window = root; e.xclient.message_type = XInternAtom(d, m, False); e.xclient.format = 32; e.xclient.data.l[0] = a; e.xclient.data.l[1] = b; XSendEvent(d, root, False, StructureNotifyMask | SubstructureRedirectMask, &e); }
int main(int argc, char **argv) {
    const char *me = strrchr(argv[0], '/'); me = me ? me + 1 : argv[0]; if (argc < 2) { fprintf(stderr, "krox-do palette | centre | hud | mode float|tile|zen|next | desk N | theme NAME\n"); return 2; } if (!(d = XOpenDisplay(NULL))) { fprintf(stderr, "%s: no desktop here\n", me); return 1; } root = DefaultRootWindow(d); const char *a = argv[1], *b = argc > 2 ? argv[2] : "";
    if (!strcmp(me, "krox-say")) { char t[1200]; snprintf(t, sizeof t, "%s\n%s\n%s\n%s", a, b, argc > 3 ? argv[3] : "", argc > 4 ? argv[4] : ""); XChangeProperty(d, root, XInternAtom(d, "_KROX_SAY", False), XInternAtom(d, "UTF8_STRING", False), 8, PropModeReplace, (unsigned char *)t, (int)strlen(t)); }
    else if (!strcmp(a, "palette")) send("_KROX_DO", 1, 0); else if (!strcmp(a, "hud")) send("_KROX_DO", 2, 0); else if (!strcmp(a, "centre")) send("_KROX_DO", 3, atoi(b));
    else if (!strcmp(a, "mode")) { static const char *m[] = { "float", "tile", "zen" }; int i = 0; while (i < 3 && strcmp(b, m[i])) i++; if (i < 3) send("_KROX_DO", 5, i); else send("_KROX_DO", 4, 0); } else if (!strcmp(a, "desk")) send("_NET_CURRENT_DESKTOP", atoi(b) - 1, 0);
    else if (!strcmp(a, "theme")) {
        int i = 0; while (i < KROX_NTHEMES && strcmp(b, krox_themes[i].id)) i++; if (i == KROX_NTHEMES) { fprintf(stderr, "obsidian, alabaster, emerald\n"); return 1; }
        Look l = krox_look(); char p[600], n[620]; krox_look_path(p, sizeof p); snprintf(n, sizeof n, "%s.new", p); for (char *s = p + 1; (s = strchr(s, '/')); s++) { *s = 0; mkdir(p, 0755); *s = '/'; } FILE *f = fopen(n, "w"); if (!f) return 1; fprintf(f, "theme=%s\nwall=%s\nanim=%d\nlang=%s\n", b, l.wall, l.anim, l.tr ? "tr" : "en"); if (fclose(f) || rename(n, p)) return 1;
        long v = (long)getpid(); XChangeProperty(d, root, XInternAtom(d, "_KROX_LOOK", False), XA_CARDINAL, 32, PropModeReplace, (unsigned char *)&v, 1);
    } else { fprintf(stderr, "krox-do: %s?\n", a); return 2; }
    XSync(d, False); XCloseDisplay(d); return 0;
}
