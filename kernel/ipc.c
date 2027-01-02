/* How programs talk and wait: pipes, sockets inside the machine, event files, epoll, futex. */
#include "k.h"
int poll_sleep(u64 deadline);
void poll_on(PollCtx *c, Wq *q) { if (!c) return; if (c->n == c->cap) { int n = c->cap ? c->cap * 2 : c->ep ? 2 : 32; Went *e = kmalloc((size_t)n * sizeof *e); /* entries are linked: move them by hand */
        for (int i = 0; i < c->n; i++) { e[i] = c->e[i]; e[i].l.n->p = &e[i].l; e[i].l.p->n = &e[i].l; } kfree(c->e); c->e = e; c->cap = n; } Went *w = &c->e[c->n++]; w->t = cur; w->hit = &c->hit; w->ep = c->ep; laddt(&q->l, &w->l); }
static void poll_off(PollCtx *c) { for (int i = 0; i < c->n; i++) ldel(&c->e[i].l); c->n = 0; }
static void poll_end(PollCtx *c) { poll_off(c); kfree(c->e); c->e = NULL; }
int poll_file(File *f, PollCtx *c) { if (!f->ops || !f->ops->poll) return POLLIN | POLLOUT | POLLRDNORM | POLLWRNORM; return f->ops->poll(f, c); }
static int poll_wait(PollCtx *c, u64 dl) { if (c->hit) { c->hit = false; return 0; } return poll_sleep(dl); }

typedef struct { i32 fd; i16 ev, re; } Pfd;
i64 sys_poll_core(void *ufds, u64 n, u64 dl) { /* dl: 0 for ever, 1 no waiting */
    if (n > 65536) return -EINVAL;
    Pfd small[32], *p = n > 32 ? kmalloc_try(n * sizeof *p) : small; if (!p) return -ENOMEM; if (copy_in(p, ufds, n * sizeof *p)) { if (p != small) kfree(p); return -EFAULT; }
    PollCtx c = { 0 }; i64 r = 0; bool first = true;
    for (;;) {
        r = 0; for (u64 i = 0; i < n; i++) { p[i].re = 0; if (p[i].fd < 0) continue; File *f = fd_file(p[i].fd); if (!f) { p[i].re = POLLNVAL; r++; continue; } int m = poll_file(f, first && dl != 1 ? &c : NULL) & (p[i].ev | POLLERR | POLLHUP); if (m) { p[i].re = (i16)m; r++; } }
        first = false; if (r || dl == 1) break;
        int e = poll_wait(&c, dl); if (e == -EINTR) { r = -EINTR; break; } if (e == -ETIMEDOUT) break;
    }
    poll_end(&c); if (r >= 0 && copy_out(ufds, p, n * sizeof *p)) r = -EFAULT;
    if (p != small) kfree(p);
    return r;
}
i64 do_select(int n, u64 ur, u64 uw, u64 ux, u64 dl) {
    u64 in[3][16], out[3][16]; u64 u[3] = { ur, uw, ux }; if (n < 0 || n > 1024) return -EINVAL; size_t by = (size_t)(n + 63) / 64 * 8; memset(in, 0, sizeof in); for (int k = 0; k < 3; k++) if (u[k] && copy_in(in[k], (void *)u[k], by)) return -EFAULT;
    PollCtx c = { 0 }; i64 r; bool first = true;
    for (;;) { r = 0; memset(out, 0, sizeof out); for (int i = 0; i < n; i++) { u64 b = 1ul << i % 64; int w = i / 64; if (!((in[0][w] | in[1][w] | in[2][w]) & b)) continue; File *f = fd_file(i); if (!f) { poll_end(&c); return -EBADF; } int m = poll_file(f, first && dl != 1 ? &c : NULL); if (in[0][w] & b && m & (POLLIN | POLLHUP | POLLERR)) { out[0][w] |= b; r++; } if (in[1][w] & b && m & (POLLOUT | POLLERR)) { out[1][w] |= b; r++; } if (in[2][w] & b && m & POLLPRI) { out[2][w] |= b; r++; } }
        first = false; if (r || dl == 1) break; int e = poll_wait(&c, dl); if (e == -EINTR) { r = -EINTR; break; } if (e == -ETIMEDOUT) break; }
    poll_end(&c); if (r >= 0) for (int k = 0; k < 3; k++) if (u[k] && copy_out((void *)u[k], out[k], by)) return -EFAULT;
    return r;
}
/* ---- epoll ----
 * Each watched file is in one of two states. Ready: on the short list that epoll_wait looks at. Armed: linked to the
 * queues of the file, whose next wake puts it on that list. So waiting costs as much as there is news, not files. */
typedef struct Ep Ep; typedef struct Epi { List l, fl, rl; File *f; int fd; u32 ev; u64 data; Ep *ep; bool ready; PollCtx c; } Epi;
struct Ep { List items, ready; Wq wq; File *self; }; static const Ops ep_ops;
void ep_hit(Epi *x) { if (x->ready) return; x->ready = true; laddt(&x->ep->ready, &x->rl); wq_wake(&x->ep->wq); }
static void ep_calm(Epi *x) { if (x->ready) { x->ready = false; ldel(&x->rl); } }
static int ep_look(Epi *x, bool take) { /* what the file has now; armed again when that is nothing */
    u32 want = x->ev | POLLERR | POLLHUP; poll_off(&x->c); int m;
    if (!(x->ev & 1u << 31)) { m = poll_file(x->f, NULL) & (int)want; if (m) return m; ep_calm(x); x->c.ep = x; return poll_file(x->f, &x->c) & (int)want; }
    if (!take) return poll_file(x->f, NULL) & (int)want;
    ep_calm(x); x->c.ep = x; return poll_file(x->f, &x->c) & (int)want;                                                /* edges: told once for each wake */
}
static int ep_scan(Ep *e, u8 *u, int max, i64 *err) {
    int k = 0; List hit; li(&hit);
    while (k < max && !lempty(&e->ready)) { Epi *x = OF(e->ready.n, Epi, rl); int m = ep_look(x, true); if (!m) { ep_calm(x); continue; }
        struct __attribute__((packed)) { u32 e; u64 d; } o = { (u32)m, x->data }; if (copy_out(u + k * 12, &o, 12)) { *err = -EFAULT; break; } k++;
        if (x->ev & 1u << 30) { ep_calm(x); poll_off(&x->c); } else if (x->ready) { ldel(&x->rl); laddt(&hit, &x->rl); } }
    while (!lempty(&hit)) { List *i = hit.n; ldel(i); laddt(&e->ready, i); }     /* those that had their turn go to the end */
    return k;
}
static int ep_poll(File *f, PollCtx *c) { Ep *e = f->priv; poll_on(c, &e->wq); int r = 0; EACH(i, &e->ready) { Epi *x = OF(i, Epi, rl); if (ep_look(x, false)) r = POLLIN | POLLRDNORM; } return r; }
static void epi_free(Epi *x) { ep_calm(x); poll_end(&x->c); ldel(&x->l); ldel(&x->fl); kfree(x); }
static void ep_close(File *f) { Ep *e = f->priv; EACH(i, &e->items) epi_free(OF(i, Epi, l)); wq_free(&e->wq); kfree(e); }
static const Ops ep_ops = { .close = ep_close, .poll = ep_poll };
void epoll_forget(File *f) { if (!f->watched) return; EACH(i, &f->eps) epi_free(OF(i, Epi, fl)); f->watched = false; }
i64 ep_create(int fl) { Ep *e = kzalloc(sizeof *e); li(&e->items); li(&e->ready); wq_init(&e->wq); File *f = e->self = file_new(&ep_ops, e, O_RDWR); int r = fd_add(f, fl & O_CLOEXEC, 0); if (r < 0) file_put(f); return r; }
/* An epoll that watches another: not in a circle, and at most five deep, or looking at one would never end. */
static int ep_deep(File *f, File *not, int *left) { if (f == not || --*left < 0) return 99; int m = 0; EACH(i, &((Ep *)f->priv)->items) { Epi *x = OF(i, Epi, l); if (x->f->ops == &ep_ops) m = MAX(m, ep_deep(x->f, not, left)); if (m > 5) break; } return m + 1; }
static int ep_high(File *f, int *left) { if (--*left < 0) return 99; int m = 0; if (f->watched) EACH(i, &f->eps) { m = MAX(m, ep_high(OF(i, Epi, fl)->ep->self, left)); if (m > 5) break; } return m + 1; }
i64 ep_ctl(int efd, int op, int fd, u64 uev) {
    File *g = fd_file(efd), *f = fd_file(fd); if (!g || !f) return -EBADF; if (g->ops != &ep_ops || f == g) return -EINVAL; if (!f->ops || !f->ops->poll) return -EPERM; Ep *e = g->priv; struct __attribute__((packed)) { u32 e; u64 d; } v = { 0 }; if (op != 2 && GET(v, uev)) return -EFAULT;
    Epi *x = NULL; if (!f->watched) { f->watched = true; li(&f->eps); } EACH(i, &f->eps) { Epi *y = OF(i, Epi, fl); if (y->ep == e && y->fd == fd) x = y; } if (op == 1) { if (x) return -EEXIST; if (f->ops == &ep_ops) { int left = 1000; if (ep_deep(f, g, &left) + ep_high(g, &left) > 5) return -ELOOP; } x = kzalloc(sizeof *x); x->f = f; x->fd = fd; x->ep = e; laddt(&e->items, &x->l); laddt(&f->eps, &x->fl); } else if (!x) return -ENOENT;
    if (op == 2) { epi_free(x); return 0; } x->ev = v.e; x->data = v.d; poll_off(&x->c); ep_hit(x); return 0;
}
i64 ep_wait(int efd, u64 u, int max, u64 dl) {
    File *g = fd_file(efd); if (!g) return -EBADF; if (g->ops != &ep_ops || max < 1) return -EINVAL; if (!user_ok((void *)u, (size_t)max * 12)) return -EFAULT; Ep *e = g->priv; i64 err = 0, r;
    file_get(g); for (;;) { int k = ep_scan(e, (u8 *)u, max, &err); if (err || k || dl == 1) { r = err ? err : k; break; } int z = wq_sleep(&e->wq, dl, true); if (z == -EINTR) { r = -EINTR; break; } if (z == -ETIMEDOUT) { k = ep_scan(e, (u8 *)u, max, &err); r = err ? err : k; break; } }
    file_put(g); return r;
}

