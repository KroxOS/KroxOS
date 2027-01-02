/* krox-store: the files of people are the same under both kernels.
     on Krox     load           reads /home from the virtual disk (ext4, with its layers and its journal, all only read), then what Krox saved
                 run            saves every two seconds, and tidies the log when it gets long
                 mark NAME      keeps the state of now; states: those of Linux and of Krox; back m:NUMBER|t:NUMBER: to one, at the next start
     on Linux    make           sets the space for Krox aside (/krox/store on the virtual disk)
                 merge DISK HOME   takes over what was done on Krox. 0 done, 3 nothing there, 10 go back first (number in /run/krox/save.back)
   The format is in kernel/save.h. Taking over can stop anywhere and start again: names are changed one by one in their order, and
   how far it got is written down after each in the same journal; contents come after that and can be written twice. */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <limits.h>
#include <linux/fiemap.h>
#include <linux/fs.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <sys/xattr.h>
#include <time.h>
#include <unistd.h>
#include "../../kernel/save.h"
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; enum { PG = 4096 };
#define UPG(x) (((x) + PG - 1) / PG)
static int dev = -1; static const char *root = "";      /* before /home/...: where home lies; empty on Krox */
static int fail(const char *w) { fprintf(stderr, "krox-store: %s%s%s\n", w, errno ? ": " : "", errno ? strerror(errno) : ""); return 1; }
static void *get(size_t n) { void *p = calloc(1, n ? n : 1); if (!p) { fail("no memory"); exit(1); } return p; }
static bool raw(u64 b, void *to, u32 n) { u8 *p = to; u64 at = b * PG; size_t left = (size_t)n * PG; while (left) { ssize_t k = pread(dev, p, left, (off_t)at); if (k <= 0) { if (k < 0 && errno == EINTR) continue; return false; } p += k; at += (u64)k; left -= (size_t)k; } return true; }

