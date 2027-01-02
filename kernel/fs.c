/* Files: one tree in memory. The contents of the system image come from the disc page by page when they are needed
   (disk.c); only pages that are written get their own copy. */
#include "k.h"
Node *root; static Dent *dhash[16384]; static u64 next_ino = 2;
static Ts wall(void) { return ns_ts(boot_real + now_ns()); }
Node *node_new(u32 mode) { Node *n = kzalloc(sizeof *n); n->ref = 1; n->mode = mode; n->nlink = 1; n->ino = next_ino++; n->at = n->mt = n->ct = wall(); li(&n->kids); wq_init(&n->wq); if ((mode & S_FMT) == S_DIR) n->nlink = 2; return n; }
static void drop_pages(Node *n) { for (u64 i = 0; i < n->npages; i++) if (n->pages[i]) pput(n->pages[i]); kfree(n->pages); n->pages = NULL; n->npages = 0; }
void unix_node_gone(Node *);
void node_put(Node *n) { if (--n->ref > 0) return; if (n->save || n->base) { n->ref = 1; sv_free(n); n->ref = 0; } if (n->under) { Node *u = n->under; n->under = NULL; node_put(u); } if (n->ref < 0) panic("file %lu freed twice", n->ino); drop_pages(n); if ((n->mode & S_FMT) == S_FIFO || (n->mode & S_FMT) == S_SOCK) unix_node_gone(n); kfree(n->link); wq_free(&n->wq); kfree(n); }
static u32 dh(Node *d, u32 h) { return (h ^ (u32)(d->ino * 2654435761u)) & 16383; }
static Dent *dent(Node *d, const char *s, size_t n) { u32 h = hash_str(s, n); for (Dent *e = dhash[dh(d, h)]; e; e = e->hnext) if (e->dir == d && e->h == h && !strncmp(e->name, s, n) && !e->name[n]) return e; return NULL; }
Node *dir_find(Node *d, const char *s, size_t n) { Dent *e = dent(d, s, n); if (e) { if (!e->n) return NULL; if (e->n->under) shade_fresh(e->n); return node_get(e->n); } if (d->under) return shade_find(d, s, n); return d->lookup ? d->lookup(d, s, n) : NULL; }
static Dent *dent_new(Node *d, const char *s, Node *n) { size_t l = strlen(s); Dent *e = kmalloc(sizeof *e + l + 1); memcpy(e->name, s, l + 1); e->h = hash_str(s, l); e->dir = d; e->n = n ? node_get(n) : NULL; e->through = false; u32 b = dh(d, e->h); e->hnext = dhash[b]; dhash[b] = e; laddt(&d->kids, &e->sib); return e; }
/* for ghost layers: no times change, and a real node keeps its real place */
void dent_quiet(Node *d, const char *s, Node *n, bool through) { Dent *e = dent_new(d, s, n); e->through = through; if (through) return; if ((n->mode & S_FMT) == S_DIR) { n->parent = d; d->nlink++; } n->dent = e; }
void dent_drop(Dent *e) { u32 b = dh(e->dir, e->h); for (Dent **p = &dhash[b]; *p; p = &(*p)->hnext) if (*p == e) { *p = e->hnext; break; } ldel(&e->sib); if (e->n) { if (!e->through) { if ((e->n->mode & S_FMT) == S_DIR) e->n->parent = NULL; if (e->n->dent == e) e->n->dent = NULL; } node_put(e->n); } kfree(e); }
/* One of several names of a file is gone: another becomes the one it is known by. */
void dent_again(Node *n) { for (u32 b = 0; b < NEL(dhash); b++) for (Dent *e = dhash[b]; e; e = e->hnext) if (e->n == n && !e->through) { n->dent = e; return; } }
i64 dir_add(Node *d, const char *s, Node *n) {
    size_t l = strlen(s); if (l > 255) return -ENAMETOOLONG; Dent *was = dent(d, s, l); if (was && was->n) return -EEXIST; if (was) dent_drop(was);
    Dent *e = dent_new(d, s, n);
    if ((n->mode & S_FMT) == S_DIR) { n->parent = d; n->dent = e; d->nlink++; } else if (!n->dent) n->dent = e;
    d->mt = d->ct = wall(); d->size += 32; return 0;
}
void inotify_kick(Node *dir, u32 mask, const char *name);
void dir_del(Dent *e) {
    Node *d = e->dir; char nm[256]; memcpy(nm, e->name, strlen(e->name) + 1); if (!e->through && (e->n->mode & S_FMT) == S_DIR) d->nlink--; d->mt = d->ct = wall(); d->size -= 32; dent_drop(e);
    if (d->under) { Node *low = dir_find(d->under, nm, strlen(nm)); if (low) { node_put(low); dent_new(d, nm, NULL); } }        /* the one below must not show again */
}

