/* Program loader: ELF, #! scripts, dynamic loader, start stack. */
#include "k.h"
typedef struct { u8 id[16]; u16 type, mach; u32 ver; u64 entry, phoff, shoff; u32 flags; u16 ehsize, phes, phn, shes, shn, shx; } Eh;
typedef struct { u32 type, flags; u64 off, va, pa, fsz, msz, align; } Ph;
static i64 load(Mm *m, Node *n, Eh *h, u64 bias, u64 *phva, u64 *end, u64 *base) {
    Ph ph[32]; if (h->phn > 32 || h->phes != sizeof(Ph) || node_read(n, ph, h->phn * sizeof(Ph), h->phoff, false) != (i64)(h->phn * sizeof(Ph))) return -ENOEXEC;
    u64 lo = ~0ul, hi = 0; for (int i = 0; i < h->phn; i++) if (ph[i].type == 1) { lo = MIN(lo, DOWN(ph[i].va, PG)); hi = MAX(hi, UP(ph[i].va + ph[i].msz, PG)); }
    if (lo >= hi || hi > USER_END) return -ENOEXEC;
    if (h->type == 3 && !bias) { i64 a = mm_map(m, 0, hi - lo, 0, MAP_PRIVATE | MAP_ANON, NULL, 0, 0); if (a < 0) return a; bias = (u64)a - lo; } else if (h->type == 2) bias = 0;
    for (int i = 0; i < h->phn; i++) {
        Ph *p = &ph[i]; if (p->type != 1) continue;
        u32 pr = (p->flags & 4 ? PROT_R : 0) | (p->flags & 2 ? PROT_W : 0) | (p->flags & 1 ? PROT_X : 0); u64 a = DOWN(p->va, PG) + bias, d = p->va & (PG - 1), fe = p->va + bias + p->fsz, me = p->va + bias + p->msz;
        if ((p->off & (PG - 1)) != d) return -ENOEXEC;
        if (p->fsz) { i64 r = mm_map(m, a, d + p->fsz, pr, MAP_PRIVATE | MAP_FIXED, n, p->off - d, 0); if (r < 0) return r; }
        u64 bs = p->fsz ? UP(fe, PG) : a; if (UP(me, PG) > bs) { i64 r = mm_map(m, bs, UP(me, PG) - bs, pr, MAP_PRIVATE | MAP_FIXED | MAP_ANON, NULL, 0, 0); if (r < 0) return r; }
        if (p->msz > p->fsz && p->fsz && fe & (PG - 1) && pr & PROT_W) { static const u8 z[PG]; copy_out((void *)fe, z, UP(fe, PG) - fe); }
        if (h->phoff >= p->off && h->phoff < p->off + p->fsz) *phva = h->phoff - p->off + p->va + bias;
    }
    *end = hi + bias; *base = bias; return (i64)(h->entry + bias);
}
void vfork_done(Thread *);
i64 do_exec(const char *path, char **argv, char **envp, Regs *r) {
    char inter[256]; char *name = kstrdup(path), *extra[8]; int nx = 0; i64 e = -ENOEXEC; Node *n = NULL; Eh h;
    for (int depth = 0;; depth++) {
        e = walk(-100, name, true, &n, NULL, NULL); if (e) goto out;
        if ((n->mode & S_FMT) != S_REG || !may(n, 1)) { e = -EACCES; goto out; }
        char b[256]; memset(b, 0, sizeof b); i64 k = node_read(n, b, 255, 0, false); if (k < 2) { e = -ENOEXEC; goto out; }
        if (b[0] != '#' || b[1] != '!') { memcpy(&h, b, sizeof h); break; }
        if (depth > 3) { e = -ELOOP; goto out; }
        char *nl = strchr(b, '\n'); if (nl) *nl = 0; char *s = b + 2; while (*s == ' ' || *s == '\t') s++; char *a = s; while (*a && *a != ' ' && *a != '\t') a++; if (*a) { *a++ = 0; while (*a == ' ' || *a == '\t') a++; size_t l = strlen(a); while (l && (a[l - 1] == ' ' || a[l - 1] == '\t')) a[--l] = 0; }
        for (int i = nx; i > 0; i--) extra[i + (*a ? 1 : 0)] = extra[i - 1];
        /* interpreter [argument] script, before the arguments after argv[0] */
        if (nx == 0) { extra[0] = kstrdup(s); nx = 1; if (*a) extra[nx++] = kstrdup(a); extra[nx++] = kstrdup(name); } else { extra[0] = kstrdup(s); nx++; if (*a) { extra[1] = kstrdup(a); nx++; } }
        kfree(name); name = kstrdup(s); node_put(n); n = NULL;
    }
    if (memcmp(h.id, "\177ELF\2\1", 6) || h.mach != 62 || (h.type != 2 && h.type != 3)) { e = -ENOEXEC; goto out; }
    { Ph ph[32]; memset(ph, 0, sizeof ph); inter[0] = 0; if (h.phn > 32 || node_read(n, ph, h.phn * sizeof(Ph), h.phoff, false) < 0) { e = -ENOEXEC; goto out; } for (int i = 0; i < h.phn; i++) if (ph[i].type == 3 && ph[i].fsz < 256) { node_read(n, inter, ph[i].fsz, ph[i].off, false); inter[ph[i].fsz] = 0; } }
    Node *in = NULL; Eh ih; if (inter[0]) { e = walk(-100, inter, true, &in, NULL, NULL); if (e) goto out; if (node_read(in, &ih, sizeof ih, 0, false) != sizeof ih) { node_put(in); e = -ENOEXEC; goto out; } }
    /* past here the old program is gone: other threads end first */
    Proc *p = cur->p; if (cur->killed) { if (in) node_put(in); e = -EINTR; goto out; }      /* another thread was first, with a program of its own */
    if (p->nthreads > 1) { EACH(i, &p->threads) { Thread *t = OF(i, Thread, inproc); if (t != cur) { t->killed = true; if (t->state == T_STOP) t->state = T_SLEEP; wake_t(t); poke(t); } } while (p->nthreads > 1) yield(); ldel(&cur->hash); cur->tid = p->pid; extern void rehash(Thread *); rehash(cur); }
    Mm *m = mm_new(), *old = p->mm; p->mm = m; mm_use(m); vfork_done(cur); mm_put(old);
    u64 phva = 0, end = 0, base = 0, x1 = 0, x2 = 0, ibase = 0; u64 slide = (rnd() & 0xffffff) * PG; m->hint = 0x7f0000000000 + slide; u64 top = 0x7ffffff00000 - (rnd() & 0x3fffff) * PG; m->stack_lo = top - (64ul << 20);
    mm_map(m, top - 0x21000, 0x21000, PROT_R | PROT_W, MAP_PRIVATE | MAP_FIXED | MAP_GROWSDOWN, NULL, 0, 0);
    i64 ent = load(m, n, &h, h.type == 3 ? 0x555555554000 + (rnd() & 0xffff) * PG : 0, &phva, &end, &base), go = ent; if (ent < 0) { if (in) node_put(in); goto dead; }
    if (in) { go = load(m, in, &ih, 0, &x1, &x2, &ibase); node_put(in); if (go < 0) goto dead; }
    m->brk0 = m->brk = UP(end, PG) + (rnd() & 0xfff) * PG; u64 sp = top - 16 - (rnd() & 0xff0); int argc = 0, envc = 0; while (envp && envp[envc]) envc++; while (argv && argv[argc]) argc++;
    int skip = nx && argc ? 1 : 0, tot = nx + argc - skip; u64 *pt = kmalloc_try((size_t)(tot + envc + 1) * 8); if (!pt) goto dead;
#define PUSHS(s) ({ size_t _l = strlen(s) + 1; sp -= _l; if (copy_out((void *)sp, s, _l)) goto dead2; sp; })
    u64 fnp = PUSHS(name); m->env1 = sp; for (int i = envc; i-- > 0;) pt[tot + i] = PUSHS(envp[i]); m->env0 = m->arg1 = sp; for (int i = tot; i-- > 0;) pt[i] = PUSHS(i < nx ? extra[i] : argv[i - nx + skip]); m->arg0 = sp;
    u64 plat = PUSHS("x86_64"); sp = DOWN(sp - 16, 16); u64 rn[2] = { rnd(), rnd() }; copy_out((void *)sp, rn, 16); u64 rnp = sp; u32 ca, cb, cc, cd; cpuid(1, 0, &ca, &cb, &cc, &cd);
    u64 aux[] = { 3, phva, 4, 56, 5, h.phn, 6, PG, 7, ibase, 8, 0, 9, (u64)ent, 11, p->uid, 12, p->euid, 13, p->gid, 14, p->egid, 15, plat, 16, cd, 17, 100, 23, 0, 25, rnp, 26, 0, 31, fnp, 51, 2048, 0, 0 };
    u64 words = 1 + (u64)tot + 1 + (u64)envc + 1 + NEL(aux); sp = DOWN(sp, 16) - UP(words * 8, 16); u64 q = sp, z = 0, c = (u64)tot; PUT(q, c); q += 8; copy_out((void *)q, pt, (size_t)tot * 8); q += (u64)tot * 8; PUT(q, z); q += 8; copy_out((void *)q, pt + tot, (size_t)envc * 8); q += (u64)envc * 8; PUT(q, z); q += 8; copy_out((void *)q, aux, sizeof aux); kfree(pt);
    for (int i = 0; i < p->fd->n; i++) if (p->fd->f[i] && p->fd->cloexec[i]) { if (p->fd->ref > 1) { Fdt *nf = fdt_copy(p->fd); fdt_put(p->fd); p->fd = nf; } fd_close(i); }
    if (p->sh->ref > 1) { Sighand *s = kmalloc(sizeof *s); *s = *p->sh; s->ref = 1; p->sh->ref--; p->sh = s; }
    for (int i = 1; i < 65; i++) if (p->sh->a[i].h != 1) p->sh->a[i] = (Sigact){ 0 };
    cur->altsz = 0; cur->clear_tid = 0; cur->robust = 0; seg_reset(); cur->fs = cur->gs = 0; wrmsr(0xc0000100, 0); wrmsr(0xc0000102, 0);
    memset(cur->fpu, 0, fpu_size); *(u16 *)cur->fpu = 0x37f; *(u32 *)((u8 *)cur->fpu + 24) = 0x1f80; fpu_load(cur);
    { const char *b = strrchr(path, '/'); b = b ? b + 1 : path; memset(p->comm, 0, 16); memcpy(p->comm, b, MIN(strlen(b), 15ul)); memcpy(cur->comm, p->comm, 16); char buf[512]; char *fp = node_path(n, buf, sizeof buf); kfree(p->exe); p->exe = kstrdup(fp ? fp : name); p->execed = true; p->keep = false; if (p->euid) p->caps = false;      /* the power of root ends with the program that was given it */ }
    memset(r, 0, sizeof *r); r->rip = (u64)go; r->rsp = sp; r->cs = 0x33; r->ss = 0x2b; r->flags = 0x202; e = 0; goto out;
dead2: kfree(pt);
dead: proc_exit(SIGKILL, true);
out: if (n) node_put(n); kfree(name); for (int i = 0; i < nx; i++) kfree(extra[i]); return e;
}
