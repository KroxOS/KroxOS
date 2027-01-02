#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
typedef struct { uint32_t id, sub, rev, pad; uint64_t blen, mem, mlen; } I;
/* the card sends one packet to itself through its own memory reading: 1000 bytes out, 1000 bytes in, compared */
int main(void) { { int f = open("/dev/krox-card", O_RDWR); uint8_t mc[6] = { 2, 1, 2, 3, 4, 5 }; if (f < 0) { perror("open"); return 1; } ioctl(f, 0x5705, mc); close(f); } for (int t = 0; t < 5; t++) { int f = open("/dev/krox-card", O_RDWR); if (f < 0) { perror("open"); return 1; } I i; ioctl(f, 0x5701, &i); volatile uint32_t *r = mmap(0, i.blen, 3, MAP_SHARED, f, 0); uint8_t *m = mmap(0, i.mlen, 3, MAP_SHARED, f, 1l << 30); if (r == MAP_FAILED || m == MAP_FAILED) { perror("mmap"); return 1; }
    struct timespec a, b; clock_gettime(1, &a); volatile uint64_t s = 0; for (int k = 0; k < 1 << 20; k += 8) s += *(volatile uint64_t *)(m + k); clock_gettime(1, &b); long us = (b.tv_sec - a.tv_sec) * 1000000 + (b.tv_nsec - a.tv_nsec) / 1000;
    struct { uint32_t o, n, v; } c = { 4, 4, 0 }; ioctl(f, 0x5702, &c); c.v |= 6; ioctl(f, 0x5703, &c); int z = 0; for (unsigned k = 0; k < i.mlen; k += 4096) z |= m[k];
    uint64_t *td = (void *)(m + 0x1000), *rd = (void *)(m + 0x2000); uint8_t *tp = m + 0x4000, *rp = m + 0x8000; memset(tp, 0xff, 6); for (int k = 6; k < 1000; k++) tp[k] = (uint8_t)(k * 7 + t);
    r[0] = r[0] | 1 << 6; r[0x100 / 4] = 1 << 1 | 1 << 15 | 1 << 3 | 1 << 6; rd[0] = i.mem + 0x8000; rd[1] = 0; r[0xC000 / 4] = (uint32_t)(i.mem + 0x2000); r[0xC004 / 4] = 0; r[0xC008 / 4] = 4096; r[0xC00C / 4] = 2; r[0xC028 / 4] = 1 << 25; r[0xC018 / 4] = 1;
    r[0xE000 / 4] = (uint32_t)(i.mem + 0x1000); r[0xE004 / 4] = 0; r[0xE008 / 4] = 4096; r[0xE028 / 4] = 1 << 25; r[0x400 / 4] = 2; td[0] = i.mem + 0x4000; td[1] = 1000ull | (uint64_t)(1 | 8 | 2) << 24; __sync_synchronize(); r[0xE018 / 4] = 1; for (int k = 0; k < 200 && !(td[1] >> 32 & 1); k++) usleep(1000);
    printf("open %d: clean %d, 1 MB read in %ld us, packet read by the card: %s\n", t + 1, !z, us, td[1] >> 32 & 1 ? "yes" : "no"); close(f); } char b[400]; int p = open("/proc/krox-card", 0); ssize_t k = read(p, b, 399); b[k > 0 ? k : 0] = 0; puts(b); return 0; }