/* ================= ext4, read only ================= */
typedef struct { u32 no, mode, uid, gid, flags, ns; int64_t mt; u64 size; u8 raw[1024]; } Ino;
static struct { u32 ipg, isize, dsize, incompat, journal; bool up; } fs;
/* the journal: blocks whose newest contents lie there */
typedef struct { u64 blk, at; bool esc; } Moved; static Moved *mv; static u32 nmv, cmv; static u32 *mvh; enum { MH = 1 << 20 };      /* at 0: not any more */
static Moved *moved(u64 b, bool add) { if (!mvh) { if (!add) return NULL; mvh = get(MH * 4); } u32 h = (u32)(b * 2654435761u) % MH; for (; mvh[h]; h = (h + 1) % MH) if (mv[mvh[h] - 1].blk == b) return &mv[mvh[h] - 1]; if (!add || nmv >= MH / 2) return NULL; if (nmv == cmv) { cmv = cmv ? cmv * 2 : 1024; mv = realloc(mv, cmv * sizeof *mv); if (!mv) exit(1); } mv[nmv] = (Moved){ b, 0, false }; mvh[h] = ++nmv; return &mv[nmv - 1]; }
static u32 be32(const void *p) { u32 v; memcpy(&v, p, 4); return __builtin_bswap32(v); }
static u32 le32(const void *p) { u32 v; memcpy(&v, p, 4); return v; } static u16 le16(const void *p) { u16 v; memcpy(&v, p, 2); return v; }
enum { NC = 2048 }; static u8 *bc; static u64 btag[NC];
static const u8 *blk(u64 b) { /* a block of the file system itself, through the journal; good until another one needs its place */
    if (!bc) { bc = get((size_t)NC * PG); memset(btag, 255, sizeof btag); } u32 h = (u32)((b * 0x9e3779b97f4a7c15ull) >> 53); u8 *p = bc + (size_t)h * PG; if (btag[h] == b) return p; Moved *m = moved(b, false); u64 from = m && m->at ? m->at : b;
    btag[h] = ~0ull; if (!raw(from, p, 1)) return NULL; if (from != b && m->esc) { u32 x = __builtin_bswap32(0xc03b3998u); memcpy(p, &x, 4); } btag[h] = b; return p;
}
static bool inode(u32 no, Ino *o) {
    memset(o, 0, sizeof *o); if (!no) return false; u32 g = (no - 1) / fs.ipg, i = (no - 1) % fs.ipg; const u8 *d = blk(1 + (u64)g * fs.dsize / PG); if (!d) return false; d += g * fs.dsize % PG; u64 t = le32(d + 8) | (fs.dsize >= 64 ? (u64)le32(d + 40) << 32 : 0);
    const u8 *p = blk(t + (u64)i * fs.isize / PG); if (!p) return false; p += (u64)i * fs.isize % PG; memcpy(o->raw, p, fs.isize); p = o->raw; o->no = no; o->mode = le16(p); o->uid = le16(p + 2) | (u32)le16(p + 120) << 16; o->gid = le16(p + 24) | (u32)le16(p + 122) << 16; o->flags = le32(p + 32); o->size = le32(p + 4) | (u64)le32(p + 108) << 32; o->mt = (int32_t)le32(p + 16);
    if (fs.isize > 128 && le16(p + 128) >= 12) { u32 x = le32(p + 136); o->mt += (int64_t)(x & 3) << 32; o->ns = x >> 2; } return o->mode != 0;
}
/* The blocks of a file, page by page; 0: a hole. */
static bool extents(const u8 *h, u32 *out, u64 n, int deep) {
    if (le16(h) != 0xf30a || deep > 5) return false; u32 k = le16(h + 2), depth = le16(h + 6); if (k > (PG - 12) / 12) return false; u8 own[PG]; memcpy(own, h, 12 + k * 12);
    for (u32 i = 0; i < k; i++) { const u8 *e = own + 12 + i * 12; u32 at = le32(e); if (depth) { const u8 *b = blk(le32(e + 4) | (u64)le16(e + 8) << 32); if (!b || !extents(b, out, n, deep + 1)) return false; } else { u32 len = le16(e + 4); u64 s = le32(e + 8) | (u64)le16(e + 6) << 32; bool empty = len > 32768; if (empty) len -= 32768; for (u32 j = 0; j < len && at + j < n; j++) out[at + j] = empty ? 0 : (u32)(s + j); } } return true;
}
static u32 *blocks(const Ino *i, u64 *n) { *n = UPG(i->size); if (*n > 1u << 24) return NULL; u32 *b = get(*n * 4); if (i->size && (!(i->flags & 0x80000) || !extents(i->raw + 40, b, *n, 0))) { free(b); return NULL; } return b; }
typedef struct { u32 ino; u8 type; char name[256]; } Ent; typedef struct { Ent *e; u32 n, cap; } Dir;
static bool list(const Ino *i, Dir *d) { u64 n; u32 *b = blocks(i, &n); if (!b) return false; for (u64 k = 0; k < n; k++) { if (!b[k]) continue; u8 p[PG]; const u8 *q = blk(b[k]); if (!q) { free(b); return false; } memcpy(p, q, PG); for (u32 o = 0; o + 8 <= PG;) { u32 in = le32(p + o), l = le16(p + o + 4), nl = p[o + 6]; if (l < 8 || o + l > PG || nl + 8 > l) break; if (in && nl && !(nl == 1 && p[o + 8] == '.') && !(nl == 2 && p[o + 8] == '.' && p[o + 9] == '.')) { if (d->n == d->cap) { d->cap = d->cap ? d->cap * 2 : 32; d->e = realloc(d->e, d->cap * sizeof *d->e); if (!d->e) exit(fail("no memory")); } Ent *e = &d->e[d->n++]; e->ino = in; e->type = p[o + 7]; memcpy(e->name, p + o + 8, nl); e->name[nl] = 0; } o += l; } } free(b); return true; }
static u32 find(u32 dir, const char *path) { char p[300]; snprintf(p, sizeof p, "%s", path); char *sv; u32 at = dir; for (char *w = strtok_r(p, "/", &sv); w; w = strtok_r(NULL, "/", &sv)) { Ino i; Dir d = { 0 }; if (!inode(at, &i) || (i.mode & S_IFMT) != S_IFDIR || !list(&i, &d)) return 0; at = 0; for (u32 k = 0; k < d.n; k++) if (!strcmp(d.e[k].name, w)) at = d.e[k].ino; free(d.e); if (!at) return 0; } return at; }
static bool text(u32 dir, const char *path, char *o, size_t m) { *o = 0; Ino i; u32 n = find(dir, path); if (!n || !inode(n, &i) || (i.mode & S_IFMT) != S_IFREG) return false; u64 k; u32 *b = blocks(&i, &k); if (!b) return false; u8 p[PG]; if (k && b[0] && raw(b[0], p, 1)) { size_t l = i.size < m - 1 ? i.size : m - 1; if (l > PG) l = PG; memcpy(o, p, l); o[l] = 0; o[strcspn(o, "\n")] = 0; } free(b); return true; }
static bool opaque(const Ino *i) { /* trusted.overlay.opaque = y */
    for (int t = 0; t < 2; t++) { const u8 *p, *end, *base; if (!t) { if (fs.isize <= 128) continue; u32 o = 128 + le16(i->raw + 128); if (o + 8 > fs.isize || le32(i->raw + o) != 0xea020000) continue; p = base = i->raw + o + 4; end = i->raw + fs.isize; } else { u64 b = le32(i->raw + 104) | (u64)le16(i->raw + 118) << 32; if (!b || !(p = blk(b)) || le32(p) != 0xea020000) continue; base = p; end = p + PG; p += 32; }
        while (p + 16 <= end && le32(p)) { u32 nl = p[0], at = le16(p + 2), len = le32(p + 8); if (p + 16 + nl > end) break; if (p[1] == 4 && nl == 14 && !memcmp(p + 16, "overlay.opaque", 14) && len == 1 && base + at < end && base[at] == 'y') return true; p += 16 + ((nl + 3) & ~3u); } } return false;
}
/* What was written to the journal and not yet to its place: after a machine that was just switched off. */
static bool journal(void) {
    Ino ji; if (!inode(fs.journal, &ji)) return false; u64 n; u32 *b = blocks(&ji, &n); if (!b || n < 10) return false; u8 s[PG], p[PG]; if (!b[0] || !raw(b[0], s, 1) || be32(s) != 0xc03b3998u) return false; u32 maxl = be32(s + 16), first = be32(s + 20), seq = be32(s + 24), pos = be32(s + 28), inc = be32(s + 40); if (!pos) { free(b); return true; } if (maxl > n || first >= maxl || pos >= maxl || inc & ~0x1fu || inc & 8) { free(b); return false; }
    bool v3 = inc & 16, big = inc & 2, ok = true; u32 ts = v3 ? 16 : big ? 12 : 8, steps = 0; Moved *tx = NULL; u32 nt = 0, ct = 0; u64 *rv = NULL; u32 nr = 0, cr = 0;
#define NEXT(x) (++(x) >= maxl ? (x) = first : (x))
    while (steps++ < maxl && ok) {
        if (!b[pos] || !raw(b[pos], p, 1) || be32(p) != 0xc03b3998u || be32(p + 8) != seq) break; u32 ty = be32(p + 4);
        if (ty == 1) { u32 o = 12, lim = PG - (v3 ? 4 : 0); while (o + ts <= lim) { u64 to = be32(p + o); u32 fl = v3 ? be32(p + o + 4) : (u32)__builtin_bswap16(le16(p + o + 6)); if (big) to |= (u64)be32(p + o + 8) << 32; o += ts; if (!(fl & 2)) o += 16; NEXT(pos); steps++; if (nt == ct) { ct = ct ? ct * 2 : 1024; tx = realloc(tx, ct * sizeof *tx); if (!tx) exit(fail("no memory")); } tx[nt++] = (Moved){ to, b[pos], fl & 1 }; if (fl & 8) break; } }
        else if (ty == 5) { u32 len = be32(p + 12), k = big ? 8 : 4; for (u32 o = 16; o + k <= len && o + k <= PG; o += k) { if (nr == cr) { cr = cr ? cr * 2 : 256; rv = realloc(rv, cr * sizeof *rv); if (!rv) exit(fail("no memory")); } rv[nr++] = big ? (u64)be32(p + o) << 32 | be32(p + o + 4) : be32(p + o); } }
        else if (ty == 2) { /* the transaction is whole: now it counts */ for (u32 i = 0; i < nt && ok; i++) { Moved *m = moved(tx[i].blk, true); if (m) *m = tx[i]; else ok = false; } for (u32 i = 0; i < nr; i++) { Moved *m = moved(rv[i], false); if (m) m->at = 0; } nt = nr = 0; seq++; }
        else break;
        NEXT(pos);
    }
    free(b); free(tx); free(rv); if (bc) memset(btag, 255, sizeof btag); return ok;
}
static bool ext4(void) {
    u8 b[PG]; if (!raw(0, b, 1)) return false; const u8 *s = b + 1024; errno = 0; if (le16(s + 56) != 0xef53 || le32(s + 24) != 2 || memcmp(s + 120, "KROXDISK", 9)) return false; fs.ipg = le32(s + 40); fs.isize = le16(s + 88); fs.incompat = le32(s + 96); fs.dsize = fs.incompat & 0x80 ? le16(s + 254) : 32; fs.journal = le32(s + 224);
    if (!fs.ipg || fs.isize < 128 || fs.isize > 1024 || fs.dsize < 32 || fs.dsize > 1024 || fs.incompat & ~(0x2u | 0x4 | 0x40 | 0x80 | 0x200)) return false; if (fs.incompat & 4 && !journal()) return false; fs.up = true; return true;
}

