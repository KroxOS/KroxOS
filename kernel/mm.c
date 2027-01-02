/* Memory: page frames, small blocks, and the address space of each program. */
#include "k.h"
extern char _end[]; extern u64 pml4[];
bool low_ok;      /* the page where other processors start is ordinary memory */
/* Free frames are either in a range that was never used, or on a list that runs through the frames themselves: the only table is
   two bytes for each frame. What was freed last is given first, because it is still warm. */
u64 mem_total, mem_free; static u16 *refs; static u64 nframes; enum { FIXED = 0xffff };      /* FIXED: not ours to count or free */
typedef struct Free { struct Free *n, *p; } Free; static Free *flist; static struct { u64 a, e; } rg[24]; static int nrg;
static u8 *own;        /* which box a frame counts for; the table exists only once there is a box */
static void give(u64 p) { Free *f = P2V(p); f->n = flist; f->p = NULL; if (flist) flist->p = f; flist = f; }
static void unlist(u64 p) { Free *f = P2V(p); if (f->p) f->p->n = f->n; else flist = f->n; if (f->n) f->n->p = f->p; }
static void fresh(u64 a) { if (nrg && rg[nrg - 1].e == a) rg[nrg - 1].e = a + PG; else if (nrg < (int)NEL(rg)) { rg[nrg].a = a; rg[nrg++].e = a + PG; } else return; refs[a / PG] = 0; mem_free++; }

typedef struct { u32 type, size; } Tag;
typedef struct { u64 a, len; u32 type, z; } Range;
static u64 *step(u64 *t, u64 i, u64 fl) { if (!(t[i] & 1)) t[i] = pallocz() | fl; return P2V(t[i] & 0x000ffffffffff000ul); }