/* ---- pipes ---- */
enum { PIPE = 65536 }; typedef struct { u8 *b; u32 r, n; int rd, wr; Wq wq; u64 act; int ref; u32 cap; } Pipe;
static Pipe *pipe_new(void) { Pipe *p = kzalloc(sizeof *p); wq_init(&p->wq); p->cap = PIPE; return p; }
static i64 pp_read(File *f, void *u, size_t n, u64 *pos) { (void)pos; Pipe *p = f->priv; if (!n) return 0; while (!p->n) { if (!p->wr) return 0; if (f->flags & O_NONBLOCK) return -EAGAIN; if (wq_sleep(&p->wq, 0, true) == -EINTR) return -ERESTART; } bool full = p->n + PG >= p->cap; size_t d = 0; while (d < n && p->n) { u32 k = (u32)MIN((u64)MIN(p->n, PIPE - p->r), n - d); if (copy_out((u8 *)u + d, p->b + p->r, k)) return d ? (i64)d : -EFAULT; p->r = (p->r + k) % PIPE; p->n -= k; d += k; } p->act++; if (full || !p->n) wq_wake(&p->wq); return (i64)d; }
static i64 pp_write(File *f, const void *u, size_t n, u64 *pos) {
    (void)pos; Pipe *p = f->priv; size_t d = 0; if (!p->b) { p->b = P2V(pcontig(PIPE / PG)); }
    while (d < n) { if (!p->rd) { sig_send(cur->p, SIGPIPE, NULL); return d ? (i64)d : -EPIPE; } u32 room = p->cap > p->n ? p->cap - p->n : 0; if (!room || (n <= PG && room < n)) { if (f->flags & O_NONBLOCK) return d ? (i64)d : -EAGAIN; if (wq_sleep(&p->wq, 0, true) == -EINTR) return d ? (i64)d : -ERESTART; continue; } u32 w = (p->r + p->n) % PIPE, k = (u32)MIN((u64)MIN(room, PIPE - w), n - d); if (copy_in(p->b + w, (const u8 *)u + d, k)) return d ? (i64)d : -EFAULT; p->n += k; d += k; p->act++; wq_wake(&p->wq); }
    return (i64)d;
}
static int pp_poll(File *f, PollCtx *c) { Pipe *p = f->priv; poll_on(c, &p->wq); int r = 0; if ((f->flags & O_ACC) != O_WRONLY) r |= (p->n ? POLLIN | POLLRDNORM : 0) | (!p->wr ? POLLHUP : 0); if (f->flags & O_ACC) r |= (p->n + PG <= p->cap ? POLLOUT | POLLWRNORM : 0) | (!p->rd ? POLLERR : 0); return r; }
static void pipe_free(Pipe *p) { if (p->b) for (u32 i = 0; i < PIPE / PG; i++) pput(V2P(p->b) + i * PG); wq_free(&p->wq), kfree(p); }
static void pp_close(File *f) { Pipe *p = f->priv; u32 a = f->flags & O_ACC; if (a != O_WRONLY) p->rd--; if (a) p->wr--; wq_wake(&p->wq); if (!p->rd && !p->wr && !p->ref) pipe_free(p); }
static i64 pp_ioctl(File *f, u32 c, u64 a) { Pipe *p = f->priv; if (c == 0x541b) { i32 v = (i32)p->n; return PUT(a, v); } return -ENOTTY; }
static const Ops pipe_ops = { NULL, pp_close, pp_read, pp_write, pp_poll, pp_ioctl, NULL };
i64 pipe_size(File *f, int cmd, u64 a) { if (f->ops != &pipe_ops) return -EBADF; Pipe *p = f->priv; if (cmd == 1031) { u32 c = PG; while (c < a && c < PIPE) c *= 2; if (c < p->n) return -EBUSY; p->cap = c; wq_wake(&p->wq); } return p->cap; }
i64 do_pipe(u64 u, int fl) { Pipe *p = pipe_new(); p->rd = p->wr = 1; File *r = file_new(&pipe_ops, p, (u32)(fl & O_NONBLOCK)), *w = file_new(&pipe_ops, p, O_WRONLY | (u32)(fl & O_NONBLOCK)); r->n = node_new(S_FIFO | 0600); w->n = node_get(r->n); int v[2]; v[0] = fd_add(r, fl & O_CLOEXEC, 0); if (v[0] < 0) { file_put(r); file_put(w); return v[0]; } v[1] = fd_add(w, fl & O_CLOEXEC, 0); if (v[1] < 0) { fd_close(v[0]); file_put(w); return v[1]; } return PUT(u, v); }
i64 fifo_open(File *f) { Pipe *p = f->n->priv; if (!p) { p = f->n->priv = pipe_new(); p->ref = 1; } f->ops = &pipe_ops; f->priv = p; u32 a = f->flags & O_ACC; if (a == O_WRONLY && f->flags & O_NONBLOCK && !p->rd) { f->ops = NULL; return -ENXIO; } if (a != O_WRONLY) p->rd++; if (a) p->wr++; p->act++; wq_wake(&p->wq); while (!(f->flags & O_NONBLOCK) && a != O_RDWR && (a ? !p->rd : !p->wr)) if (wq_sleep(&p->wq, 0, true) == -EINTR) return -EINTR; return 0; }