/* ---- bytes ---- */
static bool fits(Node *n, u64 np) { if (np <= n->npages) return true; if (np > 1ul << 26) return false; u64 c = MIN(MAX(np, n->npages * 2), 1ul << 26); u64 *p = kmalloc_try(c * 8); if (!p) return false; if (n->pages) memcpy(p, n->pages, n->npages * 8); memset(p + n->npages, 0, (c - n->npages) * 8); kfree(n->pages); n->pages = p; n->npages = c; return true; }
/* Page idx still comes from the image: its number there is base + idx. */
bool node_img(Node *n, u64 i) { if (n->under && !(i < n->npages && n->pages[i]) && !(i * PG < n->usz && node_img(n->under, i))) return false; return n->base && i * PG < n->basesz && !(i < n->npages && n->pages[i]); }
/* The frame that holds page idx: its own copy, or the page of the image. write: make a copy that may change. */
u64 node_page(Node *n, u64 i, bool w) {
    if (i < n->npages && n->pages[i]) return n->pages[i];
    if (n->under) { /* a page of a ghost layer: seen from below until it is written */
        u64 low = i * PG < n->usz ? node_page(n->under, i, false) : 0; if (!w) return low; if (!fits(n, i + 1)) return 0; u64 p; if (low) { p = palloc(); u64 k = MIN(PG, n->usz - i * PG); memcpy(P2V(p), P2V(low), k); if (k < PG) memset((u8 *)P2V(p) + k, 0, PG - k); } else p = pallocz(); n->own = true; return n->pages[i] = owned(p);
    }
    bool b = n->base && i * PG < n->basesz; if (w && !fits(n, i + 1)) return 0;
    u64 bp = b ? img_page(n->base + i, n->base, n->base + UP(n->basesz, PG) / PG) : 0; if (!w) return bp;
    u64 p; if (b) { p = palloc(); u64 k = MIN(PG, n->basesz - i * PG); memcpy(P2V(p), P2V(bp), k); if (k < PG) memset((u8 *)P2V(p) + k, 0, PG - k); } else p = pallocz();
    return n->pages[i] = owned(p);
}
i64 node_read(Node *n, void *to, size_t len, u64 off, bool user) {
    if (off >= n->size) return 0;
    len = MIN(len, n->size - off); size_t done = 0;
    while (done < len) { u64 i = (off + done) / PG, o = (off + done) % PG; static const u8 zero[PG];
        if (unlikely(mem_free < 4096)) mem_want(4096);
        if (!(i & 15) || !done) breathe();
        if (node_img(n, i) && !img_has(n->base + i)) { img_fetch(n->base + i, n->base, n->base + UP(n->basesz, PG) / PG); if (off + done >= n->size) break; }
        u64 p = node_page(n, i, false), k = MIN(PG - o, len - done); const void *s = p ? (u8 *)P2V(p) + o : zero; int bad = 0;
        if (p) pref(p);                                                        /* held: copying may need memory, and then pages are dropped */
        if (user) bad = copy_out((u8 *)to + done, s, k); else memcpy((u8 *)to + done, s, k);
        if (p) pput(p);
        if (bad) return done ? (i64)done : -EFAULT;
        done += k; }
    return (i64)done;
}
i64 node_write(Node *n, const void *from, size_t len, u64 off, bool user) {
    size_t done = 0; n->own = true; if (n->seals & 8) return -EPERM;
    while (done < len) { if (!(done & 0xffff)) breathe(); if (mem_free < mem_spare() + 2048) mem_want(mem_spare() + 2048); if (mem_free < (cur && cur->p->euid ? mem_spare() : 4096)) return done ? (i64)done : -ENOSPC; u64 i = (off + done) / PG, o = (off + done) % PG, k = MIN(PG - o, len - done); if (!box_room_file() && !(i < n->npages && n->pages[i])) return done ? (i64)done : -ENOSPC; u64 p = node_page(n, i, true); if (!p) return done ? (i64)done : -EFBIG;
        if (user) { if (copy_in((u8 *)P2V(p) + o, (const u8 *)from + done, k)) return done ? (i64)done : -EFAULT; } else memcpy((u8 *)P2V(p) + o, (const u8 *)from + done, k);
        sv_page(n, i); done += k; if (off + done > n->size) n->size = off + done; }
    n->mt = n->ct = wall(); return (i64)done;
}
i64 node_resize(Node *n, u64 sz) {
    if (sz < n->size && n->seals & 2) return -EPERM;
    if (sz > n->size && n->seals & 4) return -EPERM;
    if (sz >> PG * 0 >> 12 > 1ul << 26) return -EFBIG;
    n->own = true; sv_cut(n, MIN(sz, n->size));
    if (sz < n->size) {
        if (n->under) { if (sz < n->usz) { if (sz % PG) node_page(n, sz / PG, true); n->usz = DOWN(sz, PG); } } else if (sz < n->basesz && sz % PG) node_page(n, sz / PG, true);
        for (u64 i = UP(sz, PG) / PG; i < n->npages; i++) if (n->pages[i]) { pput(n->pages[i]); n->pages[i] = 0; }
        if (sz % PG && sz / PG < n->npages && n->pages[sz / PG]) memset((u8 *)P2V(n->pages[sz / PG]) + sz % PG, 0, PG - sz % PG);
        if (sz < n->basesz) n->basesz = DOWN(sz, PG);
        if (!n->basesz) n->base = 0;
        if (sz % PG && sz / PG < n->npages && n->pages[sz / PG]) sv_page(n, sz / PG);
    }
    n->size = sz; n->mt = n->ct = wall(); return 0;
}

