/* What the file manager lists: a folder, a search, or a view of the whole home folder. The disk is read by a thread of its own
   that hands over the rows in small parts, so the window never waits, however large a folder is or however slow the disk.
   A new wish ends the one before: each thread knows its number and stops when that is no longer the newest. */
#include <dirent.h>
#include <sys/xattr.h>
#include "../common/fold.h"
enum { V_FOLDER, V_SEARCH, V_RECENT, V_BIG, V_TAGS };
#define TAGKEY "user.krox.tags"
typedef struct { char *path, *tags, *key; gint64 size, time; gboolean dir; } Row;      /* key: what the name is sorted by */
typedef struct { int gen, view; char *root, *q; gboolean hidden, first, last; Row *r; guint n, seen; double ms; int err; } Part;
static void row_free(Row *r) { g_free(r->path); g_free(r->tags); g_free(r->key); }
static char *key_of(const char *path) { const char *n = strrchr(path, '/') + 1; if (g_utf8_validate(n, -1, NULL)) return g_utf8_collate_key_for_filename(n, -1); return g_strdup(n); }
static gint want_gen; static void rows_got(Part *p);
static gboolean rows_idle(gpointer u) { Part *p = u; if (p->gen == g_atomic_int_get(&want_gen)) rows_got(p); for (guint i = 0; i < p->n; i++) row_free(&p->r[i]); g_free(p->r); g_free(p->root); g_free(p->q); g_free(p); return FALSE; }
static char *tags_of(const char *p) { char b[512]; ssize_t n = getxattr(p, TAGKEY, b, sizeof b - 1); if (n <= 0) return NULL; b[n] = 0; return g_utf8_validate(b, -1, NULL) ? g_strdup(b) : NULL; }
static gboolean has_tag(const char *tags, const char *t) { if (!tags) return FALSE; if (!t || !*t) return TRUE; size_t l = strlen(t); for (const char *p = tags; (p = strstr(p, t)); p += l) if ((p == tags || p[-1] == ',') && (!p[l] || p[l] == ',')) return TRUE; return FALSE; }
/* Names below a folder, kept for half a minute, so that each further letter of a search costs only the comparison. */
typedef struct { char *root; gboolean hidden; gint64 at; GPtrArray *dirs; GArray *par; GString *low, *names; GArray *lo, *no; } Names; static Names *kept; static GMutex kept_m;
static void names_free(Names *x) { if (!x) return; g_free(x->root); g_ptr_array_free(x->dirs, TRUE); g_array_free(x->par, TRUE); g_array_free(x->lo, TRUE); g_array_free(x->no, TRUE); g_string_free(x->low, TRUE); g_string_free(x->names, TRUE); g_free(x); }
#define STOP(p) ((p)->gen != g_atomic_int_get(&want_gen))
static Names *names_read(Part *p) {
    Names *x = g_new0(Names, 1); x->root = g_strdup(p->root); x->hidden = p->hidden; x->dirs = g_ptr_array_new_with_free_func(g_free); x->par = g_array_new(FALSE, FALSE, 4); x->lo = g_array_new(FALSE, FALSE, 4); x->no = g_array_new(FALSE, FALSE, 4); x->low = g_string_new(NULL); x->names = g_string_new(NULL); g_ptr_array_add(x->dirs, g_strdup(p->root));
    for (guint i = 0; i < x->dirs->len && x->par->len < 1000000; i++) { if (STOP(p)) { names_free(x); return NULL; } const char *dn = x->dirs->pdata[i]; DIR *q = opendir(dn); struct dirent *e;
        while (q && (e = readdir(q))) { if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || (e->d_name[0] == '.' && !p->hidden)) continue; char f[600]; if (g_utf8_validate(e->d_name, -1, NULL)) fold(f, e->d_name, sizeof f); else g_strlcpy(f, e->d_name, sizeof f); guint a = (guint)x->low->len, b = (guint)x->names->len; g_string_append_len(x->low, f, (gssize)strlen(f) + 1); g_string_append_len(x->names, e->d_name, (gssize)strlen(e->d_name) + 1); g_array_append_val(x->lo, a); g_array_append_val(x->no, b); g_array_append_val(x->par, i);
            gboolean dir = e->d_type == DT_DIR; if (e->d_type == DT_UNKNOWN) { struct stat s; char *c = g_strconcat(dn, "/", e->d_name, NULL); dir = !lstat(c, &s) && S_ISDIR(s.st_mode); g_free(c); } if (dir) g_ptr_array_add(x->dirs, g_strconcat(strcmp(dn, "/") ? dn : "", "/", e->d_name, NULL)); }
        if (q) closedir(q); }
    x->at = g_get_monotonic_time(); return x;
}
static Part *part(Part *p, GArray *a, gboolean last) { Part *q = g_new0(Part, 1); q->gen = p->gen; q->view = p->view; q->root = g_strdup(p->root); q->q = g_strdup(p->q); q->first = p->first; p->first = FALSE; q->last = last; q->seen = p->seen; q->ms = p->ms; q->err = p->err; q->n = a->len; q->r = g_memdup2(a->data, a->len * sizeof(Row)); g_array_set_size(a, 0); return q; }
static void take(GArray *a, char *path) { struct stat s; if (stat(path, &s) && lstat(path, &s)) { g_free(path); return; } Row r = { path, tags_of(path), key_of(path), s.st_size, s.st_mtime, S_ISDIR(s.st_mode) }; g_array_append_val(a, r); }
static int by_time(const void *a, const void *b) { const Row *x = a, *y = b; return x->time < y->time ? 1 : x->time > y->time ? -1 : 0; }
static int by_size(const void *a, const void *b) { const Row *x = a, *y = b; return x->size < y->size ? 1 : x->size > y->size ? -1 : 0; }
static void trim(GArray *a, int (*f)(const void *, const void *), guint keep) { qsort(a->data, a->len, sizeof(Row), f); for (guint i = keep; i < a->len; i++) row_free(&((Row *)(void *)a->data)[i]); if (a->len > keep) g_array_set_size(a, keep); }
static gpointer rows_run(gpointer u) {
    Part *p = u; GArray *a = g_array_new(FALSE, FALSE, sizeof(Row)); gint64 t0 = g_get_monotonic_time(), sent = t0; p->first = TRUE;
#define SEND(end) do { p->ms = (double)(g_get_monotonic_time() - t0) / 1000; g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, rows_idle, part(p, a, end), NULL); sent = g_get_monotonic_time(); } while (0)
    if (p->view == V_FOLDER) { DIR *q = opendir(p->root); if (!q) p->err = errno; struct dirent *e; while (q && !STOP(p) && (e = readdir(q))) { if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || (e->d_name[0] == '.' && !p->hidden)) continue; p->seen++; take(a, g_strconcat(strcmp(p->root, "/") ? p->root : "", "/", e->d_name, NULL)); if (g_get_monotonic_time() - sent > (p->first ? 50000 : 300000)) SEND(FALSE); } if (q) closedir(q); }
    else {
        g_mutex_lock(&kept_m); Names *x = kept; kept = NULL; g_mutex_unlock(&kept_m); if (x && (strcmp(x->root, p->root) || x->hidden != p->hidden || g_get_monotonic_time() - x->at > 30000000)) { names_free(x); x = NULL; }
        if (!x) x = names_read(p);
        if (x) { gint64 t1 = g_get_monotonic_time(); p->seen = x->par->len; char q[300] = ""; if (p->q && p->view == V_SEARCH) fold(q, p->q, sizeof q); guint n = 0; const guint *no = (guint *)(void *)x->no->data, *pa = (guint *)(void *)x->par->data;
#define PATH(i) g_strconcat(strcmp(x->dirs->pdata[pa[i]], "/") ? (char *)x->dirs->pdata[pa[i]] : "", "/", x->names->str + no[i], NULL)
            if (p->view == V_SEARCH) { const guint *lo = (guint *)(void *)x->lo->data; GArray *hit = g_array_new(FALSE, FALSE, 4); size_t ql = strlen(q); const char *s = x->low->str, *end = s + x->low->len, *c = s; guint i = 0; while (ql && c < end && hit->len < 3000 && (c = memmem(c, (size_t)(end - c), q, ql))) { guint at = (guint)(c - s), l = i, h = p->seen - 1; while (l < h) { guint m = (l + h + 1) / 2; if (lo[m] <= at) l = m; else h = m - 1; } i = l; g_array_append_val(hit, i); c = s + lo[i] + strlen(s + lo[i]) + 1; } p->ms = (double)(g_get_monotonic_time() - t1) / 1000; double ms = p->ms; for (n = 0; n < hit->len && !STOP(p); n++) { take(a, PATH(g_array_index(hit, guint, n))); if (g_get_monotonic_time() - sent > 100000) SEND(FALSE); } g_array_free(hit, TRUE); p->ms = ms; g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, rows_idle, part(p, a, TRUE), NULL); }
            else for (guint i = 0; i < p->seen && !STOP(p); i++) { char *c = PATH(i); if (p->view == V_TAGS) { char *t = tags_of(c); if (has_tag(t, p->q)) take(a, c); else g_free(c); g_free(t); if (a->len && g_get_monotonic_time() - sent > 150000) SEND(FALSE); continue; }
                struct stat s; if (lstat(c, &s) || !S_ISREG(s.st_mode)) { g_free(c); continue; } Row r = { c, NULL, NULL, s.st_size, s.st_mtime, FALSE }; g_array_append_val(a, r); if (a->len > 4000) trim(a, p->view == V_BIG ? by_size : by_time, 200); }
            if (p->view == V_RECENT || p->view == V_BIG) { trim(a, p->view == V_BIG ? by_size : by_time, 200); for (guint i = 0; i < a->len; i++) { Row *r = &g_array_index(a, Row, i); r->tags = tags_of(r->path); r->key = key_of(r->path); } }
            g_mutex_lock(&kept_m); names_free(kept); kept = x; g_mutex_unlock(&kept_m); }
    }
    if (p->view != V_SEARCH) SEND(TRUE); g_array_free(a, TRUE); g_free(p->root); g_free(p->q); g_free(p); return NULL;
}
static void rows_ask(int view, const char *root, const char *q, gboolean hidden_) { Part *p = g_new0(Part, 1); p->gen = g_atomic_int_add(&want_gen, 1) + 1; p->view = view; p->root = g_strdup(root); p->q = g_strdup(q); p->hidden = hidden_; g_thread_unref(g_thread_new("rows", rows_run, p)); }
/* What changed on the disk is not in the kept names. */
static void rows_forget(void) { g_mutex_lock(&kept_m); names_free(kept); kept = NULL; g_mutex_unlock(&kept_m); }

