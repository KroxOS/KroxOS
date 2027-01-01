/* What people do in /home lasts, also here: a log of changes in the space that KroxOS keeps for us on its virtual disk (save.h).
   Everything works on the tree in memory first. What changes a name is noted at once, in order; a changed file goes on a list, and
   its pages are written when the list is saved: two seconds later, or when a program asks for it (fsync). krox-store reads all
   of it back at the start, and on Linux it takes it over into the files there. */
#include "k.h"
#include "save.h"
typedef struct Save { List l; Node *n; u8 *bits; u64 nb; u32 *blk, *sum; u64 nk; u64 cut; bool listed, data, mapped, inmaps; /* on the list dirty; its contents too; a program has it in its memory; on the list maps */ } Save;
static bool on, busy, held, full; static List dirty, maps; static u32 ndirty; static Wq wq, day; static SaveHead hd; static SaveJoin at; static u8 *used, *pin; static u32 hint, nused;
static u8 *rb; static size_t rn, rcap; static u32 *gone; static u32 ngone, cgone;
bool sv_on(void) { return on; }

/* ---- which files ---- */
/* The path of a real file; NULL for one without a name, or in a ghost. */
static char *path_of(Node *n, char *b, size_t max) { char *e = b + max - 1; *e = 0; for (; n != root; n = n->dent->dir) { if (n->under || !n->dent) return NULL; size_t l = strlen(n->dent->name); if ((size_t)(e - b) < l + 1) return NULL; e -= l; memcpy(e, n->dent->name, l); *--e = '/'; } return e; }
/* /home and all in it, but not what programs only keep to be quicker next time. */
static bool keeps(const char *p) { if (!p || strncmp(p, "/home/", 6)) return false; const char *u = strchr(p + 6, '/'); return !u || strncmp(u, "/.cache", 7) || (u[7] && u[7] != '/'); }
static bool kind(Node *n) { u32 t = n->mode & S_FMT; return (t == S_REG || t == S_DIR || t == S_LNK) && !n->dyn && !n->ops && !n->gen; }
static char *join(Node *d, const char *nm, char *b, size_t max) { char *p = path_of(d, b, max - 260); if (!p) return NULL; size_t l = strlen(p), k = strlen(nm); memmove(b, p, l); b[l] = '/'; memcpy(b + l + 1, nm, k + 1); return b; }