/* ---- names ---- */
char *node_path(Node *n, char *b, size_t max) {
    char *e = b + max - 1; *e = 0; if (n == root || (n->under && n->parent == n)) { *--e = '/'; return e; }
    for (; n != root && !(n->under && n->parent == n); ) { Dent *d = n->dent; if (!d) return NULL; size_t l = strlen(d->name); if ((size_t)(e - b) < l + 1) return NULL; e -= l; memcpy(e, d->name, l); *--e = '/'; n = d->dir; }
    return e;
}
/* 4 read, 2 write, 1 run or go through */
bool may(Node *n, int want) { if (!cur) return true; u32 u = cur->p->euid; if (PRIV(cur->p)) return !(want & 1) || (n->mode & S_FMT) == S_DIR || n->mode & 0111; if (cur->p->box && want & ((n->mode & S_FMT) == S_DIR ? 4 : 6) && !box_path(n)) return false; u32 m = n->mode; m = n->uid == u ? m >> 6 : n->gid == cur->p->egid ? m >> 3 : m; return (m & (u32)want) == (u32)want; }
/* Follows a path. dir/last: also where the last part lives, for making and removing. */
i64 walk(int dfd, const char *path, bool follow, Node **out, Node **dirp, char *last) {
    Node *at; char *buf = NULL; i64 e = 0; int links = 0; if (out) *out = NULL; if (dirp) *dirp = NULL;
    if (*path == '/' || !cur) at = node_get(cur && cur->p->fs ? cur->p->fs->root : root);
    else if (dfd == -100) at = node_get(cur->p->fs->cwd);
    else { File *f = fd_file(dfd); if (!f) return -EBADF; if (!f->n) return -ENOTDIR; at = node_get(f->n); if ((at->mode & S_FMT) != S_DIR && *path) { node_put(at); return -ENOTDIR; } }
    if (!*path) { node_put(at); return -ENOENT; }
    const char *p = path;
    for (;;) {
        while (*p == '/') p++;
        if (!*p) { if (out) *out = node_get(at); if (dirp) { *dirp = node_get(at); if (last) last[0] = 0; } break; }
        if ((at->mode & S_FMT) != S_DIR) { e = -ENOTDIR; break; } if (!may(at, 1)) { e = -EACCES; break; }
        size_t l = 0; while (p[l] && p[l] != '/') l++; if (l > 255) { e = -ENAMETOOLONG; break; } const char *rest = p + l; while (*rest == '/') rest++; bool fin = !*rest, slash = p[l] == '/';
        if (fin && dirp) { *dirp = node_get(at); if (last) { memcpy(last, p, l); last[l] = 0; } }
        Node *n; if (l == 1 && p[0] == '.') n = node_get(at); else if (l == 2 && p[0] == '.' && p[1] == '.') { Node *top = cur && cur->p->fs ? cur->p->fs->root : root; n = at == top || !at->parent ? at : at->parent; if (top->under) n = ghost_up(n, top); node_get(n); } else n = dir_find(at, p, l);
        if (!n) { if (!(fin && dirp && !out)) e = fin && dirp ? 0 : -ENOENT; if (fin && dirp && out) e = 0; break; }
        if ((n->mode & S_FMT) == S_LNK && (!fin || follow || slash)) {
            if (cur && !n->gen && (at->mode & 01002) == 01002 && n->uid != cur->p->euid && n->uid != at->uid) { e = -EACCES; node_put(n); break; }      /* laid out in /tmp by somebody else, to lead us elsewhere */
            char gen[512]; const char *t = n->link; if (n->gen) { i64 k = n->gen(n, gen, 511); if (k < 0) { e = k; node_put(n); break; } gen[k] = 0; t = gen; }
            if (n->lookup) { Node *m = n->lookup(n, "", 0); if (m) { node_put(n); node_put(at); at = m; p = rest; if (fin) { if (dirp && *dirp) { node_put(*dirp); *dirp = NULL; } if (out) *out = node_get(at); break; } continue; } }
            if (++links > 40 || !t) { e = -ELOOP; node_put(n); break; }
            if (fin && dirp && *dirp) { node_put(*dirp); *dirp = NULL; }
            size_t a = strlen(t), b = strlen(rest); char *nb = kmalloc(a + b + 2); memcpy(nb, t, a); nb[a] = '/'; memcpy(nb + a + 1, rest, b + 1); if (!b) nb[a] = 0; node_put(n); kfree(buf); buf = nb; p = nb; if (*p == '/') { node_put(at); at = node_get(cur && cur->p->fs ? cur->p->fs->root : root); } continue;
        }
        if (fin) { if (slash && (n->mode & S_FMT) != S_DIR) { node_put(n); e = -ENOTDIR; break; } if (out) *out = n; else node_put(n); break; }
        node_put(at); at = n; p = rest;
    }
    node_put(at); kfree(buf); if (e && dirp && *dirp) { node_put(*dirp); *dirp = NULL; }
    return e;
}
/* ---- building the first tree ---- */
Node *mkpath(const char *path, u32 mode) { /* makes missing folders on the way */
    Node *at = root; const char *p = path; for (;;) { while (*p == '/') p++; size_t l = 0; while (p[l] && p[l] != '/') l++; if (!l) return at; bool fin = !p[l]; char nm[256]; memcpy(nm, p, l); nm[l] = 0; Node *n = dir_find(at, nm, l); if (n) node_put(n); else { n = node_new(fin ? mode : S_DIR | 0755); dir_add(at, nm, n); node_put(n); } at = n; p += l; }
}
Node *mkdev(const char *path, u32 mode, u32 rdev, const Ops *o) { Node *n = mkpath(path, mode); n->mode = mode; n->rdev = rdev; n->ops = o; return n; }
Node *mkgen(const char *path, i64 (*g)(Node *, char *, size_t)) { Node *n = mkpath(path, S_REG | 0444); n->gen = g; return n; }
Node *mktext(const char *path, const char *t) { Node *n = mkpath(path, S_REG | 0644); node_resize(n, 0); node_write(n, t, strlen(t), 0, false); return n; }
/* Image: "KROXIMG2", count, 0, size of all, a number that tells images apart; then records { parent, mode, uid, gid, mtime, size,
   data offset, name offset }, names, and the data on page borders. GRUB loads the whole image, or only the part before the data. */