static u64 above[32][2]; static u32 nabove; bool ram_has(u64 at, u64 len); bool ram_has(u64 at, u64 len) { for (u32 i = 0; i < nabove; i++) if (at < above[i][1] && at + len > above[i][0]) return true; return nabove == 32; }      /* above 4 GB, is this spoken for? */
void pmm_init(u64 mb) {
    Range *r = NULL; u32 nr = 0, es = 0; u64 top = 0, keep = V2P(PHYS) + UP((u64)_end - KBASE, PG); static u64 mods[72][2]; int nm = 0;
    for (Tag *t = P2V(mb + 8); t->type; t = (Tag *)((u8 *)t + UP(t->size, 8))) {
        if (t->type == 6) { es = ((u32 *)t)[2]; r = (Range *)((u32 *)t + 4); nr = (t->size - 16) / es; }
        if (t->type == 3 && nm < 71) { mods[nm][0] = ((u32 *)t)[2]; mods[nm++][1] = UP(((u32 *)t)[3], PG); }
    }
    mods[nm][0] = DOWN(mb, PG); mods[nm++][1] = UP(mb + *(u32 *)P2V(mb), PG);
#define R(i) ((Range *)((u8 *)r + (i) * es))
    for (u32 i = 0; i < nr; i++) if (R(i)->type == 1) top = MAX(top, R(i)->a + R(i)->len);
    for (u32 i = 0; i < nr && nabove < 32; i++) if (R(i)->a + R(i)->len > 1ul << 32) { above[nabove][0] = R(i)->a; above[nabove++][1] = R(i)->a + R(i)->len; }
    nframes = top / PG;
    /* the tables go into the first hole below 4 GB that is large enough */
    u64 need = UP(nframes * 2, PG), at = 0;
    for (u32 i = 0; i < nr && !at; i++) {
        if (R(i)->type != 1) continue;
        u64 a = MAX(UP(R(i)->a, PG), keep), e = MIN(R(i)->a + R(i)->len, 1ul << 32);
        for (bool again = true; again;) { again = false; for (int m = 0; m < nm; m++) if (a < mods[m][1] && a + need > mods[m][0]) { a = mods[m][1]; again = true; } }
        if (a + need <= e) at = a;
    }
    if (!at) panic("There is not enough memory to start.");
    refs = P2V(at); memset(refs, 0xff, nframes * 2);
    for (u32 i = 0; i < nr; i++) {
        if (R(i)->type != 1) continue; if (R(i)->a <= 0x8000 && R(i)->a + R(i)->len >= 0x9000) low_ok = true;
        for (u64 a = UP(MAX(R(i)->a, 1ul << 20), PG); a + PG <= R(i)->a + R(i)->len; a += PG) {
            bool used = a < keep || (a >= at && a < at + need); for (int m = 0; m < nm; m++) used |= a >= mods[m][0] && a < mods[m][1];
            mem_total++; if (used || a >= (1ul << 32)) continue;
            fresh(a);
        }
    }
    /* everything above 4 GB becomes visible, 2 MB at a time */
    for (u64 a = 1ul << 32; a < UP(top, 2ul << 20); a += 2ul << 20) { u64 v = a + PHYS; u64 *pd = step(step(pml4, v >> 39 & 511, 3), v >> 30 & 511, 3); pd[v >> 21 & 511] = a | 0x83; }
    for (u32 i = 0; i < nr; i++) if (R(i)->type == 1) for (u64 a = MAX(UP(R(i)->a, PG), 1ul << 32); a + PG <= R(i)->a + R(i)->len; a += PG) fresh(a);
    pml4[0] = 0;
    for (int i = 256; i < 512; i++) if (!(pml4[i] & 1)) pml4[i] = pallocz() | 3;                    /* shared by every address space from now on */
    /* PAT entry 1: write combining, for the screen */
    wrmsr(0x277, (rdmsr(0x277) & ~0xff00ul) | 0x0100);
}
u64 palloc(void) {
    u64 p = 0; if (flist) { p = V2P(flist); unlist(p); } else for (int i = nrg; i-- > 0 && !p;) if (rg[i].a < rg[i].e) { rg[i].e -= PG; p = rg[i].e; }
    if (unlikely(!p)) panic("Out of memory. Close programs earlier, or give the machine more RAM.");
    refs[p / PG] = 1; mem_free--; return p;
}
u64 pallocz(void) { u64 p = palloc(); void *d = P2V(p); u64 n = 512; __asm__ volatile("rep stosq" : "+D"(d), "+c"(n) : "a"(0) : "memory"); return p; }
void pref(u64 p) { if (p / PG < nframes && refs[p / PG] < FIXED) refs[p / PG]++; }     /* one that reaches the end of the scale stays for good */
u32 pcount(u64 p) { return p / PG < nframes && refs[p / PG] != FIXED ? refs[p / PG] : ~0u; }
void pput(u64 p) { p = DOWN(p, PG); u64 i = p / PG; if (i >= nframes || refs[i] == FIXED) return; if (!refs[i]) panic("page %lx freed twice", p); if (!--refs[i]) { if (own && own[i]) { box_free_frame(own[i]); own[i] = 0; } give(p); mem_free++; } }
/* What GRUB loaded and is no longer needed. */
void pmm_give(u64 p, u64 len) { for (u64 i = p / PG; i < UP(p + len, PG) / PG; i++) if (i < nframes && refs[i] == FIXED) { refs[i] = 0; give(i * PG); mem_free++; } }
/* n frames in a row, for large blocks: from a range that was never used, else by searching the table. */
static u64 row(u32 n) {
    for (int i = 0; i < nrg; i++) if (rg[i].e - rg[i].a >= n * PG) { u64 p = rg[i].a; rg[i].a += n * PG; for (u32 k = 0; k < n; k++) refs[p / PG + k] = 1; mem_free -= n; return p; }
    for (int i = 0; i < nrg; i++) for (; rg[i].a < rg[i].e; rg[i].a += PG) give(rg[i].a);      /* the rests are small: from now on all are on the list */
    static u64 from = 256; for (int pass = 0; pass < 3; pass++) {
        if (pass == 2) img_drop(~0ul);
        u32 run = 0; for (u64 i = pass ? 256 : from; i < nframes; i++) { run = refs[i] ? 0 : run + 1; if (run < n) continue;
            u64 a = i + 1 - n; from = i + 1; for (u64 k = a; k <= i; k++) { unlist(k * PG); refs[k] = 1; } mem_free -= n; return a * PG; } }
    return 0;
}
u64 pcontig(u32 n) { u64 p = row(n); if (!p) panic("Out of memory in a row (%u pages)", n); return p; }

/* The same from high up below 4 GB, where the memory of devices usually lies. */
u64 pcontig_high(u32 n, u64 align); u64 pcontig_high(u32 n, u64 align) {
    int best = -1; u64 at = 0; for (int i = 0; i < nrg; i++) { u64 e = MIN(rg[i].e, 1ul << 32); if (e < n * PG) continue; u64 a = DOWN(e - n * PG, align); if (a >= rg[i].a && a > at) { at = a; best = i; } } if (best < 0) return pcontig(n);
    for (u64 p = at + n * PG; p < rg[best].e; p += PG) give(p); rg[best].e = at; for (u32 k = 0; k < n; k++) refs[at / PG + k] = 1; mem_free -= n; return at;
}

/* ---- who a frame counts for ---- */
bool mm_owners(void) { if (own) return true; u32 n = (u32)(UP(nframes, PG) / PG); if (mem_free < n + 8192 && !mem_want(n + 8192)) return false; own = P2V(pcontig(n)); memset(own, 0, nframes); return true; }
u64 owned(u64 p) { u8 id; if (own && p && (id = box_id()) && !own[p / PG]) { own[p / PG] = id; box_pay(1); } return p; }
void mm_disown(u8 id) { if (own) for (u64 i = 0; i < nframes; i++) if (own[i] == id) own[i] = 0; }