/* ---- the log in memory ---- */
static void put(const void *v, size_t n) { if (rn + n > rcap) { rcap = MAX(rcap * 2, MAX(rn + n, 16384ul)); rb = krealloc(rb, rcap); } if (v) memcpy(rb + rn, v, n); else memset(rb + rn, 0, n); rn += n; }
static size_t rec(char op, Node *n, const char *p, const char *q) {
    size_t a = rn, l = strlen(p) + 1, m = q ? strlen(q) + 1 : 0; SaveRec r = { .op = (u8)op, .plen = (u16)(l + m) }; if (n) { r.mode = n->mode; r.uid = n->uid; r.gid = n->gid; r.mt = n->mt.s; r.ns = (u32)n->mt.ns; r.size = n->size; }
    put(&r, sizeof r); put(p, l); if (m) put(q, m); put(NULL, UP(rn, 4) - rn); ((SaveRec *)(rb + a))->len = (u32)(rn - a); return a;
}
static void lists(Save *s) { if (s->inmaps) { s->inmaps = false; s->listed = true; ldel(&s->l); laddt(&dirty, &s->l); ndirty++; return; } if (s->listed) return; s->listed = true; node_get(s->n); laddt(&dirty, &s->l); if (!ndirty++) wq_wake(&day); }
static void leave(u32 b);
static void whole(Node *n);
static Save *save_of(Node *n) { if (!n->save) { Save *s = n->save = kzalloc(sizeof *s); s->n = n; li(&s->l); s->cut = ~0ul; } return n->save; }
void sv_touch(Node *n) { if (on && kind(n)) lists(save_of(n)); }
/* Page i of a file changes. */
void sv_page(Node *n, u64 i) {
    if (!on || (n->mode & S_FMT) != S_REG || n->under) return; if (!n->save && img_sys(n->base)) { save_of(n); whole(n); } Save *s = save_of(n);
    if (i >= s->nb) { u64 c = MAX(UP(i + 1, 64), s->nb * 2); u8 *b = kzalloc(c / 8); if (s->bits) memcpy(b, s->bits, s->nb / 8); kfree(s->bits); s->bits = b; s->nb = c; }
    s->bits[i / 8] |= (u8)(1 << i % 8); s->data = true; lists(s);
}
void sv_cut(Node *n, u64 size) { if (!on || (n->mode & S_FMT) != S_REG || n->under) return; Save *s = save_of(n); s->cut = MIN(s->cut, size); s->data = true; for (u64 i = UP(size, PG) / PG; i < s->nb; i++) s->bits[i / 8] &= (u8)~(1 << i % 8); for (u64 i = UP(size, PG) / PG; i < s->nk; i++) if (s->blk[i]) { leave(s->blk[i]); s->blk[i] = 0; } lists(s); }
/* A program may write to the file through its memory, which nobody sees: such files are compared now and then. */
void sv_mapped(Node *n) { if (!on || n->under) return; Save *s = save_of(n); s->mapped = true; s->data = true; lists(s); }
static void whole(Node *n) { if ((n->mode & S_FMT) != S_REG) return; Save *s = save_of(n); s->cut = 0; s->data = true; for (u64 i = 0; i < UP(n->size, PG) / PG; i++) if (node_page(n, i, true)) sv_page(n, i); lists(s); }
/* A new name for something that was not kept before: all of it. */
static void tree(Node *n, const char *p) {
    if (!kind(n) || !keeps(p)) return; u32 t = n->mode & S_FMT; rec(t == S_DIR ? 'M' : t == S_LNK ? 'S' : 'C', n, p, t == S_LNK ? n->link : NULL); if (t == S_REG) { whole(n); return; }
    if (t == S_DIR) { char *b = kmalloc(4096); EACH(i, &n->kids) { Dent *e = OF(i, Dent, sib); if (e->n && strlen(p) + strlen(e->name) + 2 < 4096) { snprintf(b, 4096, "%s/%s", p, e->name); tree(e->n, b); } } kfree(b); }
}
void sv_new(Node *n) { if (!on || !kind(n)) return; char *b = kmalloc(4096), *p = path_of(n, b, 4096); if (keeps(p)) { tree(n, p); wq_wake(&day); if ((n->mode & S_FMT) == S_REG) save_of(n)->cut = ~0ul; } kfree(b); }
void sv_link(Node *n, Node *d, const char *nm) { if (!on || !kind(n)) return; char *b = kmalloc(8192), *p = path_of(n, b, 4096), *q = join(d, nm, b + 4096, 4096); if (keeps(q)) { if (keeps(p) && strcmp(p, q)) rec('L', n, p, q); else tree(n, q); wq_wake(&day); } kfree(b); }
void sv_gone(Node *d, const char *nm) { if (!on) return; char *b = kmalloc(4096), *p = join(d, nm, b, 4096); if (keeps(p)) { rec('U', NULL, p, NULL); wq_wake(&day); } kfree(b); }
void sv_moved(Node *n, Node *d, const char *was, Node *q, const char *now) {
    if (!on || !kind(n)) return; char *b = kmalloc(8192), *x = join(d, was, b, 4096), *y = join(q, now, b + 4096, 4096); bool a = keeps(x), c = keeps(y);
    if (a && c) rec('R', n, x, y); else if (a) rec('U', NULL, x, NULL); else if (c) tree(n, y); if (a || c) wq_wake(&day); kfree(b);
}