/* ---- sockets inside the machine ---- */
#include "sock.h"
List socks; 
Sock *sk_new(int type) { Sock *s = kzalloc(sizeof *s); s->type = type; s->fam = 1; s->ref = 1; li(&s->q); li(&s->pend); li(&s->pl); wq_init(&s->wq); laddt(&socks, &s->all); s->cred[0] = cur->p->pid; s->cred[1] = (i32)cur->p->euid; s->cred[2] = (i32)cur->p->egid; return s; }
/* A socket may wait in the queue of a socket that waits in the queue of ...: they go one after the other, not each inside the other. */
void msg_free(Msg *m) { kfree(m->name); m->name = NULL; if (!m->nf) { kfree(m); return; } static List dead; static bool busy; if (!dead.n) li(&dead); laddt(&dead, &m->l); if (busy) return; busy = true; while (!lempty(&dead)) { m = OF(dead.n, Msg, l); ldel(&m->l); for (u32 i = 0; i < m->nf; i++) file_put(m->f[i]); kfree(m); } busy = false; }
static bool full(Sock *to, size_t n) { return to->qn >= SOCKMSG || (to->type == 1 ? to->qlen >= SOCKBUF : to->qlen + n > SOCKBUF); }
static void unq(Sock *s, Msg *m) { ldel(&m->l); s->qn--; }
void sk_put(Sock *s) { if (--s->ref) return; EACH(i, &s->q) { Msg *m = OF(i, Msg, l); ldel(&m->l); msg_free(m); } ldel(&s->all); if (s->node) { s->node->priv = NULL; node_put(s->node); } kfree(s->name); wq_free(&s->wq), kfree(s); }
void unix_node_gone(Node *n) { if ((n->mode & S_FMT) == S_FIFO && n->priv) { Pipe *p = n->priv; p->ref = 0; if (!p->rd && !p->wr) pipe_free(p); } }
static void sk_close(File *f) { Sock *s = f->priv; s->closed = true; EACH(i, &s->pend) { Sock *c = OF(i, Sock, pl); ldel(&c->pl); if (c->peer) { c->peer->err = ECONNRESET; c->peer->peer = NULL; wq_wake(&c->peer->wq); sk_put(c); c->peer = NULL; } sk_put(c); } if (s->peer) { Sock *p = s->peer; s->peer = NULL; p->act++; wq_wake(&p->wq); if (p->peer == s) { p->peer = NULL; sk_put(s); } if (p->net) tcp_kick(p); sk_put(p); } if (s->dst) { sk_put(s->dst); s->dst = NULL; } wq_wake(&s->wq); sk_put(s); }
static bool gone(Sock *s) { return s->type != 2 && !s->peer; }
static i64 sk_push(Sock *to, Sock *from, Msg *m) { m->from = NULL; m->name = NULL; if (from->name && to->type == 2) { m->name = kmalloc(from->namelen); memcpy(m->name, from->name, from->namelen); m->nlen = from->namelen; } laddt(&to->q, &m->l); to->qn++; to->qlen += m->len; to->act++; wq_wake(&to->wq); if (to->net) tcp_kick(to); return 0; }
static Sock *target(Sock *s) { return s->type == 2 && !s->peer ? s->dst : s->peer; }
static i64 sk_send(File *f, Sock *s, Sock *to, const void *u, size_t n, File **fs, u32 nf, int fl) {
    size_t d = 0; if (s->type != 1 && n > SOCKBUF - 512) return -EMSGSIZE;
    do { if (s->err) { int e = s->err; s->err = 0; return -e; } if (s->connecting) { if (f->flags & O_NONBLOCK || fl & 0x40) return -EAGAIN; if (wq_sleep(&s->wq, 0, true) == -EINTR) return -ERESTART; continue; } if (!to) to = target(s); if (!to || s->shut_w || to->shut_r || to->closed) { if (s->type == 2) return to ? -ECONNREFUSED : -ENOTCONN; if (d) return (i64)d; if (!s->connected) return -ENOTCONN; if (!(fl & 0x4000)) sig_send(cur->p, SIGPIPE, NULL); return -EPIPE; }
        size_t room = to->qlen < SOCKBUF ? SOCKBUF - to->qlen : 0; if (full(to, n)) { if (f->flags & O_NONBLOCK || fl & 0x40) return d ? (i64)d : -EAGAIN; to->ref++; int z = wq_sleep(&to->wq, 0, true); bool dead = to->closed; sk_put(to); if (z == -EINTR) return d ? (i64)d : -ERESTART; if (s->type != 2 || to == s->dst) to = NULL; else if (dead) return -ECONNREFUSED; continue; }
        size_t k = MIN(n - d, room); if (s->type == 1) k = MIN(k, 32768ul); Msg *last = !lempty(&to->q) ? OF(to->q.p, Msg, l) : NULL;
        if (s->type == 1 && !nf && last && !last->nf && last->cred[0] == cur->p->pid && k && last->off == 0 && sizeof(Msg) + last->len + k <= ksize(last)) { if (copy_in(last->d + last->len, (const u8 *)u + d, k)) return -EFAULT; last->len += (u32)k; to->qlen += (u32)k; to->act++; wq_wake(&to->wq); if (to->net) { tcp_kick(to); cur->p->nbytes += k; } d += k; continue; } /* small writes share a block */
        Msg *m = kmalloc(sizeof *m + (s->type == 1 ? MAX(k, 512ul) : k)); m->len = (u32)k; m->off = 0; m->nf = 0; m->cred[0] = cur->p->pid; m->cred[1] = (i32)cur->p->euid; m->cred[2] = (i32)cur->p->egid; if (copy_in(m->d, (const u8 *)u + d, k)) { kfree(m); return -EFAULT; }
        for (u32 i = 0; i < nf; i++) m->f[m->nf++] = file_get(fs[i]);
        nf = 0; if (to->net) cur->p->nbytes += k; sk_push(to, s, m); d += k;
    } while (d < n); return (i64)d;
}
/* Takes bytes; files and sender come with the first block. */
/* What came from outside before or after the network was taken away does not reach the program. */
static void sieve(Sock *s) { if (s->fam != 2 || s->type != 2 || !cur->p->box || cur->p->box->net) return; EACH(i, &s->q) { Msg *m = OF(i, Msg, l); if (m->name && m->nlen >= 8 && (u8)m->name[4] != 127) { unq(s, m); s->qlen -= m->len; msg_free(m); cur->p->box->denied++; } } }
static i64 sk_recv(File *f, Sock *s, void *u, size_t n, int fl, Msg **anc, int *mfl) {
    sieve(s);
    if (s->listening) return -EINVAL;
    if (s->type != 2 && !s->connected && !s->peer) return -ENOTCONN;
    while (sieve(s), lempty(&s->q)) { if (s->err) { int e = s->err; s->err = 0; return -e; } if (gone(s) || s->shut_r) return 0; if (s->peer && s->peer->shut_w) return 0; if (f->flags & O_NONBLOCK || fl & 0x40) return -EAGAIN; if (wq_sleep(&s->wq, 0, true) == -EINTR) return -ERESTART; }
    size_t d = 0; bool peek = fl & 2; EACH(i, &s->q) { Msg *m = OF(i, Msg, l); if (d && m->nf) break; size_t k = MIN(n - d, (size_t)(m->len - m->off)); if (copy_out((u8 *)u + d, m->d + m->off, k)) return d ? (i64)d : -EFAULT; d += k;
        if (s->type != 1) { i64 r = fl & 0x20 ? (i64)(m->len) : (i64)d; if (d < m->len && mfl) *mfl |= 0x20; if (!peek && s->fam == 2 && m->name && m->nlen >= 8 && (u8)m->name[4] != 127) cur->p->nbytes += m->len; if (!peek) { unq(s, m); s->qlen -= m->len; if (anc) *anc = m; else msg_free(m); wq_wake(&s->wq); } return r; }
        if (peek) { if (d >= n) break; continue; } m->off += (u32)k; s->qlen -= (u32)k; bool had = m->nf; if (m->off == m->len) { unq(s, m); if (anc && !*anc) *anc = m; else msg_free(m); } else if (had && anc && !*anc) { Msg *c = kmalloc(sizeof *c); *c = *m; c->name = NULL; m->nf = 0; li(&c->l); *anc = c; } if (had || d >= n) break; }
    if (!peek) { wq_wake(&s->wq); if (s->peer && s->peer->net) { tcp_room(s->peer); cur->p->nbytes += d; } }
    if (d < n && fl & 0x100 && s->type == 1 && !peek && !gone(s)) { i64 r = sk_recv(f, s, (u8 *)u + d, n - d, fl, NULL, mfl); if (r > 0) d += (size_t)r; }
    return (i64)d;
}
static i64 sk_read(File *f, void *u, size_t n, u64 *p) { (void)p; return n ? sk_recv(f, f->priv, u, n, 0, NULL, NULL) : 0; } typedef struct { u64 b, n; } Iov; static i64 udp_iov(Sock *, u32, u16, Iov *, u64, size_t); static i64 sk_write(File *f, const void *u, size_t n, u64 *p) { (void)p; Sock *s = f->priv; if (s->rip) { Iov v = { (u64)u, n }; return udp_iov(s, s->rip, s->rport, &v, 1, n); } return sk_send(f, f->priv, NULL, u, n, NULL, 0, 0); }
static int sk_poll(File *f, PollCtx *c) { Sock *s = f->priv; poll_on(c, &s->wq); if (s->listening) return s->npend ? POLLIN | POLLRDNORM : 0; if (s->connecting) return 0; int r = 0; Sock *t = target(s); if (t) poll_on(c, &t->wq); if (!lempty(&s->q) || s->err) r |= POLLIN | POLLRDNORM; if (s->type != 2 && s->connected && (!s->peer || s->peer->shut_w)) r |= POLLIN | POLLRDNORM | POLLRDHUP | (!s->peer ? POLLHUP : 0); if (!t || (t->qlen < SOCKBUF / 2 && t->qn < SOCKMSG)) r |= s->type != 2 && !s->connected ? POLLOUT | POLLHUP : POLLOUT | POLLWRNORM; if (s->err) r |= POLLERR; return r; }
static i64 sk_ioctl(File *f, u32 c, u64 a) { Sock *s = f->priv; if (c == 0x541b) { i32 v = (i32)s->qlen; if (s->type != 1 && !lempty(&s->q)) v = (i32)OF(s->q.n, Msg, l)->len; return PUT(a, v); } return s->fam == 2 ? net_ioctl(c, a) : -ENOTTY; }
static const Ops sock_ops = { NULL, sk_close, sk_read, sk_write, sk_poll, sk_ioctl, NULL };
Sock *sock_of(File *f) { return f->ops == &sock_ops ? f->priv : NULL; }
static int sk_fd(Sock *s, int ty) { File *f = file_new(&sock_ops, s, O_RDWR | (u32)(ty & O_NONBLOCK)); f->n = node_new(S_SOCK | 0777); int r = fd_add(f, ty & O_CLOEXEC, 0); if (r < 0) file_put(f); return r; }
static Sock *sk_get(int fd, i64 *e, File **fp) { File *f = fd_file(fd); if (!f) { *e = -EBADF; return NULL; } if (f->ops != &sock_ops) { *e = -ENOTSOCK; return NULL; } if (fp) *fp = f; return f->priv; }
/* Internet sockets. What goes to this machine itself stays here; the rest goes to net.c */
#define ADDR(n) (*(const u32 *)((n) + 4))
static bool far(const u8 *n) { return n[4] && n[4] != 127 && ADDR(n) != net_ip; }
#define PORT(n) (*(const u16 *)((n) + 2))
static Sock *inet_find(int type, u16 port, bool live) { EACH(i, &socks) { Sock *s = OF(i, Sock, all); if (s->fam == 2 && s->type == type && s->name && !s->taken && !s->closed && PORT(s->name) == port && (!live || type == 2 || s->listening)) return s; } return NULL; }
static i64 inet_bind(Sock *s, const u8 *a) {
    u8 n[16]; memset(n, 0, 16); memcpy(n, a, 8); if (far(n) && n[4] < 224) return -EADDRNOTAVAIL; static u16 next = 32768;
    if (!PORT(n)) { for (int i = 0; i < 28000; i++) { next = next >= 60000 ? 32768 : next + 1; u16 p = (u16)(next << 8 | next >> 8); if (!inet_find(s->type, p, false)) { memcpy(n + 2, &p, 2); break; } } if (!PORT(n)) return -EADDRINUSE; }
    else { u16 p = PORT(n); if (cur->p->euid && (u16)(p << 8 | p >> 8) < 1024) return -EACCES; Sock *o = inet_find(s->type, p, false); if (o && !(o->reuse && s->reuse && !o->listening)) return -EADDRINUSE; }
    kfree(s->name); s->name = kmalloc(17); memcpy(s->name, n, 16); s->name[16] = 0; s->namelen = 16; return 0;
}
static i64 inet_auto(Sock *s) { static const u8 lo[16] = { 2, 0, 0, 0, 127, 0, 0, 1 }; return s->fam == 2 && !s->name ? inet_bind(s, lo) : 0; }
static i64 inet_far(Sock *s) { u8 me[16] = { 2 }; memcpy(me + 4, &net_ip, 4); if (!s->name) return inet_bind(s, me); if (!s->name[4]) memcpy(s->name + 4, &net_ip, 4); return 0; }      /* our end of a connection that leaves */
static i64 sk_find(const u8 *a, u32 n, int type, int fam, Sock **out) { /* by path or by name in the hidden list */
    if (fam == 2) { if (n < 16) return -EINVAL; if (*(const u16 *)a != 2) return -EAFNOSUPPORT; if (far(a)) return -ENETUNREACH; *out = inet_find(type, PORT(a), true); return *out ? 0 : -ECONNREFUSED; }
    if (n < 3 || *(u16 *)a != 1) return -EINVAL;
    if (a[2]) { char p[110]; u32 l = MIN(n - 2, 108u); memcpy(p, a + 2, l); p[l] = 0; Node *x; i64 e = walk(-100, p, true, &x, NULL, NULL); if (e) return e; if ((x->mode & S_FMT) == S_SOCK && !may(x, 2)) { node_put(x); return -EACCES; } Sock *s = (x->mode & S_FMT) == S_SOCK ? x->priv : NULL; node_put(x); if (!s || s->closed) return -ECONNREFUSED; if (s->type != type) return -EPROTOTYPE; *out = s; return 0; }
    EACH(i, &socks) { Sock *s = OF(i, Sock, all); if (s->name && s->namelen == n && !s->closed && !memcmp(s->name, a, n)) { if (s->type != type) return -EPROTOTYPE; *out = s; return 0; } } return -ECONNREFUSED;
}
static i64 put_name(Sock *s, u64 ua, u64 ul) { u32 l; if (!ua || !ul) return 0; if (GET(l, ul)) return -EFAULT; u16 fam[8] = { (u16)(s ? s->fam : 1) }; const void *p = fam; u32 n = fam[0] == 2 ? 16 : 2; if (s && s->name) { p = s->name; n = s->namelen; } if (copy_out((void *)ua, p, MIN(l, n))) return -EFAULT; return PUT(ul, n); }
typedef struct { u64 name; u32 nlen, p; u64 iov, niov, ctl, clen; u32 flags, p2; } Mh; 
static i64 udp_iov(Sock *s, u32 ip, u16 port, Iov *v, u64 n, size_t t) { if (box_offline(ip, port)) return -ENETUNREACH; if (t > 1472) return -EMSGSIZE; if (s->err) { int e = s->err; s->err = 0; return -e; } if (!net_up()) return -ENETUNREACH; if (!s->name) { static const u8 any[16] = { 2 }; i64 e = inet_bind(s, any); if (e) return e; } u8 b[1472]; size_t o = 0; for (u64 i = 0; i < n; i++) { if (copy_in(b + o, (void *)v[i].b, v[i].n)) return -EFAULT; o += v[i].n; } if (ip << 24 >> 24 != 127) cur->p->nbytes += t; return udp_send(s, ip, port, b, (u32)t); }
/* All pieces together; more than any address space is refused before anybody adds further. */
static i64 pieces(const Iov *v, u64 n) { u64 t = 0; for (u64 i = 0; i < n; i++) { if (v[i].n > USER_END) return -EINVAL; t += v[i].n; } return (i64)t; }
static i64 do_sendmsg(int fd, u64 umh, int fl) {
    i64 e = 0; File *f, *fs[28]; Sock *s = sk_get(fd, &e, &f), *to = NULL; if (!s) return e; Mh h; Iov v[64]; if (GET(h, umh)) return -EFAULT; if (h.niov > 64) return -EMSGSIZE; if (copy_in(v, (void *)h.iov, h.niov * 16)) return -EFAULT; if (pieces(v, h.niov) < 0) return -EINVAL; u32 nf = 0;
    if (h.ctl && h.clen >= 16) { u8 c[512]; size_t cl = MIN(h.clen, sizeof c); if (copy_in(c, (void *)h.ctl, cl)) return -EFAULT; for (size_t o = 0; o + 16 <= cl;) { u64 l = *(u64 *)(c + o); if (l < 16 || o + l > cl) break; if (*(u32 *)(c + o + 8) == 1 && *(u32 *)(c + o + 12) == 1) for (size_t i = 16; i + 4 <= l && nf < 28; i += 4) { File *x = fd_file(*(i32 *)(c + o + i)); if (!x) return -EBADF; fs[nf++] = x; } o += UP(l, 8); } }
    if (s->type == 2 && s->fam == 2 && !h.name && s->rip) { size_t t = 0; for (u64 i = 0; i < h.niov; i++) t += v[i].n; return udp_iov(s, s->rip, s->rport, v, h.niov, t); }
    if (h.name && h.nlen && s->type == 2) { u8 a[112]; if (h.nlen > 110 || copy_in(a, (void *)h.name, h.nlen)) return -EFAULT; if (s->fam == 2 && h.nlen >= 16 && *(u16 *)a == 2 && far(a)) { size_t t = 0; for (u64 i = 0; i < h.niov; i++) t += v[i].n; return udp_iov(s, ADDR(a), PORT(a), v, h.niov, t); } e = sk_find(a, h.nlen, 2, s->fam, &to); if (!e) e = inet_auto(s); if (e) return e; }
    if (s->type != 1 || nf) { size_t t = 0; for (u64 i = 0; i < h.niov; i++) t += v[i].n; if (h.niov == 1) return sk_send(f, s, to, (void *)v[0].b, t, fs, nf, fl); if (s->type != 1) { if (t > SOCKBUF - 512) return -EMSGSIZE; /* one message from many pieces */
            for (;;) { if (!to) to = target(s); if (!to || to->closed) return s->type == 2 ? -ECONNREFUSED : -EPIPE; if (!full(to, t)) break; if (f->flags & O_NONBLOCK || fl & 0x40) return -EAGAIN; to->ref++; int z = wq_sleep(&to->wq, 0, true); bool dead = to->closed; sk_put(to); if (z == -EINTR) return -ERESTART; if (s->type != 2 || to == s->dst) to = NULL; else if (dead) return -ECONNREFUSED; } Msg *m = kmalloc(sizeof *m + t); m->len = (u32)t; m->off = m->nf = 0; m->cred[0] = cur->p->pid; m->cred[1] = (i32)cur->p->euid; m->cred[2] = (i32)cur->p->egid; size_t o = 0; for (u64 i = 0; i < h.niov; i++) { if (copy_in(m->d + o, (void *)v[i].b, v[i].n)) { kfree(m); return -EFAULT; } o += v[i].n; } for (u32 i = 0; i < nf; i++) m->f[m->nf++] = file_get(fs[i]); sk_push(to, s, m); return (i64)t; } }
    i64 t = 0; for (u64 i = 0; i < h.niov; i++) { if (!v[i].n) continue; i64 r = sk_send(f, s, to, (void *)v[i].b, v[i].n, fs, nf, fl); if (r < 0) return t ? t : r; nf = 0; t += r; if ((u64)r < v[i].n) break; } return t;
}
static i64 do_recvmsg(int fd, u64 umh, int fl) {
    i64 e = 0; File *f; Sock *s = sk_get(fd, &e, &f); if (!s) return e; Mh h; Iov v[64]; if (GET(h, umh)) return -EFAULT; if (h.niov > 64) return -EMSGSIZE; if (copy_in(v, (void *)h.iov, h.niov * 16)) return -EFAULT; if (pieces(v, h.niov) < 0) return -EINVAL; Msg *m = NULL; i64 t = 0; int mfl = 0; file_get(f);
    if (s->type != 1 && h.niov > 1) { size_t cap = 0; for (u64 i = 0; i < h.niov; i++) cap += v[i].n; while (sieve(s), lempty(&s->q)) { if (gone(s) || s->shut_r) { file_put(f); return 0; } if (f->flags & O_NONBLOCK || fl & 0x40) { file_put(f); return -EAGAIN; } if (wq_sleep(&s->wq, 0, true) == -EINTR) { file_put(f); return -ERESTART; } } m = OF(s->q.n, Msg, l); size_t o = 0; for (u64 i = 0; i < h.niov && o < m->len; i++) { size_t k = MIN(v[i].n, (size_t)m->len - o); if (copy_out((void *)v[i].b, m->d + o, k)) { file_put(f); return -EFAULT; } o += k; } t = (i64)o; if (o < m->len) mfl |= 0x20; if (fl & 2) m = NULL; else { unq(s, m); s->qlen -= m->len; wq_wake(&s->wq); } }
    else for (u64 i = 0; i < h.niov; i++) { if (!v[i].n && t) continue; i64 r = sk_recv(f, s, (void *)v[i].b, v[i].n, fl | (t ? 0x40 : 0), m ? NULL : &m, &mfl); if (r < 0) { if (t) break; if (m) msg_free(m); file_put(f); return r; } t += r; if ((u64)r < v[i].n || (m && m->nf) || s->type != 1) break; }
    u8 c[256]; size_t cl = 0; memset(c, 0, sizeof c); if (m && s->passcred && h.clen >= 28) { *(u64 *)c = 28; *(u32 *)(c + 8) = 1; *(u32 *)(c + 12) = 2; memcpy(c + 16, m->cred, 12); cl = 32; }
    if (m && m->nf) { u32 room = h.clen > cl + 16 ? (u32)((h.clen - cl - 16) / 4) : 0, k = MIN(m->nf, room); if (k < m->nf) mfl |= 8; if (k) { *(u64 *)(c + cl) = 16 + 4 * k; *(u32 *)(c + cl + 8) = 1; *(u32 *)(c + cl + 12) = 1; for (u32 i = 0; i < k; i++) *(i32 *)(c + cl + 16 + 4 * i) = ({ int r_ = fd_add(file_get(m->f[i]), fl & 0x40000000, 0); if (r_ < 0) { file_put(m->f[i]); mfl |= 8; h.flags |= 0; } r_; }); cl += UP(16 + 4 * k, 8); } }
    if (cl && copy_out((void *)h.ctl, c, MIN(cl, h.clen))) e = -EFAULT;
    h.clen = MIN(cl, h.clen); h.flags = (u32)mfl; if (h.name && !m && fl & 2 && t >= 0 && !lempty(&s->q)) { Msg *w = OF(s->q.n, Msg, l); u32 n = 0; if (w->name) { n = MIN(w->nlen, 110u); copy_out((void *)h.name, w->name, MIN(n, h.nlen)); } h.nlen = n; } else if (h.name) { u32 n = 0; if (m && m->name) { n = MIN(m->nlen, 110u); copy_out((void *)h.name, m->name, MIN(n, h.nlen)); } h.nlen = n; }
    if (copy_out((void *)umh, &h, sizeof h)) e = -EFAULT;
    if (m) msg_free(m);
    file_put(f); return e ? e : t;
}
i64 sys_sock(int nr, u64 a, u64 b, u64 c, u64 d, u64 x, u64 y) {
    i64 e = 0; Sock *s; File *f;
    switch (nr) {
    case 41: { if (a != 1 && a != 2) return -EAFNOSUPPORT; int t = (int)b & 15; if (a == 2 && t == 3) return -EPERM; if ((t != 1 && t != 2 && t != 5) || (a == 2 && (t == 5 || (c && c != (t == 1 ? 6 : 17))))) return -EPROTONOSUPPORT; Sock *q = sk_new(t); q->fam = (int)a; return sk_fd(q, (int)b); }
    case 53: { if (a != 1) return -EAFNOSUPPORT; int t = (int)b & 15; if (t != 1 && t != 2 && t != 5) return -EPROTONOSUPPORT; Sock *p = sk_new(t), *q = sk_new(t); p->peer = q; q->peer = p; p->ref++; q->ref++; p->connected = q->connected = true; i32 v[2]; v[0] = sk_fd(p, (int)b); v[1] = sk_fd(q, (int)b); if (v[0] < 0 || v[1] < 0) { for (int i = 0; i < 2; i++) if (v[i] >= 0) fd_close(v[i]); return -EMFILE; } return PUT(d, v); }
    case 49: { if (!(s = sk_get((int)a, &e, NULL))) return e; u8 n[112]; memset(n, 0, sizeof n); if (c < 2 || c > 110 || copy_in(n, (void *)b, c)) return -EINVAL; if (s->name) return -EINVAL; if (s->fam == 2) return c < 16 ? -EINVAL : *(u16 *)n != 2 ? -EAFNOSUPPORT : inet_bind(s, n); if (c == 2) { static u32 au = 1; snprintf((char *)n + 3, 8, "%05x", au++); c = 8; } if (n[2]) { Node *dir = NULL, *q = NULL; char last[256]; e = walk(-100, (char *)n + 2, false, &q, &dir, last); if (e) return e; if (q) { node_put(q); if (dir) node_put(dir); return -EADDRINUSE; } if (!dir) return -ENOENT; if (dir->dyn || !may(dir, 3)) { node_put(dir); return -EACCES; } Node *z = node_new(S_SOCK | (0777 & ~cur->p->fs->umask)); z->uid = cur->p->euid; z->gid = cur->p->egid; e = dir_add(dir, last, z); node_put(dir); if (e) { node_put(z); return e; } z->priv = s; s->node = z; c = 2 + strlen((char *)n + 2) + 1; } else { Sock *o; if (!sk_find(n, (u32)c, s->type, 1, &o)) return -EADDRINUSE; } s->name = kmalloc(c + 1); memcpy(s->name, n, c); s->name[c] = 0; s->namelen = (u32)c; return 0; }
    case 50: if (!(s = sk_get((int)a, &e, NULL))) return e; if (s->type == 2) return -EOPNOTSUPP; e = inet_auto(s); if (e) return e; s->listening = true; s->backlog = (int)MIN(MAX(b, 8ul), 1024ul); s->cred[0] = cur->p->pid; return 0;
    case 42: { if (!(s = sk_get((int)a, &e, &f))) return e; u8 n[112]; memset(n, 0, sizeof n); if (c < 2 || c > 110 || copy_in(n, (void *)b, c)) return -EINVAL; if (*(u16 *)n == 0 && s->type == 2) { if (s->dst) { sk_put(s->dst); s->dst = NULL; } s->rip = 0; return 0; }
        if (s->connecting) return -EALREADY; if (s->fam == 2 && s->type == 1 && s->connected) return -EISCONN;
        if (s->fam == 2 && c >= 16 && *(u16 *)n == 2 && far(n)) { if (!net_up() || box_offline(ADDR(n), PORT(n))) return -ENETUNREACH; if ((e = inet_far(s))) return e; if (s->type == 2) { if (s->dst) { sk_put(s->dst); s->dst = NULL; } s->rip = ADDR(n); s->rport = PORT(n); s->connected = true; return 0; }
            if ((e = tcp_connect(s, ADDR(n), PORT(n)))) return e; if (f->flags & O_NONBLOCK) return -EINPROGRESS; while (s->connecting) if (wq_sleep(&s->wq, 0, true) == -EINTR) return -EINTR; if (s->err) { e = -s->err; s->err = 0; return e; } return 0; } Sock *l; e = sk_find(n, (u32)c, s->type, s->fam, &l); if (!e) e = inet_auto(s); if (e) return e; if (s->type == 2) { if (s->dst) sk_put(s->dst); s->dst = l; l->ref++; s->connected = true; return 0; } if (s->connected) return -EISCONN; if (!l->listening) return -ECONNREFUSED; while (l->npend >= l->backlog) { if (f->flags & O_NONBLOCK) return -EAGAIN; l->ref++; int z = wq_sleep(&l->wq, 0, true); bool dead = l->closed; sk_put(l); if (z == -EINTR) return -EINTR; if (dead) return -ECONNREFUSED; }
        Sock *q = sk_new(s->type); q->fam = s->fam; q->taken = true; q->peer = s; s->peer = q; q->ref++; s->ref++; q->connected = s->connected = true; memcpy(q->cred, l->cred, 12); s->cred[0] = cur->p->pid; s->cred[1] = (i32)cur->p->euid; s->cred[2] = (i32)cur->p->egid; if (l->name) { q->name = kmalloc(l->namelen + 1); memcpy(q->name, l->name, l->namelen + 1); q->namelen = l->namelen; if (q->fam == 2 && !q->name[4]) memcpy(q->name + 4, n[4] ? n + 4 : (const u8 *)"\x7f\0\0\1", 4); } laddt(&l->pend, &q->pl); l->npend++; l->act++; wq_wake(&l->wq); return s->fam == 2 && f->flags & O_NONBLOCK ? -EINPROGRESS : 0; }
    case 43: case 288: { if (!(s = sk_get((int)a, &e, &f))) return e; if (!s->listening) return -EINVAL; while (!s->npend) { if (f->flags & O_NONBLOCK) return -EAGAIN; if (wq_sleep(&s->wq, 0, true) == -EINTR) return -ERESTART; } Sock *q = OF(s->pend.n, Sock, pl); ldel(&q->pl); s->npend--; wq_wake(&s->wq); put_name(q->peer, b, c); return sk_fd(q, nr == 288 ? (int)d : 0); }
    case 51: if (!(s = sk_get((int)a, &e, NULL))) return e; return put_name(s, b, c); case 52: if (!(s = sk_get((int)a, &e, NULL))) return e; if (s->rip) { Sock t = { .fam = 2, .namelen = 16 }; u8 n[16] = { 2 }; memcpy(n + 2, &s->rport, 2); memcpy(n + 4, &s->rip, 4); t.name = (char *)n; return put_name(&t, b, c); } if (!s->peer || s->connecting) return -ENOTCONN; return put_name(s->peer, b, c);
    case 48: if (!(s = sk_get((int)a, &e, NULL))) return e; if (b != 1) s->shut_r = true; if (b) s->shut_w = true; s->act++; wq_wake(&s->wq); if (s->peer) { s->peer->act++; wq_wake(&s->peer->wq); if (s->peer->net) tcp_kick(s->peer); } return 0;
    case 44: { if (!(s = sk_get((int)a, &e, &f))) return e; Sock *to = NULL; Iov one = { b, c }; if (!x && s->rip) return udp_iov(s, s->rip, s->rport, &one, 1, c); if (x && s->type == 2) { u8 n[112]; if (y > 110 || copy_in(n, (void *)x, y)) return -EFAULT; if (s->fam == 2 && y >= 16 && *(u16 *)n == 2 && far(n)) return udp_iov(s, ADDR(n), PORT(n), &one, 1, c); e = sk_find(n, (u32)y, 2, s->fam, &to); if (!e) e = inet_auto(s); if (e) return e; } return sk_send(f, s, to, (void *)b, c, NULL, 0, (int)d); }
    case 45: { if (!(s = sk_get((int)a, &e, &f))) return e; Msg *m = NULL; e = sk_recv(f, s, (void *)b, c, (int)d, x ? &m : NULL, NULL); if (e >= 0 && x) { u32 z = 0, l = 0; GET(l, y); if (s->type == 2 && m && m->name) { z = m->nlen; if (copy_out((void *)x, m->name, MIN(z, l))) e = -EFAULT; } PUT(y, z); } if (m) msg_free(m); return e; }
    case 46: return do_sendmsg((int)a, b, (int)c); case 47: return do_recvmsg((int)a, b, (int)c);
    case 307: { i64 k = 0; for (; k < (i64)c; k++) { i64 r = do_sendmsg((int)a, b + (u64)k * 64, (int)d); if (r < 0) return k ? k : r; u32 l = (u32)r; PUT(b + (u64)k * 64 + 56, l); } return k; } case 299: { i64 k = 0; for (; k < (i64)c; k++) { i64 r = do_recvmsg((int)a, b + (u64)k * 64, (int)d | (k ? 0x40 : 0)); if (r < 0) return k ? k : r; u32 l = (u32)r; PUT(b + (u64)k * 64 + 56, l); } return k; }
    case 54: if (!(s = sk_get((int)a, &e, NULL))) return e; if (b == 1 && (c == 2 || c == 15)) { i32 v = 0; GET(v, d); s->reuse = v; } if (b == 1 && c == 16) { i32 v = 0; GET(v, d); s->passcred = v; } return 0;
    case 55: { if (!(s = sk_get((int)a, &e, NULL))) return e; u32 l; if (GET(l, x)) return -EFAULT; i32 v[3] = { 0, 0, 0 }; u32 n = 4; if (b != 1 && s->fam != 2) return -ENOPROTOOPT; if (b != 1) v[0] = b == 6 && c == 2 ? 1460 : 1; else if (c == 2 || c == 15) v[0] = s->reuse; else if (c == 38) v[0] = s->fam == 2 ? (s->type == 1 ? 6 : 17) : 0; else if (c == 17) { if (!s->peer && !s->connected) { v[1] = v[2] = -1; } else memcpy(v, s->peer ? s->peer->cred : s->cred, 12); n = 12; } else if (c == 3) v[0] = s->type; else if (c == 4) { v[0] = s->err; s->err = 0; } else if (c == 7 || c == 8) v[0] = SOCKBUF; else if (c == 16) v[0] = s->passcred; else if (c == 30) v[0] = s->listening; else if (c == 39) v[0] = s->fam; else if (c == 20 || c == 21 || c == 13) { n = c == 13 ? 8 : 16; i64 z[2] = { 0, 0 }; n = MIN(n, l); if (copy_out((void *)d, z, n)) return -EFAULT; return PUT(x, n); } else if (c != 38 && c != 9 && c != 6 && c != 10) return -ENOPROTOOPT; n = MIN(n, l); if (copy_out((void *)d, v, n)) return -EFAULT; return PUT(x, n); }
    default: return -ENOSYS; }
}

