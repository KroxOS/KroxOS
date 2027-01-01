/* krox-splash: the first picture, straight on the screen's memory (/dev/fb0), until the desktop has the screen.
   The mark draws itself, then a light runs along the line below it. It ends when the X server is up. */
#define _GNU_SOURCE
#include <cairo.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/kd.h>
#include <math.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
static volatile sig_atomic_t quit; static void stop(int s) { (void)s; quit = 1; }
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static void mark(cairo_t *c, double x, double y, double s) { double t = s * .24, l = s * .36; cairo_move_to(c, x + l, y); cairo_line_to(c, x + l + t, y); cairo_line_to(c, x + t, y + s); cairo_line_to(c, x, y + s); cairo_close_path(c); cairo_move_to(c, x + s * .98, y); cairo_line_to(c, x + s * 1.3, y); cairo_line_to(c, x + s * .76, y + s * .5); cairo_line_to(c, x + s * .96, y + s); cairo_line_to(c, x + s * .66, y + s); cairo_line_to(c, x + s * .44, y + s * .5); cairo_close_path(c); }
int main(int argc, char **argv) {
    const char *dev = argc > 1 ? argv[1] : "/dev/fb0"; int f = -1; for (int i = 0; i < 1200 && f < 0 && access("/tmp/.X11-unix/X0", F_OK); i++) { f = open(dev, O_RDWR | O_CLOEXEC); if (f < 0) usleep(50000); } struct fb_var_screeninfo v; struct fb_fix_screeninfo x; if (f < 0) return 0;      /* no such screen, or the desktop is there already */
    if (ioctl(f, FBIOGET_VSCREENINFO, &v) || ioctl(f, FBIOGET_FSCREENINFO, &x) || v.bits_per_pixel != 32) return 1;
    size_t len = (size_t)x.line_length * v.yres; uint8_t *fb = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, f, 0); if (fb == MAP_FAILED) return 1; int tty = open("/dev/tty1", O_RDWR | O_NOCTTY | O_CLOEXEC); if (tty >= 0) ioctl(tty, KDSETMODE, KD_GRAPHICS); signal(SIGTERM, stop); signal(SIGINT, stop);
    enum { W = 360, H = 220 }; int ox = ((int)v.xres - W) / 2, oy = ((int)v.yres - H) / 2; if (ox < 0 || oy < 0) return 1; cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, W, H); const unsigned bg = 0x0b0c10; for (unsigned y = 0; y < v.yres; y++) { uint32_t *p = (uint32_t *)(void *)(fb + y * x.line_length); for (unsigned i = 0; i < v.xres; i++) p[i] = bg; }
    double t0 = now(), end = 0; for (;;) {
        double t = now() - t0; if (!end && (quit || !access("/tmp/.X11-unix/X0", F_OK))) end = t; if (end && t - end > .25) break; if (t > 60) break; double out = end ? 1 - (t - end) / .25 : 1, in = fmin(1, t / .6), e = 1 - pow(1 - in, 3); cairo_t *c = cairo_create(s); cairo_set_source_rgb(c, 0x0b / 255., 0x0c / 255., 0x10 / 255.); cairo_paint(c);
        cairo_save(c); cairo_rectangle(c, 0, 20, W, 96 * e); cairo_clip(c); mark(c, W / 2. - 54, 20 + (1 - e) * 14, 84); cairo_set_source_rgba(c, 1, .353, .263, out * e); cairo_fill(c); cairo_restore(c); double w = 150, y = 160, lx = W / 2. - w / 2; cairo_rectangle(c, lx, y, w, 3); cairo_set_source_rgba(c, 1, 1, 1, .12 * out * e); cairo_fill(c); double q = fmod(t * .9, 1.4) - .2, a = fmax(0, q - .22) * w, b = fmin(1, q) * w; if (b > a) { cairo_rectangle(c, lx + a, y, b - a, 3); cairo_set_source_rgba(c, 1, .353, .263, out * e); cairo_fill(c); }
        cairo_destroy(c); cairo_surface_flush(s); const uint8_t *px = cairo_image_surface_get_data(s); int st = cairo_image_surface_get_stride(s); for (int i = 0; i < H; i++) memcpy(fb + (size_t)(oy + i) * x.line_length + (size_t)ox * 4, px + i * st, W * 4); struct timespec z = { 0, 16000000 }; nanosleep(&z, NULL);
    }
    return 0;      /* the console stays quiet: the X server takes the screen from here */
}