/* ---- the space ---- */
static u64 phys(u32 b) { for (u32 i = 0; i < NEL(hd.ext) && hd.ext[i].len; i++) { if (b < hd.ext[i].len) return part_lo + hd.ext[i].at + b; b -= hd.ext[i].len; } return 0; }
static u32 mine(u64 page) { u32 b = 0; if (page < part_lo) return 0; page -= part_lo; for (u32 i = 0; i < NEL(hd.ext) && hd.ext[i].len; i++) { if (page >= hd.ext[i].at && page < hd.ext[i].at + (u64)hd.ext[i].len) return b + (u32)(page - hd.ext[i].at); b += hd.ext[i].len; } return 0; }
static u32 block(void) { u32 lo = 1 + 2 * hd.half; for (u32 k = lo; k < hd.blocks; k++, hint++) { if (hint < lo || hint >= hd.blocks) hint = lo; if (!(hint & 7) && used[hint / 8] == 255 && hint + 8 <= hd.blocks) { hint += 7; k += 7; continue; } if (!(used[hint / 8] >> hint % 8 & 1)) { used[hint / 8] |= (u8)(1 << hint % 8); nused++; return hint++; } } return 0; }
static void leave(u32 b) { if (b <= 2 * hd.half) return; if (ngone == cgone) { cgone = MAX(cgone * 2, 1024u); gone = krealloc(gone, cgone * 4ul); } gone[ngone++] = b; }      /* free once the log no longer needs it: after the next batch */
static void unuse(u32 b) { if (b > 2 * hd.half && !(pin[b / 8] >> b % 8 & 1) && used[b / 8] >> b % 8 & 1) { used[b / 8] &= (u8)~(1 << b % 8); nused--; } }
static u32 was_at(Save *s, u64 i) { if (i < s->nk && s->blk[i]) return s->blk[i]; Node *n = s->n; return n->base && i * PG < UP(n->basesz, PG) ? mine(img_where(n->base + i)) : 0; }
void sv_free(Node *n) {
    Save *s = n->save; if (on && !n->under && n->base) for (u64 i = 0; i < UP(n->basesz, PG) / PG; i++) { u32 b = img_where(n->base + i); if (!b) { if (i % 4096 == 0 && !img_where(n->base)) break; continue; } b = mine(b); if (b) leave(b); }
    if (!s) return; n->save = NULL; if (on) for (u64 i = 0; i < s->nk; i++) if (s->blk[i]) leave(s->blk[i]); kfree(s->bits); kfree(s->blk); kfree(s->sum); kfree(s);
}