/* ---- eventfd, timerfd, signalfd, inotify ---- */
typedef struct { u64 v; bool sem; Wq wq; u64 act; } Efd;
static i64 ef_rd(File *f, void *u, size_t n, u64 *p) { (void)p; Efd *e = f->priv; if (n < 8) return -EINVAL; while (!e->v) { if (f->flags & O_NONBLOCK) return -EAGAIN; if (wq_sleep(&e->wq, 0, true) == -EINTR) return -ERESTART; } u64 v = e->sem ? 1 : e->v; e->v -= v; e->act++; wq_wake(&e->wq); return PUT(u, v) ? -EFAULT : 8; }
static i64 ef_wr(File *f, const void *u, size_t n, u64 *p) { (void)p; Efd *e = f->priv; u64 v; if (n < 8 || GET(v, u)) return -EINVAL; if (v == ~0ul) return -EINVAL; while (e->v + v < v || e->v + v == ~0ul) { if (f->flags & O_NONBLOCK) return -EAGAIN; if (wq_sleep(&e->wq, 0, true) == -EINTR) return -ERESTART; } e->v += v; e->act++; wq_wake(&e->wq); return 8; }
static int ef_poll(File *f, PollCtx *c) { Efd *e = f->priv; poll_on(c, &e->wq); return (e->v ? POLLIN | POLLRDNORM : 0) | (e->v < ~0ul - 1 ? POLLOUT | POLLWRNORM : 0); } static void ef_close(File *f) { wq_free(&((Efd *)f->priv)->wq); kfree(f->priv); }
static const Ops ef_ops = { .close = ef_close, .read = ef_rd, .write = ef_wr, .poll = ef_poll };
static int anon(const Ops *o, void *p, int fl) { File *f = file_new(o, p, O_RDWR | (u32)(fl & O_NONBLOCK)); int r = fd_add(f, fl & O_CLOEXEC, 0); if (r < 0) file_put(f); return r; }
i64 do_eventfd(u32 v, int fl) { Efd *e = kzalloc(sizeof *e); e->v = v; e->sem = fl & 1; wq_init(&e->wq); return anon(&ef_ops, e, fl); }
typedef struct { u64 at, iv, act; Wq wq; List l; int clk; u64 ticks; } Tfd; static List tfds;
static i64 tf_rd(File *f, void *u, size_t n, u64 *p) { (void)p; Tfd *t = f->priv; if (n < 8) return -EINVAL; while (!t->ticks) { if (f->flags & O_NONBLOCK) return -EAGAIN; if (wq_sleep(&t->wq, 0, true) == -EINTR) return -ERESTART; } u64 v = t->ticks; t->ticks = 0; return PUT(u, v) ? -EFAULT : 8; }
static int tf_poll(File *f, PollCtx *c) { Tfd *t = f->priv; poll_on(c, &t->wq); return t->ticks ? POLLIN | POLLRDNORM : 0; } static void tf_close(File *f) { Tfd *t = f->priv; ldel(&t->l); wq_free(&t->wq); kfree(t); } static const Ops tf_ops = { .close = tf_close, .read = tf_rd, .poll = tf_poll };
i64 do_timerfd(int clk, int fl) { Tfd *t = kzalloc(sizeof *t); t->clk = clk; wq_init(&t->wq); laddt(&tfds, &t->l); return anon(&tf_ops, t, fl); }
i64 do_timerfd_set(int fd, int fl, u64 nw, u64 old) { File *f = fd_file(fd); if (!f || f->ops != &tf_ops) return f ? -EINVAL : -EBADF; Tfd *t = f->priv; u64 n = now_ns(); Ts v[2]; if (old) { v[0] = ns_ts(t->iv); v[1] = ns_ts(t->at ? t->at > n ? t->at - n : 1 : 0); if (PUT(old, v)) return -EFAULT; } if (!nw) return 0; if (GET(v, nw)) return -EFAULT; u64 a = ts_ns(v[1]); t->iv = ts_ns(v[0]); t->ticks = 0; t->at = !a ? 0 : fl & 1 ? (t->clk == 0 ? (a > boot_real ? a - boot_real : 1) : a) : n + a; timer_soon(t->at); return 0; }
typedef struct { u64 mask; Wq wq; Proc *p; List l; } Sfd; static List sfds; void sigfd_kick(Proc *p) { if (!sfds.n) return; EACH(i, &sfds) { Sfd *s = OF(i, Sfd, l); if (s->p == p) wq_wake(&s->wq); } }
static i64 sf_rd(File *f, void *u, size_t n, u64 *p) { (void)p; Sfd *s = f->priv; if (n < 128) return -EINVAL; for (;;) { u64 w = (cur->pend.pend | cur->p->pend.pend) & s->mask; if (w) { int g = __builtin_ctzl(w) + 1; Siginfo si; if (!sig_take(&cur->pend, g, &si)) sig_take(&cur->p->pend, g, &si); u32 o[32] = { (u32)g, 0, (u32)si.code, (u32)si.k.pid, (u32)si.k.uid }; o[10] = (u32)si.k.status; return copy_out(u, o, 128) ? -EFAULT : 128; } if (f->flags & O_NONBLOCK) return -EAGAIN; if (wq_sleep(&s->wq, 0, true) == -EINTR) return -ERESTART; } }
static int sf_poll(File *f, PollCtx *c) { Sfd *s = f->priv; poll_on(c, &s->wq); return (cur->pend.pend | cur->p->pend.pend) & s->mask ? POLLIN | POLLRDNORM : 0; } static void sf_close(File *f) { Sfd *s = f->priv; ldel(&s->l); wq_free(&s->wq); kfree(s); } static const Ops sf_ops = { .close = sf_close, .read = sf_rd, .poll = sf_poll };
i64 do_signalfd(int fd, u64 um, int fl) { u64 m; if (GET(m, um)) return -EFAULT; if (fd >= 0) { File *f = fd_file(fd); if (!f || f->ops != &sf_ops) return -EINVAL; ((Sfd *)f->priv)->mask = m; return fd; } Sfd *s = kzalloc(sizeof *s); s->mask = m; s->p = cur->p; wq_init(&s->wq); laddt(&sfds, &s->l); return anon(&sf_ops, s, fl); }
typedef struct { int wd; u32 mask; Node *n; } Iw; typedef struct { Iw w[128]; int nw, next; u8 b[8192]; u32 r, len; Wq wq; List l; } Ino; static List inos;
static i64 in_rd(File *f, void *u, size_t n, u64 *p) { (void)p; Ino *i = f->priv; while (!i->len) { if (f->flags & O_NONBLOCK) return -EAGAIN; if (wq_sleep(&i->wq, 0, true) == -EINTR) return -ERESTART; } size_t d = 0; while (i->len) { u32 l = 16 + *(u32 *)(i->b + i->r + 12); if (d + l > n) break; if (copy_out((u8 *)u + d, i->b + i->r, l)) return -EFAULT; d += l; i->r += l; i->len -= l; } if (!i->len) i->r = 0; return d ? (i64)d : -EINVAL; }
static int ino_poll(File *f, PollCtx *c) { Ino *i = f->priv; poll_on(c, &i->wq); return i->len ? POLLIN | POLLRDNORM : 0; } static void ino_close(File *f) { Ino *i = f->priv; for (int k = 0; k < i->nw; k++) node_put(i->w[k].n); ldel(&i->l); wq_free(&i->wq); kfree(i); } static i64 ino_ioctl(File *f, u32 c, u64 a) { Ino *i = f->priv; if (c == 0x541b) { i32 v = (i32)i->len; return PUT(a, v); } return -ENOTTY; } static const Ops ino_ops = { .close = ino_close, .read = in_rd, .poll = ino_poll, .ioctl = ino_ioctl };
void inotify_kick(Node *n, u32 mask, const char *name) { if (!inos.n) return; EACH(q, &inos) { Ino *i = OF(q, Ino, l); for (int k = 0; k < i->nw; k++) if (i->w[k].n == n && i->w[k].mask & mask) { u32 nl = name ? (u32)UP(strlen(name) + 1, 16) : 0, at = i->r + i->len; if (at + 16 + nl > sizeof i->b) { memmove(i->b, i->b + i->r, i->len); i->r = 0; at = i->len; if (at + 16 + nl > sizeof i->b) continue; } u32 h[4] = { (u32)i->w[k].wd, mask, 0, nl }; memcpy(i->b + at, h, 16); memset(i->b + at + 16, 0, nl); if (name) memcpy(i->b + at + 16, name, strlen(name)); i->len += 16 + nl; wq_wake(&i->wq); } } }
i64 do_inotify(int fl) { Ino *i = kzalloc(sizeof *i); i->next = 1; wq_init(&i->wq); laddt(&inos, &i->l); return anon(&ino_ops, i, fl); }
i64 do_inotify_add(int fd, const char *path, u32 mask) { File *f = fd_file(fd); if (!f || f->ops != &ino_ops) return -EBADF; Ino *i = f->priv; Node *n; i64 e = walk(-100, path, !(mask & 0x2000000), &n, NULL, NULL); if (e) return e; for (int k = 0; k < i->nw; k++) if (i->w[k].n == n) { i->w[k].mask = mask; node_put(n); return i->w[k].wd; } if (i->nw == 128) { node_put(n); return -ENOSPC; } i->w[i->nw] = (Iw){ i->next++, mask, n }; return i->w[i->nw++].wd; }
i64 do_inotify_rm(int fd, int wd) { File *f = fd_file(fd); if (!f || f->ops != &ino_ops) return -EBADF; Ino *i = f->priv; for (int k = 0; k < i->nw; k++) if (i->w[k].wd == wd) { node_put(i->w[k].n); i->w[k] = i->w[--i->nw]; return 0; } return -EINVAL; }

