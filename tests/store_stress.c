/* store_stress DIR SEED N : N random changes to files in DIR, as programs make them; then, and with N = 0 only, a sum of all that is there. */
#define _GNU_SOURCE
#include <dirent.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
static uint64_t x; static unsigned r(unsigned n) { x ^= x << 13; x ^= x >> 7; x ^= x << 17; return (unsigned)((x >> 20) % n); }
static uint64_t h(uint64_t a, const void *v, size_t n) { const unsigned char *b = v; while (n--) a = (a ^ *b++) * 1099511628211ull; return a; }
static int cmp(const void *a, const void *b) { return strcmp(*(char **)a, *(char **)b); }
static unsigned files, dirs; static int verbose; static uint64_t sum(const char *d) {
    DIR *q = opendir(d); char *n[5000]; int k = 0; uint64_t t = 7; for (struct dirent *e; q && (e = readdir(q));) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) n[k++] = strdup(e->d_name); if (q) closedir(q); qsort(n, (size_t)k, sizeof *n, cmp);
    for (int i = 0; i < k; i++) { char p[4096]; snprintf(p, sizeof p, "%s/%s", d, n[i]); struct stat s; lstat(p, &s); uint64_t u = h(7, n[i], strlen(n[i])); unsigned m = s.st_mode; u = h(u, &m, 4); if (S_ISDIR(m)) { dirs++; u ^= sum(p) * 31; } else if (S_ISLNK(m)) { char l[4096]; ssize_t z = readlink(p, l, sizeof l); u = h(u, l, (size_t)z); } else { files++; static char b[1 << 20]; int f = open(p, O_RDONLY); ssize_t z; while ((z = read(f, b, sizeof b)) > 0) u = h(u, b, (size_t)z); close(f); long long sz = s.st_size; u = h(u, &sz, 8); long long mt = s.st_mtime; u = h(u, &mt, 8); } if (verbose) printf("%016llx %06o %lld %s %lld\n", (unsigned long long)u, m, S_ISREG(m) ? (long long)s.st_size : 0, p, S_ISREG(m) ? (long long)s.st_mtime : 0); t = t * 1000003 ^ u; free(n[i]); }
    return t;
}
int main(int c, char **v) {
    if (c < 4) return 2; verbose = c > 4; x = strtoull(v[2], 0, 10) * 0x9e3779b97f4a7c15ull + 1; int n = atoi(v[3]); if (n) mkdir(v[1], 0755); if (chdir(v[1])) { perror(v[1]); return 1; } static char b[300000];
    for (int i = 0; i < n; i++) {
        char p[80], q[80]; static const char *d[] = { ".", "a", "b", "a/c", "b/d", "e" }; for (int k = 1; k < 6; k++) if (!r(40)) mkdir(d[k], 0755); snprintf(p, sizeof p, "%s/f%u", d[r(6)], r(25)); snprintf(q, sizeof q, "%s/f%u", d[r(6)], r(25)); for (size_t k = 0; k < 64; k++) b[r(sizeof b)] = (char)r(256); int f;
        switch (r(16)) {
        case 0: case 1: if ((f = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644)) >= 0) { if (write(f, b + r(1000), r(r(8) ? 9000 : 290000))) {} close(f); } break;
        case 2: case 3: if ((f = open(p, O_WRONLY | O_CREAT, 0600)) >= 0) { if (pwrite(f, b + r(1000), r(20000), r(200000))) {} close(f); } break;
        case 4: if ((f = open(p, O_WRONLY | O_APPEND)) >= 0) { if (write(f, b, r(5000))) {} if (!r(4)) fsync(f); close(f); } break;
        case 5: if (truncate(p, r(3) ? r(20000) : r(400000))) {} break; case 6: case 7: rename(p, q); break; case 8: unlink(p); break; case 9: if (!r(3)) { rename(d[1 + r(5)], r(2) ? "b/m" : "m"); } break; case 10: if (!r(6)) { rmdir(d[1 + r(5)]); rename("m", d[1 + r(5)]); rename("b/m", d[1 + r(5)]); } break;
        case 11: if (!symlink(p, q)) {} break; case 12: if (r(2)) { struct stat s; if (!lstat(p, &s) && S_ISREG(s.st_mode)) chmod(p, r(2) ? 0640 : 0755); } break; case 13: if (!link(p, q)) {} break;
        case 14: { struct stat s; if ((f = open(p, O_RDWR | O_NOFOLLOW)) >= 0) { if (!fstat(f, &s) && s.st_size > 100 && S_ISREG(s.st_mode)) { char *m = mmap(NULL, (size_t)s.st_size, PROT_READ | PROT_WRITE, MAP_SHARED, f, 0); if (m != MAP_FAILED) { for (int k = 0; k < 5; k++) m[r((unsigned)s.st_size)] = (char)r(256); munmap(m, (size_t)s.st_size); } } close(f); } break; }
        case 15: { char t[100]; snprintf(t, sizeof t, "%s.tmp", p); if ((f = open(t, O_WRONLY | O_CREAT | O_TRUNC, 0644)) >= 0) { if (write(f, b + r(1000), r(30000))) {} if (r(2)) fsync(f); close(f); rename(t, p); } break; }
        } if (!r(300)) usleep(r(3000000)); }
    if (n) sync(); uint64_t t = sum("."); printf("%016llx  %u files, %u folders\n", (unsigned long long)t, files, dirs); return 0;
}