/* ================= the store and its log ================= */
static SaveHead hd; static u64 hat; static struct { u32 half, tail; u64 epoch, seq; } end_;
static u64 phys(u32 b) { for (u32 i = 0; i < 504 && hd.ext[i].len; i++) { if (b < hd.ext[i].len) return hd.ext[i].at + (u64)b; b -= hd.ext[i].len; } return 0; }
static bool head_ok(SaveHead h) { u32 c = h.crc; h.crc = 0; return !memcmp(h.magic, SAVE_MAGIC, 8) && save_crc(0, &h, sizeof h) == c; }
static bool store(void) { u32 n = find(2, "/krox/store"); Ino i; if (!n || !inode(n, &i) || i.size < 1 << 20) return false; u64 k; u32 *b = blocks(&i, &k); if (!b) return false; hat = b[0]; free(b); return hat && raw(hat, &hd, 1) && head_ok(hd) && hd.ext[0].at == hat; }
typedef struct { const SaveRec **r; u32 n, cap; } Ops;
static void add(Ops *o, const SaveRec *r) { if (o->n == o->cap) { o->cap = o->cap ? o->cap * 2 : 256; o->r = realloc(o->r, o->cap * sizeof *o->r); if (!o->r) exit(fail("no memory")); } o->r[o->n++] = r; }
static const char *p1(const SaveRec *r) { return (const char *)(r + 1); } static const char *p2(const SaveRec *r) { const char *a = p1(r); size_t l = strlen(a) + 1; return l < r->plen ? a + l : ""; }
static u32 runs(const SaveRec *r, const SaveRun **o) { u32 at = (u32)((sizeof *r + r->plen + 3) & ~3u); *o = (const SaveRun *)((const u8 *)r + at); return at > r->len ? 0 : (r->len - at) / (u32)sizeof(SaveRun); }
static bool sane(const SaveRec *r, const u8 *end) { if ((const u8 *)r + sizeof *r > end || r->len < sizeof *r || r->len & 3 || (const u8 *)r + r->len > end || sizeof *r + r->plen > r->len || !r->plen || p1(r)[r->plen - 1]) return false; if (r->op == 'N' || r->op == 'B') return true; const char *p = p1(r); for (int i = 0; i < 2; i++) { if (i && (r->op != 'R' && r->op != 'L')) break; if (i) p = p2(r); if (strncmp(p, "/home/", 6) || strstr(p, "/../") || strlen(p) > 4000) return false; } return true; }
/* Reads the whole log: the half with the highest epoch, as far as its batches follow each other. */
static bool logs(Ops *o) {
    Ops best = { 0 }; end_.half = 0; end_.tail = 0; end_.epoch = 1; end_.seq = 0; u64 top = 0;
    for (u32 h = 0; h < 2; h++) {
        Ops x = { 0 }; u32 at = 0; u64 ep = 0, seq = 0;
        while (at < hd.half) { u8 f[PG]; if (!raw(phys(1 + h * hd.half + at), f, 1)) return false; SaveBat b; memcpy(&b, f, sizeof b); if (b.magic != SAVE_BAT || b.gen != hd.gen || b.seq != seq || (ep && b.epoch != ep)) break; u32 nb = (u32)UPG(sizeof b + (u64)b.len); if (nb > hd.half - at) break; u8 *d = get((size_t)nb * PG); for (u32 i = 0; i < nb;) { u32 k = 1; u64 a = phys(1 + h * hd.half + at + i); while (i + k < nb && phys(1 + h * hd.half + at + i + k) == a + k) k++; if (!raw(a, d + (size_t)i * PG, k)) return false; i += k; }
            u32 c = b.crc; b.crc = 0; if (save_crc(save_crc(0, &b, sizeof b), d + sizeof b, b.len) != c) { free(d); break; } for (u8 *p = d + sizeof b, *e = p + b.len; p < e;) { const SaveRec *r = (const SaveRec *)p; if (!sane(r, e)) { fail("a record of the log is not right"); return false; } add(&x, r); p += r->len; } ep = b.epoch; seq++; at += nb; }
        if (ep > top) { top = ep; free(best.r); best = x; end_.half = h; end_.tail = at; end_.epoch = ep; end_.seq = seq; } else free(x.r);
    }
    *o = best; return true;
}

/* ================= tidying: only what still matters ================= */
typedef struct T { struct T *up, *kid, *sib; u32 id; char name[]; } T; typedef struct { bool made, dead, many, file; u32 last; u32 *pg; u64 np; u64 size, cut; const SaveRec *w, *looks; bool any; T *t; } Id; static Id *ids; static u32 nid, cid;
static u32 id_new(bool made, bool file) { if (nid == cid) { cid = cid ? cid * 2 : 1024; ids = realloc(ids, cid * sizeof *ids); if (!ids) exit(fail("no memory")); } ids[nid] = (Id){ .made = made, .file = file, .last = ~0u }; return nid++; }
static T *t_new(T *up, const char *n, size_t l, u32 id) { T *t = get(sizeof *t + l + 1); memcpy(t->name, n, l); t->id = id; ids[id].t = t; t->up = up; if (up) { t->sib = up->kid; up->kid = t; } return t; }
static void t_off(T *t) { if (!t->up) return; for (T **p = &t->up->kid; *p; p = &(*p)->sib) if (*p == t) { *p = t->sib; break; } t->up = NULL; t->sib = NULL; }
static T *t_at(T *r, const char *p, bool dir, const char **last) { for (;;) { while (*p == '/') p++; size_t l = strcspn(p, "/"); if (!l) return r; const char *q = p + l; while (*q == '/') q++; if (dir && !*q) { *last = p; return r; } T *k = r->kid; while (k && (strncmp(k->name, p, l) || k->name[l])) k = k->sib; if (!k) k = t_new(r, p, l, id_new(false, true)); r = k; p = q; } }
static void t_dead(T *t) { if (!ids[t->id].many) ids[t->id].dead = true; for (T *k = t->kid; k; k = k->sib) t_dead(k); }
static void cover(Id *d, const SaveRec *r) { u64 n = UPG(r->size); if (!d->any) { d->cut = ~0ull; d->any = true; } if (r->cut != ~0ull) { u64 k = UPG(r->cut); for (u64 i = k; i < d->np; i++) d->pg[i] = 0; if (r->cut < d->cut) d->cut = r->cut; } if (n < d->np) for (u64 i = n; i < d->np; i++) d->pg[i] = 0; if (n > d->np) { d->pg = realloc(d->pg, n * 4); if (!d->pg) exit(fail("no memory")); memset(d->pg + d->np, 0, (n - d->np) * 4); d->np = n; } const SaveRun *x; u32 m = runs(r, &x); for (u32 i = 0; i < m; i++) for (u32 k = 0; k < x[i].n && x[i].idx + k < d->np; k++) d->pg[x[i].idx + k] = x[i].blk + k; d->size = r->size; d->w = r; }
static void t_path(const T *t, char *b) { if (!t->up) { *b = 0; return; } t_path(t->up, b); strcat(b, "/"); strncat(b, t->name, 255); }
static T *t_find(T *r, u32 id) { if (r->id == id) return r; for (T *k = r->kid; k; k = k->sib) { T *f = t_find(k, id); if (f) return f; } return NULL; }
static const T *t_live(T *top, const Id *d) { const T *t = d->t; while (t->up) t = t->up; return t == top ? d->t : t_find(top, d->t->id); }      /* one of several names may be gone */
static const SaveRec *one(const Id *d, T *top, bool end) { /* all its contents as one record; end: under the name the file has in the end */
    static char b[1 << 16]; const char *p = p1(d->w); if (end) { const T *t = t_live(top, d); if (!t) return NULL; t_path(t, b); if (strlen(b) < 4000) p = b; } u32 pl = (u32)strlen(p) + 1;
    u32 m = 0; for (u64 i = 0; i < d->np; i++) if (d->pg[i] && !(i && d->pg[i - 1] && d->pg[i] == d->pg[i - 1] + 1)) m++; u32 at = (u32)((sizeof(SaveRec) + pl + 3) & ~3u); SaveRec *r = get(at + m * sizeof(SaveRun)); memcpy(r, d->w, sizeof *r); memcpy(r + 1, p, pl); r->plen = (uint16_t)pl; if (d->looks) { r->mode = d->looks->mode; r->uid = d->looks->uid; r->gid = d->looks->gid; r->mt = d->looks->mt; r->ns = d->looks->ns; }      /* rights and time as they were last */ r->len = at + m * (u32)sizeof(SaveRun); r->cut = d->cut; SaveRun *x = (SaveRun *)((u8 *)r + at) - 1; for (u64 i = 0; i < d->np; i++) { if (!d->pg[i]) continue; if (i && d->pg[i - 1] && d->pg[i] == d->pg[i - 1] + 1) x->n++; else *++x = (SaveRun){ (u32)i, 1, d->pg[i] }; } return r;
}
/* A stretch without N and B. Files that came and went leave nothing; contents come once, where the last of them stood. */
static void tidy(const SaveRec **r, u32 n, Ops *o, bool end) {
    nid = 0; id_new(false, false); T *top = t_new(NULL, "", 0, 0); u32 *of = get(n * 4 + 4); for (u32 i = 0; i < n; i++) { const char *a = p1(r[i]), *l; of[i] = 0; switch (r[i]->op) {
        case 'C': case 'S': case 'M': { T *d = t_at(top, a, true, &l); T *k = d->kid; size_t m = strcspn(l, "/"); while (k && (strncmp(k->name, l, m) || k->name[m])) k = k->sib; if (k) t_off(k); u32 x = id_new(true, r[i]->op != 'M'); t_new(d, l, m, x); of[i] = x; break; }
        case 'L': { T *s = t_at(top, a, false, &l); u32 x = s->id; ids[x].many = true; T *d = t_at(top, p2(r[i]), true, &l); t_new(d, l, strcspn(l, "/"), x); of[i] = x; break; }
        case 'U': { T *t = t_at(top, a, false, &l); of[i] = t->id; t_dead(t); t_off(t); break; }
        case 'R': { T *t = t_at(top, a, false, &l); of[i] = t->id; t_off(t); T *d = t_at(top, p2(r[i]), true, &l); size_t m = strcspn(l, "/"); T *k = d->kid; while (k && (strncmp(k->name, l, m) || k->name[m])) k = k->sib; if (k) t_off(k); T *q = t_new(d, l, m, t->id); q->kid = t->kid; for (T *z = q->kid; z; z = z->sib) z->up = q; break; }
        default: { T *t = t_at(top, a, false, &l); of[i] = t->id; } } }
    for (u32 i = 0; i < n; i++) { Id *d = &ids[of[i]]; if (r[i]->op == 'W' || r[i]->op == 'A') d->last = i; if (r[i]->op == 'W') { cover(d, r[i]); } if (r[i]->op != 'U') d->looks = r[i]; }
    for (u32 i = 0; i < n; i++) { Id *d = &ids[of[i]]; u8 c = r[i]->op; if (of[i] && d->dead && !d->many && ((d->made && d->file) || c == 'W' || c == 'A')) continue; if (c == 'A' && d->last != i) continue; if (c == 'W' && d->w != r[i]) continue; const SaveRec *x = c == 'W' ? one(d, top, end) : r[i]; if (x) add(o, x); }
    free(of); for (u32 i = 0; i < nid; i++) free(ids[i].pg);
}