/* ---- small blocks: sizes in powers of two and one step between, each page of one size ---- */
typedef struct Slab { u32 size, magic; u32 pages; u32 pad; } Slab;
static const u32 sizes[] = { 16, 32, 48, 64, 96, 128, 192, 256, 384, 512, 768, 1008, 1360, 2032, 4080 }; static void *bins[NEL(sizes)];
/* Finding pages in a row is slow, so blocks of a few pages are kept for the next one who asks. */
static void *runs[17]; static u32 nruns[17];
void *kmalloc(size_t n) {
    if (!n) n = 1;
    for (u32 i = 0; i < NEL(sizes); i++) if (n <= sizes[i]) {
        if (!bins[i]) { u64 p = palloc(); Slab *s = P2V(p); *s = (Slab){ sizes[i], 0x4b524f58, 0, 0 }; u32 k = (u32)((PG - 16) / sizes[i]); for (u32 j = 0; j < k; j++) { void **b = (void **)((u8 *)s + 16 + j * sizes[i]); *b = bins[i]; bins[i] = b; } }
        void **b = bins[i]; bins[i] = *b; return b;
    }
    u32 pg = (u32)(UP(n + 16, PG) / PG); Slab *s; if (pg < NEL(runs) && runs[pg]) { s = runs[pg]; runs[pg] = *(void **)s; nruns[pg]--; } else s = P2V(pg == 1 ? palloc() : pcontig(pg)); *s = (Slab){ 0, 0x4b524f58, pg, 0 }; return (u8 *)s + 16;
}
/* What files and large tables leave free, so that programs still have room: they stay when the program that filled them is ended. */
u64 mem_spare(void) { return MAX(6144ul, MIN(mem_total / 16, 65536ul)); }
/* For sizes a program decides about: NULL when there is no room, and enough is left for everybody else. */
void *kmalloc_try(size_t n) {
    if (n <= 4080) return kmalloc(n); if (n > 1ul << 32) return NULL; u32 pg = (u32)(UP(n + 16, PG) / PG); if (pg < NEL(runs) && runs[pg]) return kmalloc(n);
    { u64 w = pg + (pg < 64 ? 4096 : mem_spare()); if (mem_free < w && !mem_want(w)) return NULL; } u64 p = pg == 1 ? palloc() : row(pg); if (!p) return NULL; Slab *s = P2V(p); *s = (Slab){ 0, 0x4b524f58, pg, 0 }; return (u8 *)s + 16;
}
size_t ksize(void *p) { Slab *s = (Slab *)DOWN((u64)p, PG); return s->size ? s->size : s->pages * PG - 16; }
void kfree(void *p) {
    if (!p) return;
    Slab *s = (Slab *)DOWN((u64)p, PG); if (s->magic != 0x4b524f58) panic("kfree of a wild pointer %lx", (u64)p);
    if (!s->size) { u32 n = s->pages; u64 a = V2P(s); s->magic = 0; if (n < NEL(runs) && nruns[n] < 64) { *(void **)s = runs[n]; runs[n] = s; nruns[n]++; return; } for (u32 i = 0; i < n; i++) pput(a + i * PG); return; }
    for (u32 i = 0; i < NEL(sizes); i++) if (sizes[i] == s->size) { *(void **)p = bins[i]; bins[i] = p; return; }
}
void *kzalloc(size_t n) { return memset(kmalloc(n), 0, n); }
void *krealloc(void *p, size_t n) { if (!p) return kmalloc(n); if (ksize(p) >= n) return p; void *q = kmalloc(MAX(n, ksize(p) * 2)); memcpy(q, p, ksize(p)); kfree(p); return q; }

