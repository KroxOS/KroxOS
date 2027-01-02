/* krox-tone : three notes, to hear whether the speakers work. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <math.h>
#include <stdio.h>
int main(void) {
    void *h = dlopen("libasound.so.2", RTLD_NOW), *p; if (!h) { puts(dlerror()); return 1; }
    int (*open_)(void **, const char *, int, int), (*set)(void *, int, int, unsigned, unsigned, int, unsigned), (*drain)(void *), (*again)(void *, int, int), (*close_)(void *); long (*put)(void *, const void *, unsigned long);
    *(void **)&open_ = dlsym(h, "snd_pcm_open"); *(void **)&set = dlsym(h, "snd_pcm_set_params"); *(void **)&drain = dlsym(h, "snd_pcm_drain"); *(void **)&again = dlsym(h, "snd_pcm_recover"); *(void **)&close_ = dlsym(h, "snd_pcm_close"); *(void **)&put = dlsym(h, "snd_pcm_writei"); if (!open_ || !set || !drain || !again || !close_ || !put) return 1;
    if (open_(&p, "default", 0, 0)) return 1; if (set(p, 2, 3, 2, 48000, 1, 100000)) return 1; static short b[2048]; static const double hz[3] = { 523.25, 659.25, 783.99 };
    for (int n = 0; n < 48000 * 3 / 2;) { int k = 0; for (; k < 1024; k++) { int i = n + k, w = i / 14400 > 2 ? 2 : i / 14400; double t = (i - w * 14400) / 48000., v = 9000 * sin(2 * M_PI * hz[w] * t) * exp(-4 * t) * (t < .005 ? t / .005 : 1); b[k * 2] = b[k * 2 + 1] = (short)v; } long r = put(p, b, 1024); if (r < 0) { if (again(p, (int)r, 1) < 0) return 1; continue; } n += (int)r; }
    drain(p); close_(p); return 0;
}