/* ================= doing it ================= */
static char *full(const char *p) { static char b[4][PATH_MAX]; static int k; k = (k + 1) & 3; snprintf(b[k], PATH_MAX, "%s%s", root, *root ? p + 5 : p); return b[k]; }      /* root stands for /home */
static int rm1(const char *p, const struct stat *s, int t, struct FTW *f) { (void)s; (void)t; (void)f; return remove(p) && errno != ENOENT ? -1 : 0; }
static void wipe(const char *p) { struct stat s; if (lstat(p, &s)) return; if (S_ISDIR(s.st_mode)) nftw(p, rm1, 32, FTW_DEPTH | FTW_PHYS); else unlink(p); }
static void looks(const char *p, u32 mode, u32 uid, u32 gid, int64_t mt, u32 ns) { if (lchown(p, uid, gid)) {} if ((mode & S_IFMT) != S_IFLNK && chmod(p, mode & 07777)) {} struct timespec t[2] = { { mt, ns }, { mt, ns } }; if (utimensat(AT_FDCWD, p, t, AT_SYMLINK_NOFOLLOW)) {} }
static void looks_r(const char *p, const SaveRec *r) { looks(p, r->mode, r->uid, r->gid, r->mt, r->ns); }
/* A folder that lies in a lower layer cannot just get a new name: it is copied beside, named at once, and then the old one goes. */
static int cp1_; static char cpa[PATH_MAX], cpb[PATH_MAX];
static int cp1(const char *p, const struct stat *s, int t, struct FTW *f) { (void)t; (void)f; char q[PATH_MAX]; if (snprintf(q, sizeof q, "%s%s", cpb, p + strlen(cpa)) >= PATH_MAX) return -1; if (S_ISDIR(s->st_mode)) { if (mkdir(q, 0700) && errno != EEXIST) return -1; } else if (S_ISLNK(s->st_mode)) { char l[PATH_MAX]; ssize_t k = readlink(p, l, sizeof l - 1); if (k < 0) return -1; l[k] = 0; if (symlink(l, q)) return -1; } else if (S_ISREG(s->st_mode)) { int a = open(p, O_RDONLY | O_CLOEXEC), b = open(q, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600); bool ok = a >= 0 && b >= 0; static char m[1 << 16]; ssize_t k; while (ok && (k = read(a, m, sizeof m)) > 0) if (write(b, m, (size_t)k) != k) ok = false; if (a >= 0) close(a); if (b >= 0 && close(b)) ok = false; if (!ok) return -1; } else return 0; cp1_++; return 0; }
static int cp2(const char *p, const struct stat *s, int t, struct FTW *f) { (void)t; (void)f; char q[PATH_MAX]; snprintf(q, sizeof q, "%s%s", cpb, p + strlen(cpa)); looks(q, s->st_mode, s->st_uid, s->st_gid, s->st_mtim.tv_sec, (u32)s->st_mtim.tv_nsec); return 0; }
static bool move(const char *a, const char *b) {
    struct stat s, t; if (lstat(a, &s)) return true;      /* was done before */ if (!rename(a, b)) return true; if (errno == EXDEV && S_ISDIR(s.st_mode)) { char x[PATH_MAX + 8]; snprintf(x, sizeof x, "%s.krox~", b); if (lstat(x, &t) && !lstat(b, &t)) { /* stopped while the old one was going */ wipe(a); return true; } wipe(x); snprintf(cpa, sizeof cpa, "%s", a); snprintf(cpb, sizeof cpb, "%.4090s", x); if (nftw(a, cp1, 32, FTW_PHYS) || nftw(a, cp2, 32, FTW_PHYS | FTW_DEPTH) || rename(x, b)) return false; wipe(a); return true; }
    return false;
}
/* The home folder of a fresh Krox has folders in it that a fresh Linux has not made yet: what lies in them brings them along. */
static void parents(const char *p) {
    char b[PATH_MAX]; snprintf(b, sizeof b, "%s", p); struct stat s; size_t from = strlen(full("/home/")); char *e = strrchr(b, '/'); if (!e || (size_t)(e - b) <= from) return; *e = 0; if (!lstat(b, &s) || errno != ENOENT) return;
    parents(b); if (mkdir(b, 0755)) return; e = strrchr(b, '/'); *e = 0; if (!lstat(b, &s)) { *e = '/'; if (lchown(b, s.st_uid, s.st_gid)) {} }
}
static bool names1(const SaveRec *r);
static bool names(const SaveRec *r) { if (names1(r)) return true; if (errno != ENOENT || !strchr("CMSR", r->op)) return false; parents(full(r->op == 'R' ? p2(r) : p1(r))); return names1(r); }
static bool names1(const SaveRec *r) { /* everything but contents; can be done twice */
    const char *a = full(p1(r)); struct stat s; switch (r->op) {
    case 'C': { if (!lstat(a, &s) && !S_ISREG(s.st_mode)) wipe(a); int f = open(a, O_WRONLY | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600); if (f < 0) return false; close(f); looks_r(a, r); return true; }
    case 'M': if (mkdir(a, 0700) && errno != EEXIST) return false; looks_r(a, r); return true;
    case 'S': if (!lstat(a, &s)) wipe(a); if (symlink(p2(r), a)) return false; looks_r(a, r); return true;
    case 'L': if (link(a, full(p2(r))) && errno != EEXIST) { if (errno == ENOENT) return true; return false; } return true;
    case 'U': wipe(a); return true; case 'R': if (!move(a, full(p2(r)))) return false; looks_r(full(p2(r)), r); return true; case 'A': if (!lstat(a, &s)) looks_r(a, r); return true;
    } return true;
}