typedef struct { u32 parent, mode, uid, gid; u64 mtime, size, data; u32 name, hard; u64 pad; } Rec;
void fs_init(const u8 *img, u64 len) {
    root = node_new(S_DIR | 0755); root->parent = root; if (!img || len < 32 || memcmp(img, "KROXIMG2", 8)) { kprintf("No system image was given.\n"); return; }
    u32 n = *(u32 *)(img + 8); const Rec *r = (const Rec *)(img + 32); u64 total = *(const u64 *)(img + 16); img_init(img, len, total); Node **t = kmalloc((size_t)n * 8); t[0] = root;
    for (u32 i = 1; i < n; i++) {
        if (r[i].hard) { t[i] = t[r[i].hard]; dir_add(t[r[i].parent], (const char *)img + r[i].name, t[i]); t[i]->nlink++; continue; }
        Node *x = t[i] = node_new(r[i].mode); x->uid = r[i].uid; x->gid = r[i].gid; x->mt = x->ct = x->at = (Ts){ (i64)r[i].mtime, 0 };
        if ((x->mode & S_FMT) == S_REG) { x->size = x->basesz = r[i].size; x->base = r[i].size ? r[i].data / PG : 0; } else if ((x->mode & S_FMT) == S_LNK) { x->link = kmalloc(r[i].size + 1); memcpy(x->link, img + r[i].data, r[i].size); x->link[r[i].size] = 0; x->size = r[i].size; }
        dir_add(t[r[i].parent], (const char *)img + r[i].name, x); node_put(x);
    }
    kfree(t); kprintf("System image: %u files, %lu MB, %s\n", n, total >> 20, img_in_ram() ? "in memory" : "read when needed"); if (!img_in_ram()) pmm_give(V2P(img), len);
}