/* ---- address spaces ---- */
#define ADDR(e) ((e) & 0x000ffffffffff000ul)
static u64 *pte(Mm *m, u64 a, bool make) {
    u64 *t = P2V(m->cr3); for (int s = 39; s > 12; s -= 9) { u64 i = a >> s & 511; if (!(t[i] & 1)) { if (!make) return NULL; t[i] = owned(pallocz()) | 7; } t = P2V(ADDR(t[i])); }
    return &t[a >> 12 & 511];
}
static inline void inv(u64 a) { __asm__ volatile("invlpg (%0)" : : "r"(a) : "memory"); }
static void reload(void) { u64 c; __asm__ volatile("mov %%cr3,%0; mov %0,%%cr3" : "=r"(c) : : "memory"); }
u64 mm_active;
#define active mm_active
void mm_use(Mm *m) { u64 c = m ? m->cr3 : (u64)pml4 - KBASE; if (c == active) return; active = c; __asm__ volatile("mov %0,%%cr3" : : "r"(c) : "memory"); }
Mm *mm_new(void) { Mm *m = kzalloc(sizeof *m); m->ref = 1; m->cr3 = pallocz(); u64 *t = P2V(m->cr3); memcpy(t + 256, pml4 + 256, 2048); m->hint = 0x7f0000000000; return m; }
static int find(Mm *m, u64 a) { int lo = 0, hi = m->nv; while (lo < hi) { int k = (lo + hi) / 2; if (m->v[k].e <= a) lo = k + 1; else hi = k; } return lo; } /* first that ends after a */
Vma *vma_at(Mm *m, u64 a) { int i = find(m, a); return i < m->nv && m->v[i].a <= a ? &m->v[i] : NULL; }
static void insert(Mm *m, int i, Vma v) { if (m->nv == m->cap) { m->cap = m->cap ? m->cap * 2 : 16; Vma *n = kmalloc((size_t)m->cap * sizeof *n); if (m->v) memcpy(n, m->v, (size_t)m->nv * sizeof *n); kfree(m->v); m->v = n; } memmove(m->v + i + 1, m->v + i, (size_t)(m->nv - i) * sizeof v); m->v[i] = v; m->nv++; }
/* Room for three more ranges, which is the most that one call makes. */
enum { RANGES = 65530 };
static bool roomy(Mm *m, int most) { if (m->nv > most) return false; if (m->nv + 3 < m->cap) return true; int c = MAX(16, m->cap * 2); Vma *n = kmalloc_try((size_t)c * sizeof *n); if (!n) return false; if (m->v) memcpy(n, m->v, (size_t)m->nv * sizeof *n); kfree(m->v); m->v = n; m->cap = c; return true; }
static void removev(Mm *m, int i) { if (m->v[i].n) node_put(m->v[i].n); memmove(m->v + i, m->v + i + 1, (size_t)(m->nv - i - 1) * sizeof(Vma)); m->nv--; }
static void split(Mm *m, u64 a) { int i = find(m, a); if (i >= m->nv || m->v[i].a >= a) return; Vma r = m->v[i]; m->v[i].e = a; r.off += a - r.a; if (r.phys) r.phys += a - r.a; r.a = a; if (r.n) node_get(r.n); insert(m, i + 1, r); }