/* ---- on Krox: files are only told where their pages lie ---- */
typedef struct { u64 ino, n, size; u32 *b; bool set; char *path; } Map; static Map *maps; static u32 nmap, cmap; static u32 *mh; enum { HH = 1 << 20 };
static Map *map_of(u64 ino) { if (!mh) mh = get(HH * 4); u32 h = (u32)(ino * 2654435761u) % HH; while (mh[h]) { if (maps[mh[h] - 1].ino == ino) return &maps[mh[h] - 1]; h = (h + 1) % HH; } if (nmap >= HH / 2) exit(fail("too many files")); if (nmap == cmap) { cmap = cmap ? cmap * 2 : 1024; maps = realloc(maps, cmap * sizeof *maps); if (!maps) exit(fail("no memory")); } maps[nmap] = (Map){ .ino = ino }; mh[h] = ++nmap; return &maps[nmap - 1]; }
static bool place(int f, const Map *m) { SaveMap s = { f, (u32)m->n, m->size, (u64)(uintptr_t)m->b }; return !ioctl(dev, SV_MAP, &s); }
static void contents(const SaveRec *r) {
    const char *a = full(p1(r)); int f = open(a, O_RDWR | O_NOFOLLOW | O_CLOEXEC); struct stat s; if (f < 0 || fstat(f, &s)) { if (f >= 0) close(f); return; } Map *m = map_of(s.st_ino); u64 n = UPG(r->size); if (r->cut != ~0ull) for (u64 i = UPG(r->cut); i < m->n; i++) m->b[i] = 0; if (n != m->n) { m->b = realloc(m->b, (n + 1) * 4); if (!m->b) exit(fail("no memory")); for (u64 i = m->n; i < n; i++) m->b[i] = 0; m->n = n; }
    const SaveRun *x; u32 k = runs(r, &x); for (u32 i = 0; i < k; i++) for (u32 j = 0; j < x[i].n && x[i].idx + j < n; j++) m->b[x[i].idx + j] = (u32)phys(x[i].blk + j); m->size = r->size; m->set = true; close(f); looks_r(a, r);
}
static int placed(const char *p, const struct stat *s, int t, struct FTW *f) { (void)t; (void)f; if (!S_ISREG(s->st_mode)) return 0; Map *m = map_of(s->st_ino); if (!m->set) return 0; int d = open(p, O_RDWR | O_NOFOLLOW | O_CLOEXEC); if (d < 0) return 0; if (!place(d, m)) fail(p); close(d); struct timespec ts[2] = { s->st_atim, s->st_mtim }; if (utimensat(AT_FDCWD, p, ts, 0)) {} return 0; }
/* /home as its layers on the disk make it; what is there already is the lowest layer. */
/* The files for Windows programs (krox-share): only what is missing here; "@/path" stands for the same blocks as that one. */
static u32 winroot; static bool missing_only;
static u32 same(const char *p) { static char dn[300]; static Dir d; const char *s = strrchr(p, '/'); if (!s || s - p > 290) return 0; if (strncmp(dn, p, (size_t)(s - p)) || dn[s - p]) { free(d.e); d = (Dir){ 0 }; memcpy(dn, p, (size_t)(s - p)); dn[s - p] = 0; Ino i; u32 n = find(winroot, dn); if (!n || !inode(n, &i) || !list(&i, &d)) return 0; } for (u32 k = 0; k < d.n; k++) if (!strcmp(d.e[k].name, s + 1)) return d.e[k].ino; return 0; }
static u32 nfile, ndirs; static void layer(const u32 *in, int n, char *path, size_t l, int deep) {
    Dir d[256]; if (n > 250 || deep > 60) return; char (*seen)[256] = NULL; u32 ns = 0, cs = 0; int real = n; bool alone = false; for (int i = 0; i < n; i++) { Ino x; d[i] = (Dir){ 0 }; if (i >= real) continue; if (inode(in[i], &x)) { list(&x, &d[i]); if (opaque(&x)) { real = i + 1; alone = true; } } }
    if (alone) for (DIR *q = opendir(path); q; closedir(q), q = NULL) for (struct dirent *e; (e = readdir(q));) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) { snprintf(path + l, PATH_MAX - l, "/%s", e->d_name); wipe(path); path[l] = 0; rewinddir(q); }
    for (int i = 0; i < real; i++) for (u32 k = 0; k < d[i].n; k++) {
        Ent *e = &d[i].e[k]; bool was = false; for (u32 z = 0; z < ns && !was; z++) was = !strcmp(seen[z], e->name); if (was) continue; if (ns == cs) { cs = cs ? cs * 2 : 32; seen = realloc(seen, cs * sizeof *seen); if (!seen) exit(fail("no memory")); } strcpy(seen[ns++], e->name); if (l + strlen(e->name) + 2 >= PATH_MAX || (deep == 1 && !strcmp(e->name, ".cache"))) continue;
        Ino x; if (!inode(e->ino, &x)) continue; snprintf(path + l, PATH_MAX - l, "/%s", e->name); u32 t = x.mode & S_IFMT; struct stat s; if (missing_only && ((t != S_IFDIR && !lstat(path, &s)) || (!deep && *e->name == '.'))) { path[l] = 0; continue; }
        if (missing_only && t == S_IFLNK && x.size < PG && (x.size < 60 ? x.raw[40] == '@' : true)) { char to[PG + 1] = ""; if (x.size < 60) memcpy(to, x.raw + 40, x.size); else { u64 z; u32 *b = blocks(&x, &z); const u8 *p = b && z && b[0] ? blk(b[0]) : NULL; if (p) memcpy(to, p, x.size); free(b); } Ino y; u32 k2; if (*to == '@' && (k2 = same(to + 1)) && inode(k2, &y)) { y.uid = x.uid; y.gid = x.gid; x = y; t = S_IFREG; } }
        if (t == S_IFCHR) wipe(path);      /* taken away */
        else if (t == S_IFDIR) { u32 sub[256]; int m = 0; sub[m++] = e->ino; bool all = !opaque(&x); for (int j = i + 1; j < real && all; j++) for (u32 z = 0; z < d[j].n; z++) if (!strcmp(d[j].e[z].name, e->name)) { Ino y; if (inode(d[j].e[z].ino, &y) && (y.mode & S_IFMT) == S_IFDIR) { sub[m++] = d[j].e[z].ino; if (opaque(&y)) all = false; } else all = false; break; } if (!all || (!lstat(path, &s) && !S_ISDIR(s.st_mode))) wipe(path); mkdir(path, 0700); layer(sub, m, path, l + 1 + strlen(e->name), deep + 1); path[l + 1 + strlen(e->name)] = 0; looks(path, x.mode, x.uid, x.gid, x.mt, x.ns); ndirs++; }
        else if (t == S_IFLNK) { wipe(path); char to[PG + 1] = ""; if (x.size < 60) memcpy(to, x.raw + 40, x.size); else { u64 z; u32 *b = blocks(&x, &z); const u8 *p = b && z && b[0] ? blk(b[0]) : NULL; if (p && x.size < PG) memcpy(to, p, x.size); free(b); } if (*to && !symlink(to, path)) looks(path, x.mode, x.uid, x.gid, x.mt, x.ns); }
        else if (t == S_IFREG) { u64 z; u32 *b = blocks(&x, &z); if (b) { wipe(path); int f = open(path, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600); if (f >= 0 && !fstat(f, &s)) { Map *m = map_of(s.st_ino); m->n = z; m->b = b; m->size = x.size; place(f, m); } if (f >= 0) close(f); looks(path, x.mode, x.uid, x.gid, x.mt, x.ns); nfile++; } }
        path[l] = 0;
    }
    for (int i = 0; i < n; i++) free(d[i].e); free(seen);
}
static void home(u32 from) { /* from: the kept state N, or 0: as it is now */
    u32 in[256]; int n = 0; char id[40] = ""; if (from) snprintf(id, sizeof id, "%u", from); else { u32 up = find(2, "/data/home/up"); if (!up) up = find(2, "/data/up/home"); if (up) in[n++] = up; text(2, "/data/home.low", id, sizeof id); } while (*id && n < 250) { char p[80]; snprintf(p, sizeof p, "/time/%.20s/home", id); u32 h = find(2, p); if (!h) break; in[n++] = h; snprintf(p, sizeof p, "/time/%.20s/home.low", id); if (!text(2, p, id, sizeof id)) break; } char path[PATH_MAX]; strcpy(path, "/home"); layer(in, n, path, 5, 0);
}
static void windows(void) { winroot = find(2, "/krox/win"); if (!winroot) return; missing_only = true; char path[PATH_MAX] = ""; u32 a = nfile, b = ndirs; layer(&winroot, 1, path, 0, 0); missing_only = false; nfile = a; ndirs = b; }
static void states(const Ops *all) { /* for krox-snap and the task manager: as "krox-snap raw" */
    mkdir("/run/krox", 0755); FILE *f = fopen("/run/krox/states", "we"); if (!f) return; for (u32 i = all->n; i--;) if (all->r[i]->op == 'N') { char w[40]; time_t t = all->r[i]->mt; strftime(w, sizeof w, "%Y-%m-%d %H:%M", localtime(&t)); fprintf(f, "m:%llu\t%s\t%s\t%s\t\tK\n", (unsigned long long)all->r[i]->size, p1(all->r[i]), w, "Krox"); }
    u32 t = find(2, "/time"); Ino x; Dir d = { 0 }; if (t && inode(t, &x) && list(&x, &d)) { u32 best; u32 last = ~0u; for (;;) { best = 0; for (u32 i = 0; i < d.n; i++) { char *e; unsigned long v = strtoul(d.e[i].name, &e, 10); if (!*e && v && v < last && v > best) best = (u32)v; } if (!best) break; last = best; char p[80], nm[120], wh[40], sz[40], v[40]; snprintf(p, sizeof p, "%u/home", best); if (!find(t, p)) continue; snprintf(p, sizeof p, "%u/name", best); text(t, p, nm, sizeof nm); snprintf(p, sizeof p, "%u/when", best); text(t, p, wh, sizeof wh); snprintf(p, sizeof p, "%u/size", best); text(t, p, sz, sizeof sz); snprintf(p, sizeof p, "%u/version", best); text(t, p, v, sizeof v); fprintf(f, "t:%u\t%s\t%s\t%s\t%s\t\n", best, nm, wh, sz, v); } } free(d.e); fclose(f);
}
/* Which records make up the state of now, after all the ways back. Gives the state of Linux to start from. */
static u32 now_(const Ops *all, Ops *l) { u32 from = 0; typedef struct { u64 k; Ops o; u32 from; } Mark; Mark *m = NULL; u32 nm = 0; for (u32 i = 0; i < all->n; i++) { const SaveRec *r = all->r[i]; if (r->op == 'N') { m = realloc(m, (nm + 1) * sizeof *m); if (!m) exit(fail("no memory")); Ops c = { 0 }; for (u32 k = 0; k < l->n; k++) add(&c, l->r[k]); m[nm++] = (Mark){ r->size, c, from }; } else if (r->op == 'B') { const char *p = p1(r); u64 k = strtoull(p + 2, NULL, 10); if (*p == 't') { l->n = 0; from = (u32)k; } else for (u32 j = nm; j--;) if (m[j].k == k) { l->n = 0; for (u32 z = 0; z < m[j].o.n; z++) add(l, m[j].o.r[z]); from = m[j].from; break; } } else add(l, r); } return from; }
static double ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1000 + (double)t.tv_nsec / 1e6; }
static int load(void) {
    double t0 = ms(); dev = open("/dev/krox-save", O_RDWR | O_CLOEXEC); if (dev < 0) return fail("/dev/krox-save"); umask(0); if (!ext4()) return fail("the virtual disk of KroxOS is not here, or cannot be read"); windows(); if (!store()) { errno = 0; home(0); Ops none = { 0 }; states(&none); return fail("no space was set aside for Krox yet: start the daily KroxOS once. What you do now is gone at the end"); }
    Ops all = { 0 }, l = { 0 }; if (!logs(&all)) return fail("the log cannot be read"); u32 from = now_(&all, &l); home(from); double t1 = ms(); u32 bad = 0; for (u32 i = 0; i < l.n; i++) if (l.r[i]->op == 'W') contents(l.r[i]); else if (!names(l.r[i])) bad++; nftw("/home", placed, 32, FTW_PHYS); states(&all);
    u64 by = hd.blocks / 8 + 1; u8 *used = get(by); u32 lo = 1 + 2 * hd.half, marks = 0; for (u32 i = 0; i < lo; i++) used[i / 8] |= (u8)(1 << i % 8);
    for (u32 i = 0; i < all.n; i++) { if (all.r[i]->op == 'N') marks = (u32)all.r[i]->size; } bool keep = false; for (u32 i = 0; i < all.n; i++) keep |= all.r[i]->op == 'N' || all.r[i]->op == 'B';
    if (keep) { for (u32 i = 0; i < all.n; i++) if (all.r[i]->op == 'W') { const SaveRun *x; u32 k = runs(all.r[i], &x); for (u32 j = 0; j < k; j++) for (u32 z = 0; z < x[j].n; z++) used[(x[j].blk + z) / 8] |= (u8)(1 << (x[j].blk + z) % 8); } }
    else for (u32 i = 0; i < nmap; i++) if (maps[i].set) for (u64 z = 0; z < maps[i].n; z++) { u64 p = maps[i].b[z]; if (!p) continue; u32 b = 0; for (u32 e = 0; e < 504 && hd.ext[e].len; e++) { if (p >= hd.ext[e].at && p < (u64)hd.ext[e].at + hd.ext[e].len) { u32 q = b + (u32)(p - hd.ext[e].at); used[q / 8] |= (u8)(1 << q % 8); break; } b += hd.ext[e].len; } }
    SaveJoin j = { (u32)hat, end_.half, end_.tail, keep ? (marks ? marks : 1) : 0, end_.epoch, end_.seq, (u64)(uintptr_t)used }; if (ioctl(dev, SV_JOIN, &j)) return fail("the kernel does not take the space for saving");
    printf("Your files: %u in %u folders, and %u changes from Krox (%u not possible), in %.0f + %.0f ms\n", nfile, ndirs, l.n, bad, t1 - t0, ms() - t1); return 0;
}
/* The log anew and short in the other half. Saving waits meanwhile. */
static int compact(void) {
    if (ioctl(dev, SV_HOLD, 0)) return fail("holding"); SaveInfo i; Ops all = { 0 }, o = { 0 }; if (ioctl(dev, SV_INFO, &i) || !logs(&all) || end_.epoch != i.epoch || end_.tail != i.tail) { errno = 0; ioctl(dev, SV_SWAP, NULL); return fail("the log is not what it should be"); }
    u32 at = 0; for (u32 k = 0; k < all.n; k++) if (all.r[k]->op == 'N' || all.r[k]->op == 'B') at = k + 1; for (u32 k = 0; k < at; k++) add(&o, all.r[k]); tidy(all.r + at, all.n - at, &o, false); u64 len = 0; for (u32 k = 0; k < o.n; k++) len += o.r[k]->len; u64 nb = UPG(sizeof(SaveBat) + len); if (nb + 64 > hd.half) { ioctl(dev, SV_SWAP, NULL); return fail("the log stays too long"); }
    u8 *b = get(nb * PG), *p = b + sizeof(SaveBat); for (u32 k = 0; k < o.n; k++) { memcpy(p, o.r[k], o.r[k]->len); p += o.r[k]->len; } SaveBat h = { SAVE_BAT, 0, hd.gen, i.epoch + 1, 0, (u32)len, 0 }; h.crc = save_crc(save_crc(0, &h, sizeof h), b + sizeof h, len); memcpy(b, &h, sizeof h); u32 half = !end_.half; u64 w = (1 + (u64)half * hd.half) * PG; bool ok = true;
    for (u64 k = PG; ok && k < nb * PG;) { size_t m = nb * PG - k < 1 << 20 ? nb * PG - k : 1 << 20; ok = pwrite(dev, b + k, m, (off_t)(w + k)) == (ssize_t)m; k += m; } if (ok) ok = pwrite(dev, b, PG, (off_t)w) == PG; SaveJoin j = { .half = half, .tail = (u32)nb, .epoch = i.epoch + 1, .seq = 1 }; if (!ok) { int e = errno; ioctl(dev, SV_SWAP, NULL); errno = e; return fail("writing the short log"); } return ioctl(dev, SV_SWAP, &j) ? fail("changing over") : 0;
}
static int run(void) { dev = open("/dev/krox-save", O_RDWR | O_CLOEXEC); SaveInfo i; if (dev < 0 || ioctl(dev, SV_INFO, &i) || !i.on) return 1; if (!ext4() || !store()) return fail("the disk"); bool told = false; for (;;) { errno = 0; int e = ioctl(dev, SV_WAIT, 0); if (ioctl(dev, SV_INFO, &i) || !i.on) return fail("saving has stopped"); if (i.tail > i.half / 2) { pid_t c = fork(); if (!c) _exit(compact()); waitpid(c, NULL, 0); } if (e && i.full && !told) { told = true; fail("the space for Krox is full: start the daily KroxOS once, it takes everything over"); FILE *f = fopen("/run/krox/save.full", "we"); if (f) fclose(f); } } }