/* An update: a second image, small and whole in memory. What is in it takes the place of what the first one has. */
void fs_over(const u8 *img, u64 len) {
    if (len < 32 || memcmp(img, "KROXIMG2", 8) || *(const u64 *)(img + 16) > len) return;
    u32 n = *(const u32 *)(img + 8), files = 0; const Rec *r = (const Rec *)(img + 32); Node **t = kzalloc((size_t)n * 8); t[0] = node_get(root);
    for (u32 i = 1; i < n; i++) {
        const char *nm = (const char *)img + r[i].name; Node *d = t[r[i].parent], *old; if (!d || r[i].hard) continue;
        old = dir_find(d, nm, strlen(nm)); if (old && (r[i].mode & S_FMT) == S_DIR && (old->mode & S_FMT) == S_DIR) { t[i] = old; continue; }
        if (old) { node_put(old); EACH(k, &d->kids) { Dent *e = OF(k, Dent, sib); if (!strcmp(e->name, nm)) { dir_del(e); break; } } }
        Node *x = t[i] = node_new(r[i].mode); x->uid = r[i].uid; x->gid = r[i].gid;
        if ((x->mode & S_FMT) == S_REG) { if (r[i].size) node_write(x, img + r[i].data, r[i].size, 0, false); files++; } else if ((x->mode & S_FMT) == S_LNK) { x->link = kmalloc(r[i].size + 1); memcpy(x->link, img + r[i].data, r[i].size); x->link[r[i].size] = 0; x->size = r[i].size; }
        x->mt = x->ct = x->at = (Ts){ (i64)r[i].mtime, 0 }; dir_add(d, nm, x);
    }
    for (u32 i = 0; i < n; i++) if (t[i]) node_put(t[i]);
    kfree(t); kprintf("Update: %u files\n", files); pmm_give(V2P(img), len);
}

