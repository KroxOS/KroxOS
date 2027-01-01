/* krox-run FILE [ARGS]: opens a Windows program, or says in plain words why it cannot. */
#define _GNU_SOURCE
#include <sys/utsname.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <sys/prctl.h>
#include "../apps/theme.h"
#include <gdk/gdkx.h>
#include "pe.h"

static void explain(const char *head, const char *text) {
    if (gtk_init_check(NULL, NULL)) { krox_theme(); krox_say(NULL, head, text, "OK", NULL); }
    else fprintf(stderr, "%s\n%s\n", head, text);
}
/* DXVK needs a real graphics card with Vulkan 1.3. Asked once per session. */
static bool good_vulkan(void) {
    const char *force = g_getenv("KROX_DXVK"); if (force) return force[0] == '1';
    GDir *q = g_dir_open("/dev/dri", 0, NULL); const char *n; bool card = false; /* no graphics card, no need to ask */
    while (q && (n = g_dir_read_name(q))) card |= g_str_has_prefix(n, "renderD");
    if (q) g_dir_close(q);
    if (!card) return false;
    char *note = g_build_filename(g_get_user_runtime_dir(), "krox-vulkan", NULL), *old = NULL; bool ok = false;
    if (g_file_get_contents(note, &old, NULL, NULL)) ok = old[0] == '1';
    else {
        char *out = NULL, *argv[] = { "timeout", "10", "vulkaninfo", "--summary", NULL };
        if (g_spawn_sync(NULL, argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, &out, NULL, NULL, NULL) && out) {
            char **g = g_strsplit(out, "GPU", -1);
            for (int i = 1; g[i]; i++) {
                int maj = 0, min = 0; char *v = strstr(g[i], "apiVersion"); if (v && (v = strchr(v, '='))) sscanf(v, "= %d.%d", &maj, &min);
                if (!strstr(g[i], "DEVICE_TYPE_CPU") && strstr(g[i], "DEVICE_TYPE_") && (maj > 1 || (maj == 1 && min >= 3))) ok = true;
            }
            g_strfreev(g);
        }
        g_free(out); g_file_set_contents(note, ok ? "1" : "0", 1, NULL);
    }
    g_free(old); g_free(note); return ok;
}
static bool anticheat(const char *dir) {
    GDir *q = g_dir_open(dir, 0, NULL); const char *n; bool r = false;
    while (q && (n = g_dir_read_name(q))) { char *l = g_ascii_strdown(n, -1); r |= strstr(l, "easyanticheat") || strstr(l, "battleye") || strstr(l, "vanguard"); g_free(l); }
    if (q) g_dir_close(q);
    return r;
}

/* ---- "Opening ..." while Wine starts ---- */
static int toast_windows = -1;
static int count_windows(void) {
    GdkAtom t; int f, n; guchar *v = NULL;
    if (!gdk_property_get(gdk_get_default_root_window(), gdk_atom_intern("_NET_CLIENT_LIST", FALSE), GDK_NONE, 0, 4096, FALSE, &t, &f, &n, &v)) return 0;
    g_free(v); return n;
}
/* The window list changes when the program's window is there: the X server says so. */
static GdkFilterReturn on_root(GdkXEvent *x, GdkEvent *e, gpointer u) {
    (void)e; (void)u; XEvent *v = x; if (v->type == PropertyNotify && v->xproperty.atom == gdk_x11_get_xatom_by_name("_NET_CLIENT_LIST")) { int n = count_windows(); if (n > toast_windows) gtk_main_quit(); toast_windows = n; }
    return GDK_FILTER_CONTINUE;
}
static gboolean toast_over(gpointer u) { (void)u; gtk_main_quit(); return FALSE; }
static int toast(const char *name) {
    if (!gtk_init_check(NULL, NULL)) return 0;
    krox_theme(); GtkWidget *w = gtk_window_new(GTK_WINDOW_POPUP), *l; char *t = g_strdup_printf(T("Opening %s"), name);
    l = gtk_label_new(t); g_free(t); gtk_label_set_ellipsize(GTK_LABEL(l), PANGO_ELLIPSIZE_MIDDLE); gtk_label_set_max_width_chars(GTK_LABEL(l), 50);
    gtk_container_set_border_width(GTK_CONTAINER(w), 16); gtk_container_add(GTK_CONTAINER(w), l);
    GdkMonitor *m = gdk_display_get_primary_monitor(gdk_display_get_default()); if (!m) m = gdk_display_get_monitor(gdk_display_get_default(), 0);
    GdkRectangle r = { 0, 0, 800, 600 }; if (m) gdk_monitor_get_geometry(m, &r);
    GtkRequisition q; gtk_widget_show_all(l); gtk_widget_get_preferred_size(w, NULL, &q);
    gtk_window_move(GTK_WINDOW(w), r.x + (r.width - q.width) / 2, r.y + r.height - 110);
    toast_windows = count_windows(); gtk_widget_show_all(w); prctl(PR_SET_PDEATHSIG, SIGTERM); if (getppid() == 1) return 0;
    GdkWindow *rw = gdk_get_default_root_window(); gdk_window_set_events(rw, gdk_window_get_events(rw) | GDK_PROPERTY_CHANGE_MASK); gdk_window_add_filter(rw, on_root, NULL); g_timeout_add_seconds(90, toast_over, NULL); gtk_main(); return 0;
}

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }

static int gone[2]; static void child_gone(int s) { (void)s; int e = errno; if (write(gone[1], "x", 1) < 0) {} errno = e; }
int main(int argc, char **argv) {
    if (argc == 3 && !strcmp(argv[1], "--toast")) return toast(argv[2]);
    if (argc == 3 && !strcmp(argv[1], "--check")) {     /* for the tests */
        static const char *k[] = { "win64", "win32", "arm", "dos", "library", "driver", "efi", "broken", "not", "noread" };
        PeInfo i = pe_check(argv[2]); printf("%s%s%s\n", k[i.kind], i.console ? " console" : "", i.dotnet ? " dotnet" : ""); return 0;
    }
    if (argc < 2) { fputs("usage: krox-run program.exe [arguments]\n", stderr); return 2; }
    char *path = g_canonicalize_filename(argv[1], NULL), *dir = g_path_get_dirname(path), *name = g_path_get_basename(path), *low = g_ascii_strdown(name, -1);
    char *shown = g_filename_display_name(name), *why = NULL;
    bool msi = g_str_has_suffix(low, ".msi"), bat = g_str_has_suffix(low, ".bat") || g_str_has_suffix(low, ".cmd"), lnk = g_str_has_suffix(low, ".lnk");
    PeInfo pe = { PE_WIN64, bat, false };
    if (!msi && !bat && !lnk) pe = pe_check(path); else if (access(path, R_OK)) pe.kind = PE_NOREAD;
    struct utsname un; bool own = !uname(&un) && !strcmp(un.sysname, "Krox");
    switch (pe.kind) {
    case PE_WIN32: if (own && access("/usr/lib/x86_64-linux-gnu/wine/i386-windows/ntdll.dll", R_OK)) why = "The parts for 32-bit programs are not ready on this disk yet. Open the daily KroxOS once and leave it on for a minute or two: it gets them ready by itself."; break;
    case PE_ARM: why = "It is made for ARM computers. Look for the x64 or 64-bit version on the maker's site."; break;
    case PE_DOS: why = "It is a program for MS-DOS or very old Windows (16-bit). KroxOS runs 32-bit and 64-bit Windows programs."; break;
    case PE_LIBRARY: why = "This is a part of another program, not a program itself. Look for a different .exe in the same folder."; break;
    case PE_DRIVER: why = "This is a Windows driver. KroxOS has its own drivers, so you do not need it."; break;
    case PE_EFI: why = "This starts before an operating system does, so no operating system can open it."; break;
    case PE_BROKEN: why = "The file is damaged or was not downloaded completely. Download it again."; break;
    case PE_NOT: why = "It has the name of a Windows program, but there is something else inside."; break;
    case PE_NOREAD: why = "The file cannot be read. It may have been moved, or the USB stick was pulled out."; break;
    default: break;
    }
    if (why) { char *h = g_strdup_printf(T("%s cannot be opened"), shown); explain(h, why); return 1; }

    if (pe.console && !isatty(0) && !g_getenv("KROX_IN_TERM")) { /* a text program needs a terminal to be seen in */
        g_setenv("KROX_IN_TERM", "1", TRUE); char **a = g_new0(char *, (gsize)argc + 5); int n = 0;
        a[n++] = "krox-term"; a[n++] = "--keep"; a[n++] = "-x"; a[n++] = argv[0]; a[n++] = path; for (int i = 2; i < argc; i++) a[n++] = argv[i];
        execvp(a[0], a); explain("The terminal did not start", g_strerror(errno)); return 1;
    }
    pid_t tp = 0;     /* say so at once, the rest takes a moment */
    if (!pe.console && g_getenv("DISPLAY")) { tp = fork(); if (tp == 0) { execlp("krox-run", "krox-run", "--toast", shown, (char *)NULL); _exit(0); } }
    { char *db = g_build_filename(g_get_home_dir(), ".local/share/krox/av/db", NULL); GDir *q = g_dir_open(db, 0, NULL); bool any = q && g_dir_read_name(q); if (q) g_dir_close(q); g_free(db);      /* only when there is something to look with */
      if (any) { int st = 0; char *ga[] = { "krox-av", "gate", path, NULL }; if (g_spawn_sync(NULL, ga, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, NULL, NULL, &st, NULL) && WIFEXITED(st) && WEXITSTATUS(st) == 1) { if (tp > 0) kill(tp, SIGTERM); char *h = g_strdup_printf(T("%s was not opened"), shown); explain(h, "The antivirus found a virus in it. It lies in quarantine now and can do nothing. You see it in Settings, under Antivirus."); return 1; } } }
    bool vk = good_vulkan();
    char *user = g_strdup(g_getenv("WINEDLLOVERRIDES"));
    char *ov = g_strdup_printf("%s%sd3d9,d3d10core,d3d11,dxgi,d3d12,d3d12core=%s;winemenubuilder.exe=b", user ? user : "", user ? ";" : "", vk ? "n,b" : "b");
    g_setenv("WINEDLLOVERRIDES", ov, TRUE); g_setenv("WINEDEBUG", "fixme-all", FALSE); g_setenv("DXVK_LOG_LEVEL", "none", FALSE); g_setenv("DXVK_LOG_PATH", "none", FALSE);
    if (chdir(dir)) {}

    int p[2]; if (pipe2(p, O_CLOEXEC) || pipe2(gone, O_CLOEXEC | O_NONBLOCK)) return 1;
    struct sigaction ca = { .sa_handler = child_gone, .sa_flags = SA_RESTART | SA_NOCLDSTOP }; sigaction(SIGCHLD, &ca, NULL);
    double t0 = now(); pid_t pid = fork();
    if (pid == 0) {
        if (!pe.console) { int z = open("/dev/null", O_RDWR); dup2(z, 0); dup2(z, 1); }
        dup2(p[1], 2); char **a = g_new0(char *, (gsize)argc + 5); int n = 0; a[n++] = "wine";
        if (msi) { a[n++] = "msiexec"; a[n++] = "/i"; } else if (bat) { a[n++] = "cmd"; a[n++] = "/c"; } else if (lnk) { a[n++] = "start"; a[n++] = "/wait"; a[n++] = "/unix"; }
        /* a name Windows understands (Z: is the whole system) spares a helper process */
        char *win = g_strconcat("Z:", path, NULL); if (!msi && !bat && !lnk && !strchr(path, '\\')) g_strdelimit(win, "/", '\\'); else win = path;
        a[n++] = win; for (int i = 2; i < argc; i++) a[n++] = argv[i];
        execvp(a[0], a); dprintf(2, "KROX-NOWINE\n"); _exit(126);
    }
    close(p[1]); if (pid < 0) return 1;
    /* keep the end of what Wine says; helpers of the program may hold the pipe after it ended */
    GString *log = g_string_new(NULL); int st = 0; bool quiet_ = false; bool ended = false; fcntl(p[0], F_SETFL, O_NONBLOCK);
    while (!ended) {
        struct pollfd f = { p[0], POLLIN, 0 }; char b[4096]; ssize_t n;
        /* sleeps until the program says something or a child ends (the pipe `gone` closes with it); nothing is asked in between */
        struct pollfd w2[2] = { f, { gone[0], POLLIN, 0 } }; if (quiet_) w2[0].fd = -1;
        poll(w2, 2, -1); if (w2[0].revents & POLLHUP && !(w2[0].revents & POLLIN)) quiet_ = true;
        if (w2[1].revents) { char z[16]; while (read(gone[0], z, sizeof z) > 0) {} }
        while ((n = read(p[0], b, sizeof b)) > 0) {
            if (pe.console) { if (write(2, b, (size_t)n) < 0) {} }
            g_string_append_len(log, b, n); if (log->len > 200000) g_string_erase(log, 0, 100000);
        }
        pid_t w = waitpid(pid, &st, WNOHANG); if (w == pid || (w < 0 && errno == ECHILD)) ended = true;
        while (tp && waitpid(tp, NULL, WNOHANG) == tp) tp = 0;
    }
    if (tp) { kill(tp, SIGTERM); waitpid(tp, NULL, 0); }
    double took = now() - t0; int code = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
    if (code == 0 || pe.console) return code;
    if (strstr(log->str, "explorer process failed to start")) { /* Wine gives its helper ten seconds; the first start from a slow stick can take longer. The second is quick. */
        const char *tries = g_getenv("KROX_TRY"); int n = tries ? atoi(tries) : 0;
        if (n < 3) { char t[12]; snprintf(t, sizeof t, "%d", n + 1); g_setenv("KROX_TRY", t, TRUE); if (user) g_setenv("WINEDLLOVERRIDES", user, TRUE); else g_unsetenv("WINEDLLOVERRIDES"); argv[1] = path; execvp("krox-run", argv); }
        explain(g_strdup_printf(T("%s did not start"), shown), "The computer or the stick was too slow this time. Try once more."); return code;
    }
    char *head = g_strdup_printf(T("%s did not start"), shown), *text = NULL, *miss = strstr(log->str, "err:module:import_dll Library ");
    if (strstr(log->str, "KROX-NOWINE")) text = g_strdup("The part of the system that runs Windows programs is missing.");
    else if (miss) { miss += strlen("err:module:import_dll Library "); size_t l = strcspn(miss, " \n"); text = g_strdup_printf(T("It needs %.*s, which is not on this system. If the program came as a .zip, extract all of it first. Otherwise install what the maker lists under requirements, often \"Visual C++ Redistributable\"."), (int)l, miss); }
    else if (took < 20 && anticheat(dir)) text = g_strdup("It uses an anti-cheat that only accepts real Windows. That cannot be fixed from here.");
    else if (took < 20) text = g_strdup_printf(T("It closed right after starting, with error %d. Not every Windows program works here yet; an older or 32-bit version sometimes does."), code);
    if (text) explain(head, text);
    return code;
}
