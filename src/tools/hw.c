/* krox-hw: the small things of a laptop, for the keys and for Settings.
     krox-hw bright [N|+N|-N]                    how bright the screen is, in percent; "none" without one
     krox-hw vol +N|-N|mute|mic                  the sound keys
     krox-hw touch|mouse [tap=0|1 natural=0|1 typing=0|1 speed=-1..1]   what the touchpad or the mouse does; kept in ~/.config/krox
     krox-hw apply                               both, as kept (at the start of the session)
     krox-hw watch FOLDER...                     says the name of each file that is finished in there */
#define _GNU_SOURCE
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/extensions/XInput2.h>
#include <dirent.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <unistd.h>
static long num(const char *p) { FILE *f = fopen(p, "r"); long v = -1; if (f) { if (fscanf(f, "%ld", &v) != 1) v = -1; fclose(f); } return v; }
static int bright(int argc, char **argv) {
    const char *base = getenv("KROX_BACKLIGHT"); if (!base) base = "/sys/class/backlight"; char dir[500] = "", p[600]; int best = -1;
    DIR *q = opendir(base); struct dirent *e; while (q && (e = readdir(q))) if (e->d_name[0] != '.') { char t[40] = ""; snprintf(p, sizeof p, "%s/%.100s/type", base, e->d_name); FILE *f = fopen(p, "r"); if (f) { if (!fgets(t, sizeof t, f)) t[0] = 0; fclose(f); } int r = !strncmp(t, "raw", 3) ? 2 : !strncmp(t, "firmware", 8) ? 1 : 0; if (r > best) { best = r; snprintf(dir, sizeof dir, "%s/%.100s", base, e->d_name); } } if (q) closedir(q);
    if (!dir[0]) { puts("none"); return 1; } snprintf(p, sizeof p, "%s/max_brightness", dir); long max = num(p); snprintf(p, sizeof p, "%s/brightness", dir); long now = num(p); if (max < 1 || now < 0) { puts("none"); return 1; }
    int pc = (int)((now * 100 + max / 2) / max); if (argc < 1) { printf("%d\n", pc); return 0; }
    int to = argv[0][0] == '+' || argv[0][0] == '-' ? pc + atoi(argv[0]) : atoi(argv[0]); if (to < 1) to = 1; if (to > 100) to = 100; long v = (max * to + 50) / 100; if (v < 1) v = 1;        /* never quite dark */
    FILE *f = fopen(p, "w"); if (!f) { if (geteuid()) { char n[20]; snprintf(n, sizeof n, "%d", to); execlp("sudo", "sudo", "-n", "--preserve-env=KROX_BACKLIGHT", "krox-hw", "bright", n, (char *)NULL); } return 1; }
    fprintf(f, "%ld\n", v); if (fclose(f)) return 1; printf("%d\n", to); return 0;
}
static Display *d; typedef struct { int tap, natural, typing; double speed; } Pad;
static bool has(int id, const char *n) { Atom a = XInternAtom(d, n, True), t; int f; unsigned long c, r; unsigned char *v = NULL; if (!a || XIGetProperty(d, id, a, 0, 1, False, AnyPropertyType, &t, &f, &c, &r, &v) != Success) return false; if (v) XFree(v); return t != None; }
static int get1(int id, const char *n, int def) { Atom a = XInternAtom(d, n, True), t; int f; unsigned long c, r; unsigned char *v = NULL; if (a && XIGetProperty(d, id, a, 0, 4, False, AnyPropertyType, &t, &f, &c, &r, &v) == Success && v && c && f == 8) def = v[0]; if (v) XFree(v); return def; }
static double getf(int id) { Atom a = XInternAtom(d, "libinput Accel Speed", True), t; int f; unsigned long c, r; unsigned char *v = NULL; double x = 0; if (a && XIGetProperty(d, id, a, 0, 1, False, AnyPropertyType, &t, &f, &c, &r, &v) == Success && v && c && f == 32) x = *(float *)(void *)v; if (v) XFree(v); return x; }
static void set1(int id, const char *n, int on) { if (!has(id, n)) return; unsigned char b = (unsigned char)!!on; XIChangeProperty(d, id, XInternAtom(d, n, False), XA_INTEGER, 8, PropModeReplace, &b, 1); }
static void setf(int id, double x) { if (!has(id, "libinput Accel Speed")) return; float v = (float)x; XIChangeProperty(d, id, XInternAtom(d, "libinput Accel Speed", False), XInternAtom(d, "FLOAT", False), 32, PropModeReplace, (unsigned char *)&v, 1); }
static int quiet(Display *p, XErrorEvent *e) { (void)p; (void)e; return 0; }
static void kept(const char *kind, char *b, size_t n) { snprintf(b, n, "%s/.config/krox/%s", getenv("HOME") ? getenv("HOME") : "", kind); }
static void word(Pad *p, const char *w) { sscanf(w, "tap=%d", &p->tap); sscanf(w, "natural=%d", &p->natural); sscanf(w, "typing=%d", &p->typing); if (sscanf(w, "speed=%lf", &p->speed) == 1) { if (!(p->speed >= -1)) p->speed = -1; if (p->speed > 1) p->speed = 1; } }
static int pad(const char *kind, int argc, char **argv) { /* the devices of one kind, all with the same wishes */
    bool tp = !strcmp(kind, "touch"); int n = 0, ids[32], k = 0; XIDeviceInfo *v = XIQueryDevice(d, XIAllDevices, &n);
    for (int i = 0; v && i < n && k < 32; i++) if (v[i].use == XISlavePointer && has(v[i].deviceid, "libinput Accel Speed") && has(v[i].deviceid, "libinput Tapping Enabled") == tp) ids[k++] = v[i].deviceid; if (v) XIFreeDeviceInfo(v);
    if (!k) { if (argc != -1) puts("none"); return 1; }
    char f[600]; kept(kind, f, sizeof f); bool known = false; Pad p = { get1(ids[0], "libinput Tapping Enabled", 0), get1(ids[0], "libinput Natural Scrolling Enabled", 0), get1(ids[0], "libinput Disable While Typing Enabled", 1), getf(ids[0]) };
    { FILE *q = fopen(f, "r"); char w[40]; while (q && fscanf(q, "%39s", w) == 1) { word(&p, w); known = true; } if (q) fclose(q); }
    if (argc == -1 && !known) return 0; for (int i = 0; i < argc; i++) word(&p, argv[i]);
    if (argc) { for (int i = 0; i < k; i++) { if (tp) { set1(ids[i], "libinput Tapping Enabled", p.tap); set1(ids[i], "libinput Disable While Typing Enabled", p.typing); } set1(ids[i], "libinput Natural Scrolling Enabled", p.natural); setf(ids[i], p.speed); } XSync(d, False); }
    if (argc > 0) { char t[620], dir[600]; kept("", dir, sizeof dir); mkdir(dir, 0755); snprintf(t, sizeof t, "%s.new", f); FILE *q = fopen(t, "w"); if (!q) return 1; fprintf(q, "tap=%d natural=%d typing=%d speed=%.2f\n", p.tap, p.natural, p.typing, p.speed); if (fclose(q) || rename(t, f)) return 1; }
    if (argc != -1) printf("tap=%d natural=%d typing=%d speed=%.2f\n", p.tap, p.natural, p.typing, p.speed); return 0;
}
static int watch(int argc, char **argv) {
    int f = inotify_init1(IN_CLOEXEC), w[32]; if (f < 0) return 1; if (argc > 32) argc = 32; for (int i = 0; i < argc; i++) w[i] = inotify_add_watch(f, argv[i], IN_CLOSE_WRITE | IN_MOVED_TO | IN_ONLYDIR); setvbuf(stdout, NULL, _IOLBF, 0);
    char b[8192] __attribute__((aligned(8))); ssize_t n; while ((n = read(f, b, sizeof b)) > 0) for (char *p = b; p < b + n;) { struct inotify_event *e = (void *)p; p += sizeof *e + e->len; if (!e->len || e->mask & IN_ISDIR || strchr(e->name, '\n')) continue; for (int i = 0; i < argc; i++) if (w[i] == e->wd) { printf("%s/%s\n", argv[i], e->name); break; } if (ferror(stdout)) return 0; }
    return 0;
}
int main(int argc, char **argv) {
    const char *c = argc > 1 ? argv[1] : ""; if (!strcmp(c, "bright")) return bright(argc - 2, argv + 2); if (!strcmp(c, "watch") && argc > 2) return watch(argc - 2, argv + 2);
    if (!strcmp(c, "vol") && argc > 2) { char v[20]; const char *sink = "@DEFAULT_AUDIO_SINK@"; if (!strcmp(argv[2], "mute")) execlp("wpctl", "wpctl", "set-mute", sink, "toggle", (char *)NULL); else if (!strcmp(argv[2], "mic")) execlp("wpctl", "wpctl", "set-mute", "@DEFAULT_AUDIO_SOURCE@", "toggle", (char *)NULL); else { int n = atoi(argv[2]); snprintf(v, sizeof v, "%d%%%c", abs(n), n < 0 ? '-' : '+'); execlp("wpctl", "wpctl", "set-volume", "-l", "1.0", sink, v, (char *)NULL); } return 1; }
    if (strcmp(c, "touch") && strcmp(c, "mouse") && strcmp(c, "apply")) { fputs("krox-hw bright [N|+N|-N] | vol +N|-N|mute|mic | touch|mouse [tap= natural= typing= speed=] | apply | watch FOLDER...\n", stderr); return 2; }
    if (!(d = XOpenDisplay(NULL))) return 1; XSetErrorHandler(quiet); int op, ev, er, ma = 2, mi = 0; if (!XQueryExtension(d, "XInputExtension", &op, &ev, &er) || XIQueryVersion(d, &ma, &mi) != Success) { puts("none"); return 1; }
    if (!strcmp(c, "apply")) { pad("touch", -1, NULL); pad("mouse", -1, NULL); return 0; } return pad(c, argc - 2, argv + 2);
}