/* ---- saving ---- */
static u32 sum(const u64 *p) { u64 h = 0x9e3779b97f4a7c15ul; for (int i = 0; i < 512; i++) h = (h ^ p[i]) * 0xff51afd7ed558ccdul, h ^= h >> 32; return (u32)h | 1; }
static void compare(void) { /* files that programs hold in their memory */
    EACH(i, &maps) { Save *s = OF(i, Save, l); Node *n = s->n; bool any = false; if (!s->sum) s->sum = kzalloc((n->npages + 1) * 4);
        u64 m = ksize(s->sum) / 4; if (m < n->npages) { u32 *t = kzalloc(n->npages * 4); memcpy(t, s->sum, m * 4); kfree(s->sum); s->sum = t; }
        for (u64 k = 0; k < n->npages && k * PG < n->size; k++) if (n->pages[k]) { u32 h = sum(P2V(n->pages[k])); if (h != s->sum[k]) { s->sum[k] = h; sv_page(n, k); any = true; } }
        if (!any && n->ref <= 2) { s->mapped = s->inmaps = false; ldel(&s->l); node_put(n); } }      /* no program has it any more */
}
static int out(u32 b, u64 *pg, u32 n) { while (n) { u32 k = 1; while (k < n && k < 16 && phys(b + k) == phys(b) + k) k++; int e = disk_raw(1, phys(b), pg, k); if (e) return e; b += k; pg += k; n -= k; } return 0; }
/* One batch. 1: there is more, 0: all is saved, or an error. */
enum { MOST = 8192 };
static i64 batch(bool all) {
    if (all && !lempty(&maps)) compare(); if (!rn && lempty(&dirty)) return 0;
    u64 room = at.tail + 64 < hd.half ? (hd.half - at.tail - 64) * PG : 0; if (rn > room) { full = true; return -ENOSPC; }      /* nothing is taken off the lists that the log has no room for */
    char *b = kmalloc(4096); u64 *pg = kmalloc(MOST * 8); u32 *to = kmalloc(MOST * 4), np = 0; Node **own = kmalloc(MOST * 8); u32 no = 0; bool more = false; i64 e = 0;
    while (!lempty(&dirty)) {
        Save *s = OF(dirty.n, Save, l); Node *n = s->n; if (no == MOST || np + 1024 > MOST || rn > room) { more = no || np; break; } char *p = path_of(n, b, 4096);
        if (!keeps(p) || !kind(n)) { ldel(&s->l); s->listed = false; ndirty--; s->data = false; s->mapped = false; own[no++] = n; continue; }
        if (!s->data) { rec('A', n, p, NULL); ldel(&s->l); s->listed = false; ndirty--; if (s->mapped) { s->inmaps = true; laddt(&maps, &s->l); } else own[no++] = n; continue; }
        size_t a = rec('W', n, p, NULL); ((SaveRec *)(rb + a))->cut = s->cut; u64 np_ = UP(n->size, PG) / PG, i = 0; SaveRun r = { 0 }; bool part = false;
        if (s->nk < MIN(np_, s->nb)) { u32 *k = kzalloc(MIN(np_, s->nb) * 4); if (s->blk) memcpy(k, s->blk, s->nk * 4); kfree(s->blk); s->blk = k; s->nk = MIN(np_, s->nb); }
        for (; i < s->nb && i < np_; i++) {
            if (!(i & 63) && !*(u64 *)(s->bits + i / 8)) { i += 63; continue; } if (!(s->bits[i / 8] >> i % 8 & 1)) continue; if (np == MOST) { part = true; break; }
            u64 f = i < n->npages ? n->pages[i] : 0; if (!f) { s->bits[i / 8] &= (u8)~(1 << i % 8); continue; } u32 x = block(); if (!x) { full = part = true; e = -ENOSPC; break; } u32 old = was_at(s, i); if (old) { leave(old); if (!(i < s->nk && s->blk[i])) img_place(n->base + i, 0); }
            s->bits[i / 8] &= (u8)~(1 << i % 8); s->blk[i] = x; pref(f); pg[np] = f; to[np++] = x; if (r.n && r.idx + r.n == i && r.blk + r.n == x) r.n++; else { if (r.n) put(&r, sizeof r); r = (SaveRun){ (u32)i, 1, x }; }
        }
        if (r.n) put(&r, sizeof r); ((SaveRec *)(rb + a))->len = (u32)(rn - a); s->cut = ~0ul; if (part) { more = true; break; }
        ldel(&s->l); ndirty--; s->data = false; s->listed = false; if (s->mapped) { s->inmaps = true; laddt(&maps, &s->l); } else own[no++] = n;
    }
    u8 *r = rb; size_t len = rn; rb = NULL; rn = rcap = 0; u32 nb = (u32)(UP(sizeof(SaveBat) + len, PG) / PG); u32 cut = ngone;
    if (at.tail + nb > hd.half) { full = true; e = -ENOSPC; }
    if (!e || np) for (u32 i = 0; i < np && !(e && e != -ENOSPC);) { u32 k = 1; while (i + k < np && k < 16 && to[i + k] == to[i] + k) k++; i64 x = out(to[i], pg + i, k); if (x) e = x; i += k; }
    for (u32 i = 0; i < np; i++) pput(pg[i]);
    if (at.tail + nb <= hd.half && e != -EIO) {
        u64 *f = kmalloc(nb * 8ul); u32 c = 0; SaveBat h = { SAVE_BAT, 0, hd.gen, at.epoch, at.seq, (u32)len, 0 }; c = save_crc(0, &h, sizeof h); c = save_crc(c, r, len); h.crc = c; size_t o = 0;
        for (u32 i = 0; i < nb; i++) { f[i] = pallocz(); u8 *d = P2V(f[i]); size_t k = i ? 0 : sizeof h; if (!i) memcpy(d, &h, sizeof h); size_t m = MIN(PG - k, len - o); memcpy(d + k, r + o, m); o += m; }
        u32 pos = 1 + at.half * hd.half + at.tail; i64 x = disk_raw(4, 0, NULL, 0); if (!x) x = out(pos, f, nb); if (!x) x = disk_raw(4, 0, NULL, 0); for (u32 i = 0; i < nb; i++) pput(f[i]); kfree(f);
        if (x) e = x; else { at.tail += nb; at.seq++; for (u32 i = 0; i < cut; i++) unuse(gone[i]); memmove(gone, gone + cut, (ngone - cut) * 4ul); ngone -= cut; if (!e) full = false; }
    }
    if (e == -EIO) { on = false; kprintf("The virtual disk does not take what is written to it. Nothing is saved from now on.\n"); }      /* the log stays whole up to the batch before */
    kfree(r); kfree(b); kfree(pg); kfree(to); for (u32 i = 0; i < no; i++) node_put(own[i]); kfree(own); return e ? e : more;
}
i64 sv_sync(bool all) { if (!on) return 0; i64 e; while (busy || held) if (wq_sleep(&wq, 0, true) == -EINTR) return -EINTR; busy = true; while ((e = batch(false)) == 1) {} if (all && !e) while ((e = batch(true)) == 1) {} busy = false;      /* first what is on the list: from it files come to those that are compared */ wq_wake(&wq); return e; }
/* fsync: nothing to do for a file that is not kept, or did not change */
i64 sv_fsync(Node *n) { if (!on || !n || (!rn && !(n->save && n->save->listed))) return 0; i64 e = sv_sync(n->save && n->save->mapped); return e == -EINTR ? 0 : e; }