/* The entry of an address; NULL where there is no table, and then the first address after the hole. A program may hold ranges far larger than any memory. */
static u64 *look(Mm *m, u64 a, u64 *next) { u64 *t = P2V(m->cr3); for (int s = 39; s > 12; s -= 9) { u64 x = t[a >> s & 511]; if (!(x & 1)) { *next = DOWN(a + (1ul << s), 1ul << s); return NULL; } t = P2V(ADDR(x)); } return &t[a >> 12 & 511]; }
/* The next page in a..e that is there; e when there is none. */
u64 mm_next(Mm *m, u64 a, u64 e) { while (a < e) { u64 n; u64 *p = look(m, a, &n); if (!p) { a = n; continue; } if (*p & 1) return a; a += PG; } return e; }
Vma *vma_next(Mm *m, u64 a) { int i = find(m, a); return i < m->nv ? &m->v[i] : NULL; }
/* Walks the present entries of a range; skips whole empty tables. */
/* Frames are given back only after every processor has forgotten where they were: until then a program there may still write to them. */
static u64 bag[512]; static int nb; static void empty(Mm *m) { shoot(m); for (int i = 0; i < nb; i++) pput(bag[i]); nb = 0; }
/* spread: nobody else knows this address space any more, so a long end gives way to others now and then */
static void clear(Mm *m, u64 a, u64 e, bool spread) {
    bool many = e - a > 64 * PG; u64 *top = P2V(m->cr3);
    while (a < e) {
        u64 x = top[a >> 39 & 511]; if (!(x & 1)) { a = DOWN(a + (1ul << 39), 1ul << 39); continue; }
        x = ((u64 *)P2V(ADDR(x)))[a >> 30 & 511]; if (!(x & 1)) { a = DOWN(a + (1ul << 30), 1ul << 30); continue; }
        x = ((u64 *)P2V(ADDR(x)))[a >> 21 & 511]; if (!(x & 1)) { a = DOWN(a + (1ul << 21), 1ul << 21); continue; }
        u64 *t = P2V(ADDR(x)), end = MIN(e, DOWN(a + (1ul << 21), 1ul << 21));
        for (; a < end; a += PG) { u64 *p = &t[a >> 12 & 511]; if (*p & 1) { u64 f = *p; m->rss--; *p = 0; if (!many && m->cr3 == active) inv(a); if (!(f & PTE_DEV)) { if (!smp) pput(ADDR(f)); else { if (nb == 512) empty(m); bag[nb++] = ADDR(f); } } } }
        if (many && spread) { if (m->cr3 == active) reload(); empty(m); breathe(); }
    }
    if (many && m->cr3 == active) reload(); empty(m);
}
void mm_zap(Mm *m, u64 a, u64 e) { clear(m, a, e, false); }      /* the range stays, its pages are as new again */
i64 mm_unmap(Mm *m, u64 a, u64 len) {
    if (a & (PG - 1) || !len || a >= USER_END || len > USER_END - a) return -EINVAL;
    u64 e = a + UP(len, PG); { Vma *v = vma_at(m, a); if (!roomy(m, 1 << 30) || (m->nv > RANGES + 64 && v && v->a < a && v->e > e)) return -ENOMEM; } split(m, a); split(m, e); int i = find(m, a), j = i; for (; j < m->nv && m->v[j].a < e; j++) if (m->v[j].n) node_put(m->v[j].n); memmove(m->v + i, m->v + j, (size_t)(m->nv - j) * sizeof(Vma)); m->nv -= j - i;      /* all at once: there may be thousands */
    clear(m, a, e, false); return 0;
}
static bool joins(const Vma *a, const Vma *b) { return a->e == b->a && a->prot == b->prot && a->flags == b->flags && a->n == b->n && !a->phys && !b->phys && (!a->n || a->off + (a->e - a->a) == b->off); }
i64 mm_map(Mm *m, u64 a, u64 len, u32 prot, u32 fl, Node *n, u64 off, u64 phys) {
    if (len > USER_END) return -ENOMEM; len = UP(len, PG); if (!len || off & (PG - 1)) return -EINVAL;
    if (!roomy(m, RANGES)) return -ENOMEM;
    if (fl & (MAP_FIXED | MAP_FIXED_NOREPLACE)) {
        if (a & (PG - 1) || a > USER_END - len) return -EINVAL; if (a < 0x10000) return -EPERM;      /* nobody lies where a forgotten pointer leads */
        if (fl & MAP_FIXED_NOREPLACE) { int i = find(m, a); if (i < m->nv && m->v[i].a < a + len) return -EEXIST; } else { i64 q = mm_unmap(m, a, len); if (q) return q; }
    } else {
        a = UP(a, PG); bool ok = false;
        if (a && a >= 0x10000 && a <= USER_END - len) { int i = find(m, a); ok = i == m->nv || m->v[i].a >= a + len; }
        if (!ok) { /* downwards from the hint, the first hole */
            u64 top = m->hint; int i = find(m, top - 1); if (i < m->nv && m->v[i].a < top) top = m->v[i].a;
            for (;;) { u64 low = i > 0 ? m->v[i - 1].e : 0x10000; if (top >= low && top - low >= len) { a = top - len; break; } if (--i < 0) return -ENOMEM; top = m->v[i].a; }
        }
    }
    Vma v = { a, a + len, prot, fl & (MAP_SHARED | MAP_GROWSDOWN | VM_RO), n, off, phys }; if (n) node_get(n);
    int i = find(m, a);
    if (i > 0 && joins(&m->v[i - 1], &v)) { m->v[i - 1].e = v.e; if (n) node_put(n); if (i < m->nv && joins(&m->v[i - 1], &m->v[i])) { m->v[i - 1].e = m->v[i].e; removev(m, i); } }
    else if (i < m->nv && joins(&v, &m->v[i])) { m->v[i].a = a; m->v[i].off = off; if (n) node_put(n); }
    else insert(m, i, v);
    return (i64)a;
}
i64 mm_protect(Mm *m, u64 a, u64 len, u32 prot) {
    if (a & (PG - 1)) return -EINVAL;
    if (!len) return 0;
    if (a >= USER_END || len > USER_END - a || !roomy(m, RANGES)) return -ENOMEM;
    u64 e = a + UP(len, PG), at = a; for (int i = find(m, a); i < m->nv && m->v[i].a < e; i++) { if (m->v[i].a > at) return -ENOMEM; if (prot & PROT_W && m->v[i].flags & VM_RO) return -EACCES;      /* the file was not opened for writing */ at = m->v[i].e; }
    if (at < e) return -ENOMEM;
    split(m, a); split(m, e); for (int i = find(m, a); i < m->nv && m->v[i].a < e; i++) m->v[i].prot = prot & 7;
    for (u64 x = a; x < e;) { u64 nx_; u64 *p = look(m, x, &nx_); if (!p) { x = nx_; continue; }
        if (*p & 1) { u64 v = *p & ~(PTE_NX | PTE_U); if (prot & 7) v |= PTE_U; if (!(prot & PROT_X)) v |= PTE_NX; if (!(prot & PROT_W) && v & PTE_W) v = (v & ~(u64)PTE_W); if (v != *p) { *p = v; if (m->cr3 == active) inv(x); } } x += PG; }
    shoot(m); int i = find(m, a > 0 ? a - 1 : 0); while (i + 1 < m->nv && m->v[i].a <= e) { if (joins(&m->v[i], &m->v[i + 1])) { m->v[i].e = m->v[i + 1].e; removev(m, i + 1); } else i++; }
    return 0;
}
u64 mm_phys(Mm *m, u64 a) { u64 *p = pte(m, a, false); return p && *p & 1 ? ADDR(*p) | (a & (PG - 1)) : 0; }
/* Unmaps pages of the image that this program did not use since the last look. They come back by a fault. */
static void sweep(Mm *m) {
    u64 *a = P2V(m->cr3); for (int i = 0; i < 256; i++) if (a[i] & 1) { u64 *b = P2V(ADDR(a[i])); for (int j = 0; j < 512; j++) if (b[j] & 1) { u64 *c = P2V(ADDR(b[j])); for (int k = 0; k < 512; k++) if (c[k] & 1) { u64 *t = P2V(ADDR(c[k]));
        for (int l = 0; l < 512; l++) { u64 e = t[l]; if (!(e & 1) || !(e & PTE_IMG)) continue; if (e & 0x20) t[l] = e & ~0x20ul; else { t[l] = 0; m->rss--; if (nb == 512) empty(m); bag[nb++] = ADDR(e); } } } } }
    if (m->cr3 == active) reload(); empty(m);
}
/* Makes room by dropping pages that can be read from the disc again. Only where no frame is held without a reference. */
bool mem_want(u64 n) {
    for (int pass = 0; mem_free < n && pass < 3; pass++) { if (img_cached < 2048) break; img_drop(n + 1024 - mem_free); if (mem_free < n && pass < 2) EACH(i, &procs) { Mm *m = OF(i, Proc, all)->mm; if (m) sweep(m); } }
    return mem_free >= n;
}
/* Memory is nearly gone: the program that uses the most has to end, so that the system stays. */
static bool short_of_memory(Mm *m) {
    if (mem_free > 2048) return false;
    Proc *big = NULL; bool dying = false; EACH(i, &procs) { Proc *p = OF(i, Proc, all); if (p->pid < 2 || !p->mm || p->zombie || !strcmp(p->comm, "Xorg")) continue; if (p->dead_group || p->pend.pend & SIGBIT(SIGKILL)) { dying = true; if (p->mm == m) return true; continue; } if (!big || p->mm->rss > big->mm->rss) big = p; }
    if (big && !dying) { kprintf("Memory is full: ending %s (%d), which holds %lu MB\n", big->comm, big->pid, big->mm->rss / 256); sig_send(big, SIGKILL, NULL); if (big->mm == m) return true; }
    return mem_free < 256;
}
/* A page is missing or may not be written. 0: fixed; else the signal to send. */
int mm_fault(Mm *m, u64 a, bool write, bool exec, bool may_sleep) {
    a = DOWN(a, PG); Vma *v = vma_at(m, a);
    if (!v) { int i = find(m, a); if (i < m->nv && m->v[i].flags & MAP_GROWSDOWN && a >= m->stack_lo && (i == 0 || m->v[i - 1].e <= a)) { m->v[i].a = a; v = &m->v[i]; } else return SIGSEGV; }
    if ((write && !(v->prot & PROT_W)) || (exec && !(v->prot & PROT_X)) || !(v->prot & 7)) return SIGSEGV;
    if (unlikely(mem_free <= 4096)) { mem_want(4097); if (short_of_memory(m)) return SIGKILL; }
    u64 *p = pte(m, a, true), nx = v->prot & PROT_X ? 0 : PTE_NX; bool shared = v->flags & MAP_SHARED;
    if (*p & 1) {
        if (!(*p & PTE_U)) { *p |= PTE_U; }
        if (write && !(*p & PTE_W)) { u64 old = ADDR(*p);
            if (shared && !(*p & PTE_DEV) && v->n) { u64 now = node_page(v->n, (a - v->a + v->off) / PG, true); if (!now) return SIGBUS; sv_mapped(v->n); if (now != old) pref(now); *p = now | 7 | nx; if (now != old) { inv(a); shoot(m); pput(old); } }
            else if (shared || *p & PTE_DEV || pcount(old) == 1) *p |= PTE_W;
            else { int q = box_need(may_sleep); if (q) return q < 0 ? 0 : q; u64 n = owned(palloc()); u64 c = 512; void *d = P2V(n), *s = P2V(old); __asm__ volatile("rep movsq" : "+D"(d), "+S"(s), "+c"(c) : : "memory"); *p = n | 7 | nx; inv(a); shoot(m); pput(old); } }
        inv(a); return 0;
    }
    if (v->phys) { *p = ((v->phys & ~3ul) + (a - v->a)) | 7 | (v->phys & 1 ? 0 : v->phys & 2 ? 0x18 : 8) | nx | PTE_DEV;      /* lowest bit: plain memory, not a device; the next: each access at once */ m->rss++; return 0; }
    if ((!v->n || write) && !v->phys) { int q = box_need(may_sleep); if (q) return q < 0 ? 0 : q; }
    if (!v->n) { *p = owned(pallocz()) | 5 | (v->prot & PROT_W ? PTE_W : 0) | nx; m->rss++; return 0; }
    u64 idx = (a - v->a + v->off) / PG; if (idx * PG >= UP(v->n->size, PG)) return SIGBUS;
    if (may_sleep && node_img(v->n, idx) && !img_has(v->n->base + idx)) { /* from the disc: others run meanwhile, and then the program tries again */
        Node *n = node_get(v->n); img_fetch(n->base + idx, n->base, n->base + UP(n->basesz, PG) / PG); node_put(n); return 0; }
    if (shared && mem_free < mem_spare() && !node_page(v->n, idx, false) && !mem_want(mem_spare())) return SIGBUS;      /* a new page of a file */
    u64 f = node_page(v->n, idx, shared && write);
    if (shared && write) sv_mapped(v->n);
    if (write && !shared) { u64 n; if (f) { n = palloc(); memcpy(P2V(n), P2V(f), PG); } else n = pallocz(); *p = owned(n) | 7 | nx; m->rss++; return 0; }
    if (!f) { f = node_page(v->n, idx, true); if (!f) return SIGBUS; }
    pref(f); *p = f | 5 | nx | (shared && write ? PTE_W : 0) | (node_img(v->n, idx) ? PTE_IMG : 0); m->rss++;
    /* neighbours that are already in memory come along: saves most faults of a program start */
    if (!shared) { u64 lo = MAX(v->a, DOWN(a, 16 * PG)), hi = MIN(v->e, DOWN(a, 16 * PG) + 16 * PG); u64 *t = p - (a >> 12 & 511);
        for (u64 x = lo; x < hi; x += PG) { u64 *q = &t[x >> 12 & 511]; if (*q & 1) continue; u64 j = (x - v->a + v->off) / PG; if (j * PG >= UP(v->n->size, PG)) break; bool im = node_img(v->n, j); if (im && !img_has(v->n->base + j)) continue; u64 g = node_page(v->n, j, false); if (g) { pref(g); *q = g | 5 | nx | (im ? PTE_IMG : 0); m->rss++; } } }
    return 0;
}
/* A program that already runs comes into a box: what it holds alone now counts there. Pages of the image do not, they can be read again. */
u64 mm_own(Mm *m, u8 id) {
    u64 k = 0; u64 *a = P2V(m->cr3); for (int i = 0; i < 256; i++) if (a[i] & 1) { u64 *b = P2V(ADDR(a[i])); for (int j = 0; j < 512; j++) if (b[j] & 1) { u64 *c = P2V(ADDR(b[j])); for (int l = 0; l < 512; l++) if (c[l] & 1) { u64 *t = P2V(ADDR(c[l]));
        for (int z = 0; z < 512; z++) { u64 e = t[z], f = ADDR(e) / PG; if (!(e & 1) || e & (PTE_DEV | PTE_IMG) || f >= nframes || refs[f] == FIXED || own[f] == id) continue; if (own[f]) box_free_frame(own[f]); own[f] = id; k++; } } } }
    return k;
}
Mm *mm_fork(Mm *o) {
    Mm *m = mm_new(); u64 cr = m->cr3; *m = *o; m->cr3 = cr; m->ref = 1; m->cap = m->nv = o->nv; m->v = kmalloc((size_t)MAX(o->nv, 1) * sizeof(Vma)); memcpy(m->v, o->v, (size_t)o->nv * sizeof(Vma)); m->rss = 0;
    for (int i = 0; i < o->nv; i++) {
        Vma *v = &o->v[i]; if (v->n) node_get(v->n);
        bool shared = v->flags & MAP_SHARED; if (v->n && (shared || !(v->prot & PROT_W))) { bool dirty = false; if (!shared) dirty = true; if (!dirty) continue; } /* shared file pages fault in again */
        for (u64 a = v->a; a < v->e;) {
            u64 nx_; u64 *p = look(o, a, &nx_); if (!p) { a = nx_; continue; }
            u64 end = MIN(v->e, DOWN(a + (1ul << 21), 1ul << 21)); u64 *q = NULL;
            for (; a < end; a += PG, p++) { if (!(*p & 1)) continue; if (!q) q = pte(m, a, true) - (a >> 12 & 511); if (!shared) *p &= ~(u64)PTE_W; if (!(*p & PTE_DEV)) pref(ADDR(*p)); q[a >> 12 & 511] = *p; m->rss++; }
        }
    }
    if (o->cr3 == active) reload(); shoot(o);
    return m;
}
void mm_put(Mm *m) {
    if (!m || --m->ref) return;
    for (int i = 0; i < m->nv; i++) { clear(m, m->v[i].a, m->v[i].e, true); if (m->v[i].n) node_put(m->v[i].n); }
    u64 *a = P2V(m->cr3); for (int i = 0; i < 256; i++) if (a[i] & 1) { u64 *b = P2V(ADDR(a[i])); for (int j = 0; j < 512; j++) if (b[j] & 1) { u64 *c = P2V(ADDR(b[j])); for (int k = 0; k < 512; k++) if (c[k] & 1) pput(ADDR(c[k])); pput(ADDR(b[j])); } pput(ADDR(a[i])); }
    if (active == m->cr3) mm_use(NULL);
    pput(m->cr3); kfree(m->v); kfree(m);
}
i64 mm_remap(Mm *m, u64 a, u64 olen, u64 nlen, u32 fl, u64 want) {
    if (a & (PG - 1) || !nlen) return -EINVAL;
    if (olen > USER_END || nlen > USER_END) return -EINVAL; if (!roomy(m, RANGES)) return -ENOMEM;
    olen = UP(olen, PG); nlen = UP(nlen, PG); Vma *v = vma_at(m, a); if (!v) return -EFAULT;
    if (olen > v->e - a) return -EFAULT; if (v->phys && nlen > olen) return -EFAULT;      /* a device ends where it ends: behind it is the memory of others */
    if (fl & 2 && (want & (PG - 1) || want > USER_END - nlen || (want < a + olen && a < want + nlen))) return -EINVAL;
    if (!(fl & 2)) { if (nlen <= olen) { if (nlen < olen) mm_unmap(m, a + nlen, olen - nlen); return (i64)a; }
        int i = find(m, a); if (a + olen == v->e && v->e <= USER_END - (nlen - olen) && (i + 1 == m->nv || m->v[i + 1].a >= a + nlen)) { v->e = a + nlen; return (i64)a; }
        if (!(fl & 1)) return -ENOMEM; }
    Vma o = *v; i64 n = mm_map(m, fl & 2 ? want : 0, nlen, o.prot, o.flags | (fl & 2 ? MAP_FIXED : 0), o.n, o.off + (a - o.a), o.phys ? o.phys + (a - o.a) : 0); if (n < 0) return n;
    for (u64 x = a, z = a + MIN(olen, nlen); (x = mm_next(m, x, z)) < z; x += PG) { u64 *p = pte(m, x, false); u64 e = *p; *p = 0; *pte(m, (u64)n + (x - a), true) = e; inv(x); } /* pages move, bytes do not */
    if (olen) mm_unmap(m, a, olen);
    return n;
}
/* ---- to and from programs ---- */
int ucopy(void *, const void *, size_t); i64 ustr(char *, const void *, size_t);
bool user_ok(const void *p, size_t n) { return (u64)p < USER_END && n <= USER_END - (u64)p; }
int copy_in(void *k, const void *u, size_t n) { return user_ok(u, n) ? ucopy(k, u, n) : -EFAULT; }
int copy_out(void *u, const void *k, size_t n) { return user_ok(u, n) ? ucopy(u, k, n) : -EFAULT; }
i64 str_in(char *k, const void *u, size_t max) { if (!user_ok(u, 1)) return -EFAULT; return ustr(k, u, MIN(max, USER_END - (u64)u)); }
/* Tables of the firmware lie in memory we do not hand out, which may not be visible yet. */
void *see(u64 phys, u64 len); void *see(u64 phys, u64 len) { for (u64 a = DOWN(phys, 2ul << 20); a < phys + len; a += 2ul << 20) { u64 v = a + PHYS, *pd = step(step(pml4, v >> 39 & 511, 3), v >> 30 & 511, 3); if (!(pd[v >> 21 & 511] & 1)) { pd[v >> 21 & 511] = a | 0x83 | PTE_NX; __asm__ volatile("invlpg (%0)" : : "r"(v)); } } return P2V(phys); }
/* Makes device memory visible to the kernel, write combining. */
static void map_big(u64 phys, u64 len, u64 fl) { for (u64 a = DOWN(phys, 2ul << 20); a < phys + len; a += 2ul << 20) { u64 v = a + PHYS; u64 *pd = step(step(pml4, v >> 39 & 511, 3), v >> 30 & 511, 3); pd[v >> 21 & 511] = a | 0x83 | fl | PTE_NX; __asm__ volatile("invlpg (%0)" : : "r"(v)); } }
void map_dev(u64 phys, u64 len) { map_big(phys, len, 8); }           /* the screen: writes may gather */
void map_regs(u64 phys, u64 len) { map_big(phys, len, 0x18); }     /* registers: each access at once */