/* ---- on Linux ---- */
static int make_(const char *disk) {
    char p[300]; snprintf(p, sizeof p, "%s/krox/store", disk); struct stat s; if (!stat(p, &s) && s.st_size > 1 << 20) return 0; struct statvfs v; if (statvfs(disk, &v)) return fail(disk); u64 room = (u64)v.f_bavail * v.f_bsize, want = 8ull << 30; if (want > room / 3) want = room / 3 & ~((1ull << 26) - 1); if (want < 1ull << 29) { errno = ENOSPC; return fail("for Krox"); }
    char t[310]; snprintf(t, sizeof t, "%s.new", p); unlink(t); int f = open(t, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600); if (f < 0) return fail(t); if (fallocate(f, 0, 0, (off_t)want)) { unlink(t); return fail("the space for Krox"); } SaveHead *h = get(PG); if (pwrite(f, h, PG, 0) != PG || fsync(f)) { unlink(t); return fail("writing"); }
    struct fiemap *m = get(sizeof *m + 600 * sizeof(struct fiemap_extent)); m->fm_length = want; m->fm_extent_count = 600; m->fm_flags = FIEMAP_FLAG_SYNC; if (ioctl(f, FS_IOC_FIEMAP, m) || !m->fm_mapped_extents) { unlink(t); return fail("where it lies"); } u32 n = 0; u64 at = 0; for (u32 i = 0; i < m->fm_mapped_extents; i++) { struct fiemap_extent *e = &m->fm_extents[i]; if (e->fe_logical != at || e->fe_physical % PG || e->fe_length % PG) break; if (n && h->ext[n - 1].at + (u64)h->ext[n - 1].len == e->fe_physical / PG) h->ext[n - 1].len += (u32)(e->fe_length / PG); else { if (n == 503) break; h->ext[n].at = (u32)(e->fe_physical / PG); h->ext[n++].len = (u32)(e->fe_length / PG); } at += e->fe_length; }
    if (at < 1ull << 29) { errno = 0; unlink(t); return fail("the space is in too many pieces"); } memcpy(h->magic, SAVE_MAGIC, 8); h->gen = (u64)time(NULL) << 16; h->half = 16384; h->blocks = (u32)(at / PG); h->crc = save_crc(0, h, PG); if (pwrite(f, h, PG, 0) != PG || fsync(f) || close(f) || rename(t, p)) return fail("writing"); int d = open(disk, O_RDONLY | O_DIRECTORY | O_CLOEXEC); if (d >= 0) { syncfs(d); close(d); } return 0;
}
static bool fill(const SaveRec *r) { /* contents into a real file */
    const char *a = full(p1(r)); int f = open(a, O_WRONLY | O_NOFOLLOW | O_CLOEXEC); if (f < 0) return errno == ENOENT; bool ok = true; if (r->cut != ~0ull) { struct stat s; if (!fstat(f, &s) && (u64)s.st_size > r->cut) ok = !ftruncate(f, (off_t)r->cut); } ok = ok && !ftruncate(f, (off_t)r->size); const SaveRun *x; u32 k = runs(r, &x); static u8 b[256 * PG]; for (u32 i = 0; i < k && ok; i++) for (u32 j = 0; j < x[i].n && ok;) { u32 m = 1; u64 at = phys(x[i].blk + j); while (m < 256 && j + m < x[i].n && phys(x[i].blk + j + m) == at + m) m++; u64 o = (u64)(x[i].idx + j) * PG, len = (u64)m * PG; if (o >= r->size) break; if (o + len > r->size) len = r->size - o; ok = raw(at, b, m) && pwrite(f, b, len, (off_t)o) == (ssize_t)len; j += m; }
    if (close(f)) ok = false; if (ok) looks_r(a, r); return ok;
}
static char mark[300]; static bool at_get(u64 gen, u32 *seg, u32 *op) { char b[100] = ""; ssize_t k = getxattr(mark, "user.krox.at", b, sizeof b - 1); unsigned long long g; *seg = *op = 0; return k > 0 && sscanf(b, "%llu %u %u", &g, seg, op) == 3 && g == gen ? true : (*seg = *op = 0, false); }
static bool at_set(u64 gen, u32 seg, u32 op) { char b[100]; int n = snprintf(b, sizeof b, "%llu %u %u", (unsigned long long)gen, seg, op); return !setxattr(mark, "user.krox.at", b, (size_t)n, 0); }
static u32 kept(const char *disk, const char *name) { /* krox-snap makes it; gives its number */ pid_t c = fork(); if (!c) { int z = open("/dev/null", O_WRONLY); dup2(z, 1); setenv("PATH", "/usr/sbin:/usr/bin:/sbin:/bin", 1); execlp("krox-snap", "krox-snap", "create", name, (char *)NULL); _exit(127); } int st = 1; waitpid(c, &st, 0); char p[300], b[40] = ""; snprintf(p, sizeof p, "%s/time/next", disk); FILE *f = fopen(p, "re"); if (f) { if (!fgets(b, sizeof b, f)) *b = 0; fclose(f); } return st ? 0 : (u32)atoi(b); }
static int merge(const char *node, const char *disk, const char *h) {
    dev = open(node, O_RDONLY | O_CLOEXEC); if (dev < 0) return fail(node); char p[300]; snprintf(p, sizeof p, "%s/krox/store", disk); int f = open(p, O_RDWR | O_CLOEXEC); if (f < 0) return 3; if (pread(f, &hd, PG, 0) != PG || !head_ok(hd)) { errno = 0; close(f); return fail("the head of the store"); } posix_fadvise(dev, 0, 0, POSIX_FADV_DONTNEED); root = h; umask(0); snprintf(mark, sizeof mark, "%s", p); Ops all = { 0 }; if (!logs(&all)) return 1; if (!all.n) return 3;
    u32 seg, op, s = 0, from = 0, done = 0, bad = 0; at_get(hd.gen, &seg, &op); double t0 = ms();
    for (u32 i = 0; i <= all.n; i++) { if (i < all.n && all.r[i]->op != 'N' && all.r[i]->op != 'B') continue; if (s >= seg) {
            Ops o = { 0 }; tidy(all.r + from, i - from, &o, true); u32 k = s == seg ? op : 0; for (; k < o.n; k++) { if (o.r[k]->op != 'W' && !names(o.r[k])) { bad++; fprintf(stderr, "krox-store: %c %s: %s\n", o.r[k]->op, p1(o.r[k]), strerror(errno)); } if (!at_set(hd.gen, s, k + 1)) return fail("writing down how far it got"); } for (k = 0; k < o.n; k++) if (o.r[k]->op == 'W' && !fill(o.r[k])) { if (errno == ENOSPC || errno == EIO) return fail(p1(o.r[k])); bad++; fprintf(stderr, "krox-store: %s: %s\n", p1(o.r[k]), strerror(errno)); } done += o.n; for (k = 0; k < o.n; k++) { struct stat st; const char *q = o.r[k]->op == 'R' ? p2(o.r[k]) : p1(o.r[k]); if (strchr("MAR", o.r[k]->op) && !lstat(full(q), &st) && S_ISDIR(st.st_mode)) looks_r(full(q), o.r[k]); /* in their order: the last word on a folder counts */ }
            int d = open(h, O_RDONLY | O_DIRECTORY | O_CLOEXEC); if (d >= 0) { syncfs(d); close(d); } syncfs(f);
            if (i < all.n && all.r[i]->op == 'N') { u32 id = kept(disk, p1(all.r[i])); char x[60], v[20]; snprintf(x, sizeof x, "user.krox.m%llu", (unsigned long long)all.r[i]->size); int n = snprintf(v, sizeof v, "%u", id); if (!id || setxattr(mark, x, v, (size_t)n, 0)) fprintf(stderr, "krox-store: the state \"%s\" could not be kept\n", p1(all.r[i])); }
            if (!at_set(hd.gen, s + 1, 0)) return fail("writing down how far it got"); syncfs(f);
            if (i < all.n && all.r[i]->op == 'B') { const char *q = p1(all.r[i]); char v[20] = "", x[60]; if (*q == 't') snprintf(v, sizeof v, "%.15s", q + 2); else { snprintf(x, sizeof x, "user.krox.m%.15s", q + 2); ssize_t n = getxattr(mark, x, v, sizeof v - 1); v[n > 0 ? n : 0] = 0; } if (*v) { FILE *w = fopen("/run/krox/save.back", "we"); if (w) { fprintf(w, "%s\n", v); fclose(w); return 10; } } } } s++; from = i + 1; }
    hd.gen++; hd.crc = 0; hd.crc = save_crc(0, &hd, PG); if (pwrite(f, &hd, PG, 0) != PG || fsync(f)) return fail("the head of the store"); char l[4096]; ssize_t n = listxattr(mark, l, sizeof l); for (char *x = l; n > 0 && x < l + n; x += strlen(x) + 1) if (!strncmp(x, "user.krox.", 10)) removexattr(mark, x); fsync(f); close(f); printf("%u changes from Krox taken over in %.0f ms, %u not possible\n", done, ms() - t0, bad); return 0;
}
static int say(u32 c, const char *a) { dev = open("/dev/krox-save", O_RDONLY | O_CLOEXEC); if (dev < 0) return fail("/dev/krox-save"); char b[100]; snprintf(b, sizeof b, "%.90s", a); int r = ioctl(dev, c, b); if (r < 0) return fail(c == SV_MARK ? "keeping" : "going back"); if (c == SV_MARK) printf("%d\n", r); return 0; }
int main(int n, char **v) {
    const char *c = n > 1 ? v[1] : ""; if (!strcmp(c, "load")) return load(); if (!strcmp(c, "run")) return run(); if (!strcmp(c, "mark") && n == 3) return say(SV_MARK, v[2]); if (!strcmp(c, "back") && n == 3) return say(SV_BACK, v[2]);
    if (!strcmp(c, "tidy")) { dev = open("/dev/krox-save", O_RDWR | O_CLOEXEC); return dev < 0 || !ext4() || !store() ? fail("the disk") : compact(); }
    if (!strcmp(c, "info")) { dev = open("/dev/krox-save", O_RDONLY | O_CLOEXEC); SaveInfo i; if (dev < 0 || ioctl(dev, SV_INFO, &i)) return fail("/dev/krox-save"); printf("on %u\nwaiting %u\nlog %u of %u blocks\nspace %u of %u blocks\nstates %u\nfull %u\nepoch %llu\nbatches %llu\n", i.on, i.dirty, i.tail, i.half, i.used, i.blocks, i.marks, i.full, (unsigned long long)i.epoch, (unsigned long long)i.seq); return 0; }
    if (!strcmp(c, "dump") && n == 3) { /* the log as text, from the partition */ dev = open(v[2], O_RDONLY | O_CLOEXEC); Ops all = { 0 }; if (dev < 0 || !ext4() || !store() || !logs(&all)) return fail(v[2]); for (u32 i = 0; i < all.n; i++) { const SaveRec *r = all.r[i]; const SaveRun *x; u32 k = runs(r, &x); printf("%u %c %o %llu cut %lld mt %lld %s%s%s", i, r->op, r->mode, (unsigned long long)r->size, (long long)r->cut, (long long)r->mt, p1(r), *p2(r) ? " -> " : "", p2(r)); for (u32 j = 0; j < k; j++) printf(" %u+%u@%u", x[j].idx, x[j].n, x[j].blk); puts(""); } return 0; }
    if (!strcmp(c, "make")) return make_(n > 2 ? v[2] : "/run/krox/disk"); if (!strcmp(c, "merge") && n == 5) return merge(v[2], v[3], v[4]);
    fprintf(stderr, "krox-store load | run | tidy | info | mark NAME | back m:N|t:N      (Krox)\nkrox-store make [DISK] | merge DEVICE DISK HOME            (Linux)\n"); return 2;
}
