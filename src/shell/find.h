/* Search on this machine only. All names under the home folder are kept in memory, folded to plain small letters; a search looks at
   every one of them. The list is read again by a thread of its own each time the palette opens, so typing never waits for a disk. */
typedef struct { char *names, *low; unsigned *off; unsigned *par; unsigned char *dir; unsigned n, cap; size_t len, room, llen, lroom; unsigned *loff; } Index;
static Index *idx, *idx_new; static pthread_mutex_t idx_m = PTHREAD_MUTEX_INITIALIZER; static bool idx_busy; static double idx_ms; static int idx_pipe[2] = { -1, -1 };
static void idx_add(Index *x, const char *name, unsigned par, bool dir) {
    size_t l = strlen(name) + 1; char f[600]; fold(f, name, sizeof f); size_t m = strlen(f) + 1; if (x->n == x->cap) { x->cap = x->cap ? x->cap * 2 : 4096; x->off = realloc(x->off, x->cap * sizeof *x->off); x->loff = realloc(x->loff, x->cap * sizeof *x->loff); x->par = realloc(x->par, x->cap * sizeof *x->par); x->dir = realloc(x->dir, x->cap); }
    while (x->len + l > x->room) x->names = realloc(x->names, x->room = x->room ? x->room * 2 : 65536); while (x->llen + m > x->lroom) x->low = realloc(x->low, x->lroom = x->lroom ? x->lroom * 2 : 65536);
    x->off[x->n] = (unsigned)x->len; x->loff[x->n] = (unsigned)x->llen; memcpy(x->names + x->len, name, l); memcpy(x->low + x->llen, f, m); x->len += l; x->llen += m; x->par[x->n] = par; x->dir[x->n++] = dir;
}
static void idx_free(Index *x) { if (!x) return; free(x->names); free(x->low); free(x->off); free(x->loff); free(x->par); free(x->dir); free(x); }
static void idx_path(Index *x, unsigned i, char *o, size_t n) { if (x->par[i] == i) { snprintf(o, n, "%s", x->names + x->off[i]); return; } char p[2048]; idx_path(x, x->par[i], p, sizeof p); snprintf(o, n, "%s/%s", p, x->names + x->off[i]); }
static void *idx_run(void *u) {
    (void)u; setpriority(PRIO_PROCESS, (id_t)gettid(), 10); double t = now_ms(); Index *x = calloc(1, sizeof *x); const char *h = getenv("HOME"); idx_add(x, h ? h : "/", 0, true);
    for (unsigned i = 0; i < x->n && x->n < 400000; i++) { if (!x->dir[i]) continue; char p[2048]; idx_path(x, i, p, sizeof p); DIR *q = opendir(p); struct dirent *e; while (q && (e = readdir(q))) { if (e->d_name[0] == '.') continue; bool dir = e->d_type == DT_DIR; if (e->d_type == DT_UNKNOWN) { struct stat s; char f[2400]; snprintf(f, sizeof f, "%s/%s", p, e->d_name); dir = !lstat(f, &s) && S_ISDIR(s.st_mode); } idx_add(x, e->d_name, i, dir); } if (q) closedir(q); }
    pthread_mutex_lock(&idx_m); idx_free(idx_new); idx_new = x; idx_ms = now_ms() - t; idx_busy = false; pthread_mutex_unlock(&idx_m); if (write(idx_pipe[1], "x", 1) < 0) {} return NULL;
}
static void idx_refresh(void) { pthread_mutex_lock(&idx_m); bool go = !idx_busy; idx_busy = true; pthread_mutex_unlock(&idx_m); if (!go) return; pthread_t t; pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED); pthread_attr_setstacksize(&a, 262144); if (pthread_create(&t, &a, idx_run, NULL)) idx_busy = false; pthread_attr_destroy(&a); }
static void idx_take(void) { char z[8]; while (read(idx_pipe[0], z, sizeof z) > 0) {} pthread_mutex_lock(&idx_m); if (idx_new) { idx_free(idx); idx = idx_new; idx_new = NULL; } pthread_mutex_unlock(&idx_m); }
/* The best matches: the start of a name counts most, then the start of a word, then anywhere; short names first. */
static int idx_find(const char *q, unsigned *out, int max, double *us) {
    double t = now_ms(); int n = 0, sc[32]; size_t ql = strlen(q); if (!idx || !ql) return 0; const char *p = idx->low, *end = idx->low + idx->llen; unsigned i = 0;
    while (p < end && (p = memmem(p, (size_t)(end - p), q, ql))) {
        unsigned lo = i, hi = idx->n - 1, at = (unsigned)(p - idx->low); while (lo < hi) { unsigned m = (lo + hi + 1) / 2; if (idx->loff[m] <= at) lo = m; else hi = m - 1; } i = lo; const char *s = idx->low + idx->loff[i]; int len = (int)strlen(s);
        int v = (at == idx->loff[i] ? 0 : !isalnum((unsigned char)p[-1]) ? 300 : 600) + (len > 250 ? 250 : len) - (idx->dir[i] ? 5 : 0);
        if (i && (n < max || v < sc[max - 1])) { int k = n < max ? n++ : max - 1; while (k > 0 && sc[k - 1] > v) { sc[k] = sc[k - 1]; out[k] = out[k - 1]; k--; } sc[k] = v; out[k] = i; }
        p = s + len + 1; if (++i >= idx->n) break;
    }
    *us = (now_ms() - t) * 1000; return n;
}