/* ---- /dev/krox-save ---- */
static i64 dev_read(File *f, void *u, size_t len, u64 *pos) { /* the partition as it is, for krox-store */
    (void)f; if (cur->p->euid) return -EPERM; if (!part_n) return -ENODEV; if (*pos & (PG - 1) || len & (PG - 1)) return -EINVAL; size_t done = 0; if (*pos >= part_n * PG) return 0; len = MIN(len, part_n * PG - *pos);
    while (done < len) { u64 pg[16]; u32 n = (u32)MIN((len - done) / PG, 16ul); for (u32 i = 0; i < n; i++) pg[i] = palloc(); int e = disk_raw(0, part_lo + (*pos + done) / PG, pg, n); for (u32 i = 0; i < n; i++) { if (!e && copy_out((u8 *)u + done + i * PG, P2V(pg[i]), PG)) e = -EFAULT; pput(pg[i]); } if (e) return e; done += n * PG; }
    *pos += done; return (i64)done;
}
static i64 dev_write(File *f, const void *u, size_t len, u64 *pos) { /* krox-store, tidying up: only the half that is not in use, only while saving is held */
    (void)f; if (cur->p->euid) return -EPERM; if (!hd.half || (on && !held)) return -EBUSY; u64 lo = (1 + (u64)!at.half * hd.half) * PG; if (*pos & (PG - 1) || len & (PG - 1) || *pos < lo || *pos + len > lo + hd.half * PG) return -EINVAL; size_t done = 0;
    while (done < len) { u64 g = palloc(); int e = copy_in(P2V(g), (const u8 *)u + done, PG); if (!e) e = out((u32)((*pos + done) / PG), &g, 1); pput(g); if (e) return e; done += PG; }
    *pos += done; int e = disk_raw(4, 0, NULL, 0); return e ? e : (i64)done;
}
static bool outsider(void) { return PRIV(cur->p) ? false : cur->p->uid != 1000 || (cur->p->box && cur->p->box->rules); }      /* a program with limits of its own does not turn back the time of the person */
static i64 dev_ioctl(File *f, u32 c, u64 u) {
    (void)f; bool su = !cur->p->euid; if (!su && c != SV_MARK && c != SV_BACK && c != SV_INFO && c != SV_SYNC) return -EPERM;
    switch (c) {
    case SV_MAP: { SaveMap m; if (GET(m, u)) return -EFAULT; File *g = fd_file(m.fd); if (!g || !g->n || (g->n->mode & S_FMT) != S_REG || g->n->under || on) return -EINVAL; Node *n = g->n; if (m.n > 1u << 24 || m.size > m.n * PG) return -EINVAL; node_resize(n, 0); u64 s = img_slots(m.n); if (m.n && !s) return -ENOMEM;
        for (u32 i = 0; i < m.n; i++) { u32 b; if (GET(b, m.blocks + i * 4ul)) return -EFAULT; if (b >= part_n) return -EINVAL; img_place(s + i, b ? (u32)(part_lo + b) : 0); } n->base = s; n->basesz = n->size = m.size; n->own = true; return 0; }
    case SV_JOIN: { SaveJoin j; if (GET(j, u)) return -EFAULT; if (on || !part_n || !disk_ours || j.head >= part_n) return -EINVAL; u64 g = palloc(); int e = disk_raw(0, part_lo + j.head, &g, 1); if (e) { pput(g); return e; } memcpy(&hd, P2V(g), sizeof hd); pput(g); u32 k = hd.crc; hd.crc = 0; bool ok = sizeof hd == PG && !memcmp(hd.magic, SAVE_MAGIC, 8) && save_crc(0, &hd, PG) == k; u64 all = 0; for (u32 i = 0; ok && i < NEL(hd.ext) && hd.ext[i].len; i++) { if ((u64)hd.ext[i].at + hd.ext[i].len > part_n || !hd.ext[i].at) ok = false; all += hd.ext[i].len; }
        if (!ok || all < hd.blocks || hd.blocks < 2 * (u64)hd.half + 65 || hd.ext[0].at != j.head || j.half > 1 || j.tail > hd.half) { hd.half = 0; return -EINVAL; } at = j; u64 bytes = hd.blocks / 8 + 1; used = kmalloc(bytes); pin = kzalloc(bytes); if (copy_in(used, (void *)j.used, bytes)) { hd.half = 0; return -EFAULT; } if (j.marks) memcpy(pin, used, bytes); nused = 0; for (u32 i = 0; i < hd.blocks; i++) nused += used[i / 8] >> i % 8 & 1;
        li(&dirty); li(&maps); wq_init(&wq); wq_init(&day); on = true; return 0; }
    case SV_WAIT: if (!on) return -ENODEV; if (!rn && lempty(&dirty)) { int e = wq_sleep(&day, now_ns() + 5 * SEC, true); if (e == -EINTR) return e; } if (rn || !lempty(&dirty)) { int e = sleep_until(now_ns() + 2 * SEC); if (e) return e; } return sv_sync(true);
    case SV_HOLD: { i64 e = sv_sync(true); if (e && e != -ENOSPC) return e; held = true; return 0; }
    case SV_SWAP: { SaveJoin j; if (!held) return -EINVAL; if (u) { if (GET(j, u)) return -EFAULT; if (j.half > 1 || j.tail > hd.half) return -EINVAL; at.half = j.half; at.tail = j.tail; at.epoch = j.epoch; at.seq = j.seq; full = false; } held = false; wq_wake(&wq); return 0; }
    case SV_MARK: case SV_BACK: { char t[100]; i64 e = str_in(t, (void *)u, sizeof t); if (e < 0) return -EFAULT; t[99] = 0; if (outsider()) return -EPERM; if (!on) return -ENODEV; e = sv_sync(true); if (e) return e; u32 k = at.marks + 1; if (c == SV_BACK && !(t[0] == 'm' || t[0] == 't')) return -EINVAL; size_t a = rec(c == SV_MARK ? 'N' : 'B', NULL, t, NULL); SaveRec *r = (SaveRec *)(rb + a); r->mt = (i64)((boot_real + now_ns()) / SEC); if (c == SV_MARK) r->size = k; e = sv_sync(true); if (e) return e; if (c == SV_MARK) at.marks = k; memcpy(pin, used, hd.blocks / 8 + 1); return c == SV_MARK ? (i64)k : 0; }
    case SV_SYNC: return sv_sync(true);
    case SV_INFO: { SaveInfo i = { on, ndirty, hd.half, at.tail, hd.blocks, nused, at.marks, full, hd.gen, at.epoch, at.seq }; return PUT(u, i); }
    } return -EINVAL;
}
static void dev_close(File *f) { if (held && f->flags & O_ACC && !cur->p->euid) { held = false; wq_wake(&wq); } }
/* Before the machine goes off. */
void sv_end(void) { if (!on) return; for (int i = 0; i < 50 && (busy || held); i++) wq_sleep(&wq, now_ns() + SEC / 10, false); if (busy || held) return; busy = true; while (batch(false) == 1) {} while (batch(true) == 1) {} }
const Ops save_ops = { .close = dev_close, .read = dev_read, .write = dev_write, .ioctl = dev_ioctl };