/* ---- timers of programs ---- */
typedef struct { List l; int id, sig, notify, tid; u64 val, at, iv; int clk; } Ptm;
void proc_timers(u64 n) {
    EACH(i, &tfds) { Tfd *t = OF(i, Tfd, l); if (t->at && t->at <= n) { u64 k = 1; if (t->iv) { k += (n - t->at) / t->iv; t->at += k * t->iv; } else t->at = 0; t->ticks += k; t->act++; wq_wake(&t->wq); } }
    EACH(i, &procs) { Proc *p = OF(i, Proc, all); if (p->zombie) continue; if (p->alarm && p->alarm <= n) { p->alarm = p->alarm_iv ? n + p->alarm_iv : 0; sig_send(p, SIGALRM, NULL); } EACH(j, &p->timers) { Ptm *t = OF(j, Ptm, l); if (t->at && t->at <= n) { t->at = t->iv ? MAX(t->at + t->iv, n) : 0; if (t->notify == 1) continue; Siginfo s = { .signo = t->sig, .code = -2 }; s.t.tid = t->id; s.t.val = t->val; Thread *th = t->notify == 4 ? thread_find(t->tid) : NULL; if (th) sig_send_t(th, t->sig, &s); else sig_send(p, t->sig, &s); } } }
    EACH(i, &tfds) timer_soon(OF(i, Tfd, l)->at);
    EACH(i, &procs) { Proc *p = OF(i, Proc, all); if (p->zombie) continue; timer_soon(p->alarm); EACH(j, &p->timers) timer_soon(OF(j, Ptm, l)->at); }
}
void proc_timers_free(Proc *p) { EACH(j, &p->timers) { ldel(j); kfree(OF(j, Ptm, l)); } }
i64 sys_ptimer(int nr, u64 a, u64 b, u64 c, u64 d) {
    static int next = 1; if (nr == 222) { struct { u64 v; i32 sig, not, tid, pad[11]; } e = { 0 }; if (b) { if (GET(e, b)) return -EFAULT; } else { e.sig = SIGALRM; e.not = 0; } if (e.not < 0 || e.not > 4 || (e.not != 1 && (e.sig < 1 || e.sig > 64))) return -EINVAL; { int k = 0; EACH(j, &cur->p->timers) if (++k > 4096) return -EAGAIN; } Ptm *t = kzalloc(sizeof *t); t->id = next++; t->sig = e.sig; t->notify = e.not; t->tid = e.tid; t->val = b ? e.v : (u64)t->id; t->clk = (int)a; laddt(&cur->p->timers, &t->l); return PUT(c, t->id); }
    Ptm *t = NULL; EACH(j, &cur->p->timers) if (OF(j, Ptm, l)->id == (int)a) t = OF(j, Ptm, l); if (!t) return -EINVAL; u64 n = now_ns(); Ts v[2] = { ns_ts(t->iv), ns_ts(t->at > n ? t->at - n : 0) };
    if (nr == 226) { ldel(&t->l); kfree(t); return 0; } if (nr == 225) return 0; if (nr == 224) return PUT(b, v); if (d && PUT(d, v)) return -EFAULT; if (GET(v, c)) return -EFAULT; u64 at = ts_ns(v[1]); t->iv = ts_ns(v[0]); t->at = !at ? 0 : b & 1 ? (t->clk == 0 ? (at > boot_real ? at - boot_real : 1) : at) : n + at; timer_soon(t->at); return 0;
}

