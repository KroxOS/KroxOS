/* krox-snapcopy FROM BEFORE TO : a copy of a layer. Files that are the same as in BEFORE (the last kept state) become a second
   name for that one, so they take no room; all others are copied. Rights, times, empty marks of overlayfs and its labels go along. */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>

static long long linked, copied, bytes;
static int bad;

static void fail(const char *p) { fprintf(stderr, "krox-snapcopy: %s: %s\n", p, strerror(errno)); bad = 1; }

static void labels(const char *a, const char *b) {
    char l[4096], v[8192];
    ssize_t n = llistxattr(a, l, sizeof l);
    for (char *p = l; n > 0 && p < l + n; p += strlen(p) + 1) {
        ssize_t k = lgetxattr(a, p, v, sizeof v);
        if (k >= 0) lsetxattr(b, p, v, (size_t)k, 0);
    }
}
static void looks(const char *b, const struct stat *s) {
    if (lchown(b, s->st_uid, s->st_gid)) fail(b);
    if (!S_ISLNK(s->st_mode)) chmod(b, s->st_mode & 07777);
    struct timespec t[2] = { s->st_atim, s->st_mtim };
    utimensat(AT_FDCWD, b, t, AT_SYMLINK_NOFOLLOW);
}
static bool same(const struct stat *a, const struct stat *b) {
    return S_ISREG(b->st_mode) && a->st_size == b->st_size && a->st_mode == b->st_mode && a->st_uid == b->st_uid && a->st_gid == b->st_gid
        && a->st_mtim.tv_sec == b->st_mtim.tv_sec && a->st_mtim.tv_nsec == b->st_mtim.tv_nsec;
}
static void file(const char *a, const char *b, const struct stat *s) {
    int f = open(a, O_RDONLY | O_NOFOLLOW);
    if (f < 0) { if (errno != ENOENT) fail(a); return; }          /* went away while we worked */
    int g = open(b, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (g < 0) { fail(b); close(f); return; }
    for (;;) {
        static char z[1 << 16];
        ssize_t n = copy_file_range(f, NULL, g, NULL, 1 << 30, 0);
        if (n < 0) { n = read(f, z, sizeof z); if (n > 0 && write(g, z, (size_t)n) != n) n = -1; }
        if (n < 0) fail(b);
        if (n <= 0) break;
        bytes += n;
    }
    close(f); if (close(g)) fail(b);
    labels(a, b); looks(b, s); copied++;
}
static void go(const char *a, const char *o, const char *b) {
    struct stat s, q;
    if (lstat(a, &s)) { if (errno != ENOENT) fail(a); return; }
    if (S_ISDIR(s.st_mode)) {
        if (mkdir(b, 0700) && errno != EEXIST) { fail(b); return; }
        labels(a, b);
        DIR *d = opendir(a);
        for (struct dirent *e; d && (e = readdir(d));) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            char *x, *y, *z;
            if (asprintf(&x, "%s/%s", a, e->d_name) < 0 || asprintf(&y, "%s/%s", o, e->d_name) < 0 || asprintf(&z, "%s/%s", b, e->d_name) < 0) exit(1);
            go(x, y, z); free(x); free(y); free(z);
        }
        if (d) closedir(d);
        looks(b, &s);
    } else if (S_ISREG(s.st_mode)) {
        if (!lstat(o, &q) && same(&s, &q) && !link(o, b)) linked++; else file(a, b, &s);
    } else if (S_ISLNK(s.st_mode)) {
        char t[4097]; ssize_t n = readlink(a, t, 4096);
        if (n < 0) { fail(a); return; }
        t[n] = 0; if (symlink(t, b)) fail(b); looks(b, &s);
    } else if (!S_ISSOCK(s.st_mode)) {
        if (mknod(b, s.st_mode, s.st_rdev)) fail(b); else looks(b, &s);
    }
}
int main(int argc, char **argv) {
    if (argc != 4) return 2;
    go(argv[1], argv[2], argv[3]);
    int f = open(argv[3], O_RDONLY); if (f >= 0) { syncfs(f); close(f); }
    printf("%lld %lld %lld\n", linked, copied, bytes);
    return bad;
}