/* ---- open files ---- */
File *file_new(const Ops *o, void *priv, u32 fl) { File *f = kzalloc(sizeof *f); f->ref = 1; f->ops = o; f->priv = priv; f->flags = fl; return f; }
void epoll_forget(File *); void flock_drop(File *);
void file_put(File *f) { if (--f->ref) return; epoll_forget(f); flock_drop(f); if (f->ops && f->ops->close) f->ops->close(f); if (f->n) node_put(f->n); kfree(f->text); kfree(f->path); kfree(f); }
File *fd_file(int fd) { Fdt *t = cur->p->fd; return fd >= 0 && fd < t->n ? t->f[fd] : NULL; }
int fd_add(File *f, bool ce, int min) {
    Fdt *t = cur->p->fd; if ((u64)min >= cur->p->rl[7][0]) return -EINVAL; int i = MAX(min, t->low); while (i < t->n && t->f[i]) i++; if (min <= t->low) t->low = i; if ((u64)i >= cur->p->rl[7][0]) return -EMFILE;
    if (i >= t->n) { int n = MAX(i + 1, MAX(16, t->n * 2)); File **a = kmalloc_try((size_t)n * 8); u8 *c = kmalloc_try((size_t)n); if (!a || !c) { kfree(a); kfree(c); return -ENOMEM; } memset(a, 0, (size_t)n * 8); memset(c, 0, (size_t)n); if (t->f) { memcpy(a, t->f, (size_t)t->n * 8); memcpy(c, t->cloexec, (size_t)t->n); kfree(t->f); kfree(t->cloexec); } t->f = a; t->cloexec = c; t->n = n; }
    t->f[i] = f; t->cloexec[i] = ce; return i;
}
void posix_unlock(Node *, Proc *);
i64 fd_close(int fd) { File *f = fd_file(fd); if (!f) return -EBADF; cur->p->fd->f[fd] = NULL; cur->p->fd->low = MIN(cur->p->fd->low, fd); if (f->n && f->n->locks) posix_unlock(f->n, cur->p); file_put(f); return 0; }
Fdt *fdt_copy(Fdt *o) { Fdt *t = kmalloc(sizeof *t); int n = o->n; while (n && !o->f[n - 1]) n--; t->ref = 1; t->low = 0; t->n = MAX(n, 16); t->f = kzalloc((size_t)t->n * 8); t->cloexec = kzalloc((size_t)t->n); for (int i = 0; i < n; i++) if (o->f[i]) { t->f[i] = file_get(o->f[i]); t->cloexec[i] = o->cloexec[i]; } return t; }
void fdt_put(Fdt *t) { if (--t->ref) return; for (int i = 0; i < t->n; i++) if (t->f[i]) { File *f = t->f[i]; t->f[i] = NULL; if (f->n && f->n->locks) posix_unlock(f->n, cur->p); file_put(f); } kfree(t->f); kfree(t->cloexec); kfree(t); }
i64 fifo_open(File *);
i64 file_open(int dfd, const char *path, u32 fl, u32 mode, File **out) {
    Node *n = NULL, *d = NULL; char last[256]; bool fresh = false, cre = fl & O_CREAT, tmp = (fl & O_TMPFILE) == O_TMPFILE; if (tmp && (cre || !(fl & O_ACC))) return -EINVAL; i64 e = walk(dfd, path, !(fl & O_NOFOLLOW) && !(cre && fl & O_EXCL), &n, cre ? &d : NULL, last); if (e) return e;
    if (tmp) { if (!n) return -ENOENT; if ((n->mode & S_FMT) != S_DIR || n->dyn || n->lookup || !may(n, 3)) { e = (n->mode & S_FMT) != S_DIR ? -ENOTDIR : -EACCES; node_put(n); return e; } node_put(n); n = node_new(S_REG | (mode & 07777)); n->nlink = 0; if (cur) { n->uid = cur->p->euid; n->gid = cur->p->egid; } fresh = true; }
    else if (cre) {
        if (n && fl & O_EXCL) { node_put(n); if (d) node_put(d); return -EEXIST; }
        if (!n) { if (!d) return -ENOENT; if (d->lookup || d->dyn || !may(d, 3)) { node_put(d); return -EACCES; } if (path[strlen(path) - 1] == '/') { node_put(d); return -EISDIR; } fresh = true; n = node_new(S_REG | (mode & 07777 & ~(cur ? cur->p->fs->umask : 0))); if (cur) { n->uid = cur->p->euid; n->gid = cur->p->egid; } e = dir_add(d, last, n); if (e) { node_put(n); node_put(d); return e; } sv_new(n); inotify_kick(d, 0x100, last); }
        if (d) node_put(d);
    }
    if (!n) return -ENOENT;
    if (fl & O_PATH) fl &= O_PATH | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC;      /* only a place, good for nothing that needs a permission */
    u32 t = n->mode & S_FMT; if (t == S_LNK && !(fl & O_PATH)) { node_put(n); return -ELOOP; }
    if (fl & O_DIRECTORY && t != S_DIR && (fl & O_TMPFILE) != O_TMPFILE) { node_put(n); return -ENOTDIR; }
    if (t == S_DIR && (fl & O_ACC || (cre && !(fl & O_PATH)))) { node_put(n); return -EISDIR; }
    if (!fresh && !(fl & O_PATH) && !may(n, ((fl & O_ACC) != O_WRONLY ? 4 : 0) | (fl & O_ACC || fl & O_TRUNC ? 2 : 0))) { node_put(n); return -EACCES; }
    if (t == S_SOCK && !(fl & O_PATH)) { node_put(n); return -ENXIO; }
    if (fl & O_TRUNC && t == S_REG && !n->gen && fl & O_ACC) node_resize(n, 0);
    File *f = file_new(n->ops, n->priv, fl & ~(u32)(O_CREAT | O_EXCL | O_NOCTTY | O_TRUNC | O_CLOEXEC)); f->n = n; if (fl & O_PATH) f->ops = NULL; else if (t == S_FIFO) { e = fifo_open(f); if (e) { file_put(f); return e; } } else if (n->ops && n->ops->open) { e = n->ops->open(f); if (e) { f->ops = NULL; file_put(f); return e; } }
    *out = f; return 0;
}