/* ---- futex: sleeping on a word of memory ---- */
typedef struct Fx { List l; Thread *t; u64 key, key2; u32 bits; bool woken; } Fx; static List fxh[256];
static bool fkey(u64 a, bool priv, u64 *k1, u64 *k2) { if (a & 3 || a >= USER_END) return false; u32 v; if (GET(v, a)) return false; if (priv) { *k1 = (u64)cur->p->mm; *k2 = a; return true; } Vma *x = vma_at(cur->p->mm, a); if (x && x->flags & MAP_SHARED && x->n) { *k1 = (u64)x->n; *k2 = a - x->a + x->off; } else if (x && x->flags & MAP_SHARED) { *k1 = 1; *k2 = mm_phys(cur->p->mm, a); } else { *k1 = (u64)cur->p->mm; *k2 = a; } return true; }
static List *fb_(u64 a, u64 b) { return &fxh[(a >> 4 ^ b >> 2 ^ b >> 12) & 255]; }
static int fwake(u64 k1, u64 k2, int n, u32 bits) { int r = 0; List *h = fb_(k1, k2); EACH(i, h) { Fx *x = OF(i, Fx, l); if (r >= n) break; if (x->key == k1 && x->key2 == k2 && x->bits & bits) { ldel(&x->l); x->woken = true; wake_t(x->t); r++; } } return r; }
static int waiting(u64 k1, u64 k2) { int n = 0; EACH(i, fb_(k1, k2)) { Fx *x = OF(i, Fx, l); n += x->key == k1 && x->key2 == k2; } return n; }
void futex_wake_addr(u64 a, int n) { u64 k1, k2; if (fkey(a, false, &k1, &k2)) fwake(k1, k2, n, ~0u); if (fkey(a, true, &k1, &k2)) fwake(k1, k2, n, ~0u); }
i64 do_futex(u64 a, int op, u32 v, u64 to, u64 a2, u32 v3) {
    bool priv = op & 128, rt = op & 256; int c = op & 127; u64 k1, k2; if (!fkey(a, priv, &k1, &k2)) return a & 3 ? -EINVAL : -EFAULT; u32 bits = c == 9 || c == 10 ? v3 : ~0u; u32 w;
    switch (c) {
    case 0: case 9: { if (!bits) return -EINVAL; if (GET(w, a)) return -EFAULT; if (w != v) return -EAGAIN; u64 dl = 0; if (to) { Ts t; if (GET(t, to)) return -EFAULT; u64 x = ts_ns(t); dl = c == 0 ? now_ns() + x : rt ? (x > boot_real ? x - boot_real : 1) : x; if (!dl) dl = 1; } Fx x = { .t = cur, .key = k1, .key2 = k2, .bits = bits }; laddt(fb_(k1, k2), &x.l); int r = poll_sleep(dl); if (x.woken) return 0; ldel(&x.l); return r == -EINTR ? (to ? -EINTR : -ERESTART) : r == -ETIMEDOUT ? -ETIMEDOUT : 0; }
    case 1: case 10: return fwake(k1, k2, (int)v, bits);
    case 3: case 4: { if (c == 4) { if (GET(w, a)) return -EFAULT; if (w != v3) return -EAGAIN; } u64 q1, q2; if (!fkey(a2, priv, &q1, &q2)) return -EFAULT; int r = fwake(k1, k2, (int)v, ~0u), mv = 0; EACH(i, fb_(k1, k2)) { Fx *x = OF(i, Fx, l); if (mv >= (int)to) break; if (x->key == k1 && x->key2 == k2) { ldel(&x->l); x->key = q1; x->key2 = q2; laddt(fb_(q1, q2), &x->l); mv++; } } return r + mv; }
    case 5: { u64 q1, q2; if (!fkey(a2, priv, &q1, &q2)) return -EFAULT; u32 o; for (;;) { if (GET(o, a2)) return -EFAULT; i32 oa = (i32)(v3 << 8) >> 20; if (v3 >> 31) oa = 1 << (oa & 31); u32 n = o; switch (v3 >> 28 & 7) { case 0: n = (u32)oa; break; case 1: n = o + (u32)oa; break; case 2: n = o | (u32)oa; break; case 3: n = o & ~(u32)oa; break; case 4: n = o ^ (u32)oa; break; default: return -ENOSYS; } i64 q = ucas(a2, o, n); if (q < 0) return -EFAULT; if (q) break; } i32 ca = (i32)(v3 << 20) >> 20; bool y = false; i32 s = (i32)o; switch (v3 >> 24 & 15) { case 0: y = s == ca; break; case 1: y = s != ca; break; case 2: y = s < ca; break; case 3: y = s <= ca; break; case 4: y = s > ca; break; case 5: y = s >= ca; break; default: break; } int r = fwake(k1, k2, (int)v, ~0u); if (y) r += fwake(q1, q2, (int)to, ~0u); return r; }
    case 6: case 13: case 8: { for (;;) { if (GET(w, a)) return -EFAULT; if (!(w & 0x3fffffff)) { i64 q = ucas(a, w, (w & 0x40000000) | (waiting(k1, k2) ? 0x80000000u : 0) | (u32)cur->tid);      /* who still waits must not be forgotten when this one lets go */
                 if (q < 0) return -EFAULT; if (q) return 0; continue; } if ((w & 0x3fffffff) == (u32)cur->tid) return -35; if (c == 8) return -EAGAIN; { i64 q = ucas(a, w, w | 0x80000000u); if (q < 0) return -EFAULT; if (!q) continue; } u64 dl = 0; if (to) { Ts t; if (GET(t, to)) return -EFAULT; u64 q = ts_ns(t); dl = c == 13 && !rt ? q : q > boot_real ? q - boot_real : 1; } Fx x = { .t = cur, .key = k1, .key2 = k2, .bits = ~0u }; laddt(fb_(k1, k2), &x.l); int r = poll_sleep(dl); if (!x.woken) { ldel(&x.l); if (r) return r == -EINTR ? -ERESTART : r; } } }
    case 7: { if (GET(w, a)) return -EFAULT; if ((w & 0x3fffffff) != (u32)cur->tid) return -EPERM; int more = waiting(k1, k2); for (;;) { i64 q = ucas(a, w, more > 1 ? 0x80000000u : 0); if (q < 0) return -EFAULT; if (q) break; if (GET(w, a)) return -EFAULT; } fwake(k1, k2, 1, ~0u); return 0; }
    default: return -ENOSYS; }
}
void ipc_init(void) { li(&socks); li(&tfds); li(&sfds); li(&inos); for (int i = 0; i < 256; i++) li(&fxh[i]); }