/* ---- the list the window looks at: one flat array, and the texts are made only for the rows that are on the screen ---- */
enum { C_ICON, C_NAME, C_SIZE, C_DATE, C_PATH, C_BYTES, C_TIME, C_DIR, C_TAG, C_WHERE, NCOL };
typedef struct { GObject o; GArray *a; int by, down, stamp; } Flat; typedef struct { GObjectClass c; } FlatClass; static const char *row_icon(const Row *r); static char *tag_dots(const char *tags);
static GtkTreeModelFlags f_flags(GtkTreeModel *m) { (void)m; return GTK_TREE_MODEL_LIST_ONLY | GTK_TREE_MODEL_ITERS_PERSIST; }
static gint f_ncol(GtkTreeModel *m) { (void)m; return NCOL; }
static GType f_type(GtkTreeModel *m, gint c) { (void)m; return c == C_BYTES || c == C_TIME ? G_TYPE_INT64 : c == C_DIR ? G_TYPE_BOOLEAN : G_TYPE_STRING; }
static gboolean f_at(GtkTreeModel *m, GtkTreeIter *it, gint i) { Flat *f = (Flat *)(void *)m; if (i < 0 || (guint)i >= f->a->len) return FALSE; it->stamp = f->stamp; it->user_data = GINT_TO_POINTER(i); return TRUE; }
static gboolean f_iter(GtkTreeModel *m, GtkTreeIter *it, GtkTreePath *p) { return f_at(m, it, gtk_tree_path_get_indices(p)[0]); }
static GtkTreePath *f_path(GtkTreeModel *m, GtkTreeIter *it) { (void)m; return gtk_tree_path_new_from_indices(GPOINTER_TO_INT(it->user_data), -1); }
static gboolean f_next(GtkTreeModel *m, GtkTreeIter *it) { return f_at(m, it, GPOINTER_TO_INT(it->user_data) + 1); }
static gboolean f_kids(GtkTreeModel *m, GtkTreeIter *it, GtkTreeIter *up) { return !up && f_at(m, it, 0); }
static gboolean f_has(GtkTreeModel *m, GtkTreeIter *it) { (void)m; (void)it; return FALSE; }
static gint f_count(GtkTreeModel *m, GtkTreeIter *it) { return it ? 0 : (gint)((Flat *)(void *)m)->a->len; }
static gboolean f_nth(GtkTreeModel *m, GtkTreeIter *it, GtkTreeIter *up, gint n) { return !up && f_at(m, it, n); }
static gboolean f_up(GtkTreeModel *m, GtkTreeIter *it, GtkTreeIter *k) { (void)m; (void)it; (void)k; return FALSE; }
static void f_value(GtkTreeModel *m, GtkTreeIter *it, gint c, GValue *v) {
    Flat *f = (Flat *)(void *)m; Row *r = &g_array_index(f->a, Row, GPOINTER_TO_INT(it->user_data)); g_value_init(v, f_type(m, c));
    switch (c) {
    case C_ICON: g_value_set_static_string(v, row_icon(r)); break; case C_NAME: g_value_take_string(v, g_filename_display_name(strrchr(r->path, '/') + 1)); break; case C_SIZE: if (!r->dir) g_value_take_string(v, g_format_size((guint64)r->size)); break; case C_PATH: g_value_set_static_string(v, r->path); break; case C_BYTES: g_value_set_int64(v, r->size); break; case C_TIME: g_value_set_int64(v, r->time); break; case C_DIR: g_value_set_boolean(v, r->dir); break; case C_TAG: g_value_take_string(v, tag_dots(r->tags)); break;
    case C_DATE: { GDateTime *t = g_date_time_new_from_unix_local(r->time); if (t) { g_value_take_string(v, g_date_time_format(t, "%d.%m.%Y %H:%M")); g_date_time_unref(t); } break; }
    case C_WHERE: { char *d = g_path_get_dirname(r->path); const char *h = g_get_home_dir(); size_t l = strlen(h); char *q = !strncmp(d, h, l) ? g_strconcat("~", d + l, NULL) : g_strdup(d); g_value_take_string(v, g_filename_display_name(q)); g_free(q); g_free(d); break; } }
}
static void flat_model(GtkTreeModelIface *i) { i->get_flags = f_flags; i->get_n_columns = f_ncol; i->get_column_type = f_type; i->get_iter = f_iter; i->get_path = f_path; i->get_value = f_value; i->iter_next = f_next; i->iter_children = f_kids; i->iter_has_child = f_has; i->iter_n_children = f_count; i->iter_nth_child = f_nth; i->iter_parent = f_up; }
static void flat_init(Flat *f) { f->a = g_array_new(FALSE, FALSE, sizeof(Row)); f->by = C_NAME; f->stamp = 7; }
static void flat_class_init(FlatClass *c) { (void)c; }
G_DEFINE_TYPE_WITH_CODE(Flat, flat, G_TYPE_OBJECT, G_IMPLEMENT_INTERFACE(GTK_TYPE_TREE_MODEL, flat_model))
static int flat_cmp(gconstpointer a, gconstpointer b, gpointer u) { const Row *x = a, *y = b; const Flat *f = u; if (x->dir != y->dir) return x->dir ? -1 : 1; int s = 0; if (f->by == C_BYTES) s = x->size < y->size ? -1 : x->size > y->size; else if (f->by == C_TIME) s = x->time < y->time ? -1 : x->time > y->time; if (!s) { s = strcmp(x->key ? x->key : "", y->key ? y->key : ""); if (!s) s = strcmp(x->path, y->path); if (f->by != C_NAME) return s; } return f->down ? -s : s; }
static void flat_sort(Flat *f) { g_array_sort_with_data(f->a, flat_cmp, f); f->stamp++; }
static void flat_clear(Flat *f) { for (guint i = 0; i < f->a->len; i++) row_free(&g_array_index(f->a, Row, i)); g_array_set_size(f->a, 0); f->stamp++; }
