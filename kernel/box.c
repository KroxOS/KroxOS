/* Boxes: limits for a program and everything it starts.
   A process is in at most one box; its children are born in the same one, so fork does not get around a limit.
     frozen   none of its threads gets back to its own code (box_gate). SIGKILL still ends it.
     cpu      a bucket of processor time that fills with cpu_quota_percent of the clock; when it is empty the threads sleep.
     memory   each frame remembers the box that asked for it (mm.c); the box pays until the frame is free again.
     paths    "rule 0 /home/me/" bars what starts so, "rule 1 /home/me/.config" lets it through; the longest that fits decides.
              Looking for a name is free, opening, listing, changing and removing are not. What was barred is told to /dev/krox-radar.
     network  nothing leaves this machine or comes in from outside (ipc.c); what was open is cut.
   Seen and set through /proc/PID/krox. */
#include "sock.h"
static Box *box[256]; static int nbox;
/* The bucket holds up to 50 ms worth of its share, and a sleep lasts until a tenth of that is there: small, even steps. */
static i64 brim(Box *b) { return (i64)b->pct * 500000; }
static void fill(Box *b, u64 n) { u64 dt = MIN(n - b->tok_at, 100 * SEC); b->tok_at = n; b->tok = MIN(b->tok + (i64)(dt * b->pct / 100), brim(b)); }
void box_ran(Box *b, u64 tsc) { u64 ns = tsc * 1000000 / tsc_khz; b->cpu += ns; if (b->pct) { fill(b, now_ns()); b->tok -= (i64)ns; } }
/* When the box that works now has used up its share. */
u64 box_due(Box *b, u64 now) { return b->pct ? now + (u64)MAX(b->tok, (i64)20000) : ~0ul; }
static bool dying(Proc *p) { return p->dead_group || p->pend.pend & SIGBIT(SIGKILL); }
/* The last place before a thread is back in its program. */
void box_gate(void) {
    Box *b; while ((b = cur->p->box) && !cur->killed && !dying(cur->p)) {
        if (b->frozen) { wq_sleep(&b->wq, 0, false); continue; }
        if (!b->pct) return;
        u64 t = rdtsc(); box_ran(b, t - cur->t_run); cur->burst += t - cur->t_run; cur->t_run = t; if (b->tok > 0) return;
        u64 n = now_ns(), wait = (u64)(brim(b) / 10 - b->tok) * 100 / b->pct; b->held++; cur->tired = true; wq_sleep(&b->wq, n + wait, false); cur->tired = false;
    }
}
bool box_shut(Proc *p) { return p->box && (p->box->frozen || (p->box->pct && p->box->tok <= 0)) && !dying(p); }

/* ---- memory ---- */
void box_pay(u64 frames) { Box *b = cur ? cur->p->box : NULL; if (b) { b->used += frames; b->peak = MAX(b->peak, b->used); } }
u8 box_id(void) { return cur && cur->p->box ? (u8)cur->p->box->id : 0; }
void box_free_frame(u8 id) { if (box[id]) box[id]->used--; }
bool box_room(u64 frames) { Box *b = cur ? cur->p->box : NULL; return !b || !b->max || b->used + frames <= b->max; }
/* Files stop a little earlier than the rest, so that the program can still say that there is no room. */
bool box_room_file(void) { Box *b = cur ? cur->p->box : NULL; return !b || !b->max || b->used + 1 + b->max / 32 <= b->max; }
/* One more frame is wanted. 0: take it. SIGKILL: this program ends. -1: somebody else in the box is ending, try again. */
int box_need(bool may_sleep) {
    if (box_room(1)) return 0; Box *b = cur->p->box; Proc *big = NULL; bool wait = false;
    EACH(i, &procs) { Proc *p = OF(i, Proc, all); if (p->box != b || p->zombie || !p->mm) continue; if (dying(p)) { if (p == cur->p) return SIGKILL; wait = true; continue; } if (!big || p->mm->rss > big->mm->rss) big = p; }
    if (!wait && big) { b->kills++; bool q = con_quiet; con_quiet = true; kprintf("box %d is at its limit of %lu MB: ending %s (%d)\n", b->id, b->max / 256, big->comm, big->pid); con_quiet = q; sig_send(big, SIGKILL, NULL); if (big == cur->p) return SIGKILL; }
    if (may_sleep) { yield(); return -1; } return 0;
}

/* ---- in and out ---- */
void box_enter(Proc *p, Box *b) { p->box = b; if (b) b->n++; }
void box_leave(Proc *p) { Box *b = p->box; if (!b) return; p->box = NULL; if (--b->n) return; if (b->ghost) { Node *g = b->ghost; b->ghost = NULL; b->n++; ghost_free(g); b->n--; } mm_disown((u8)b->id); b->used = 0; b->id = -b->id; box[-b->id] = NULL; li(&b->wq.l); if (b->rules) kfree(b->rules); kfree(b); nbox--; }
static Box *make(void) { if (!mm_owners()) return NULL; for (int i = 1; i < 256; i++) if (!box[i]) { Box *b = kzalloc(sizeof *b); b->id = i; b->net = true; b->tok_at = now_ns(); wq_init(&b->wq); nbox++; return box[i] = b; } return NULL; }
/* Threads that sleep at the gate of the old box have to look at the new one: the old one stays until they are off its list. */
static void move(Proc *p, Box *b) {
    Box *o = p->box; if (o == b) return; if (o) { while (!lempty(&o->wq.l)) { bool mine = false; EACH(i, &o->wq.l) { Went *e = OF(i, Went, l); if (e->t->p == p) { mine = true; ldel(&e->l); wake_t(e->t); } } if (!mine) break; } }
    box_leave(p); box_enter(p, b); if (b && p->mm) b->used += mm_own(p->mm, (u8)b->id);
}
static void cut_net(Box *b) {
    EACH(i, &procs) { Proc *p = OF(i, Proc, all); if (p->box != b || !p->fd) continue; for (int k = 0; k < p->fd->n; k++) if (p->fd->f[k]) { Sock *s = sock_of(p->fd->f[k]); if (s && s->fam == 2 && s->peer && s->peer->net) { net_cut(s->peer); b->denied++; } } }
}
/* ---- the radar: what a boxed program was refused, and where it called for the first time ---- */
enum { NEWS = 64 }; static struct { u64 at; char t[232]; } news[NEWS]; static u64 told; static Wq radar_wq;
static void tell(const char *kind, const char *what) {
    char l[232]; snprintf(l, sizeof l, "%d\t%s\t%s\t%s\n", cur->p->pid, *cur->p->box->app ? cur->p->box->app : cur->p->comm, kind, what); size_t n = strlen(l); if (l[n - 1] != '\n') l[n - 1] = '\n';
    u64 now = now_ns(); for (u64 i = told > NEWS ? told - NEWS : 0; i < told; i++) if (now - news[i % NEWS].at < SEC && !strcmp(news[i % NEWS].t, l)) return;
    if (!radar_wq.l.n) wq_init(&radar_wq); news[told % NEWS].at = now; memcpy(news[told++ % NEWS].t, l, sizeof l); wq_wake(&radar_wq);
}
static i64 radar_open(File *f) { if (cur->p->box) return -EPERM; f->pos = told; return 0; }
static i64 radar_read(File *f, void *u, size_t n, u64 *pos) {
    (void)pos; if (!radar_wq.l.n) wq_init(&radar_wq); while (f->pos == told) { if (f->flags & O_NONBLOCK) return -EAGAIN; if (wq_sleep(&radar_wq, 0, true) == -EINTR) return -ERESTART; } if (told - f->pos > NEWS) f->pos = told - NEWS;
    size_t d = 0; while (f->pos < told) { const char *t = news[f->pos % NEWS].t; size_t k = strlen(t); if (d + k > n) break; if (copy_out((u8 *)u + d, t, k)) return -EFAULT; d += k; f->pos++; } return d ? (i64)d : -EINVAL;
}
static int radar_poll(File *f, PollCtx *c) { if (!radar_wq.l.n) wq_init(&radar_wq); poll_on(c, &radar_wq); return f->pos != told ? 1 : 0; }
const Ops radar_ops = { .open = radar_open, .read = radar_read, .poll = radar_poll };
/* May the program that runs now touch this? */
bool box_path(Node *n) {
    Box *b = cur ? cur->p->box : NULL; if (!b || !b->rules || !n) return true; char *pb = kmalloc(4096), *w = node_path(n, pb, 4096); bool ok = true;
    if (w) { size_t best = 0; for (char *r = b->rules; *r; r += strlen(r) + 1) { size_t l = strlen(r + 1); if (l >= best && !strncmp(w, r + 1, l)) { best = l; ok = *r == '1'; } } if (!ok) { b->denied++; tell("files", w); } }
    kfree(pb); return ok;
}
bool box_offline(u32 ip, u16 port) { Box *b = cur->p->box; if (!b) return false; if (!b->net) b->denied++; char w[40]; const u8 *a = (const u8 *)&ip; snprintf(w, sizeof w, "%d.%d.%d.%d:%d", a[0], a[1], a[2], a[3], (u16)(port << 8 | port >> 8)); if (!b->net || *b->app) tell(b->net ? "call" : "net", w); return !b->net; }

/* ---- /proc/PID/krox ---- */
i64 box_text(Proc *p, char *o, size_t m) {
    Box *b = p->box; int on = 0; u64 cpu = 0; if (b) { cpu = b->cpu; EACH(i, &procs) { Proc *q = OF(i, Proc, all); if (q->box == b) EACH(k, &q->threads) on += OF(k, Thread, inproc)->state == T_RUN; } }
    return snprintf(o, m, "box %d\nprocesses %d\nfrozen %d\nthreads_ready %d\nmax_memory_bytes %lu\nmemory_bytes %lu\nmemory_peak_bytes %lu\nmemory_kills %lu\ncpu_quota_percent %u\ncpu_ms %lu\ncpu_waits %lu\nnetwork_allowed %d\nnetwork_denied %lu\nghost %d\nnetwork_bytes %lu\napp %s\n",
        b ? b->id : 0, b ? b->n : 0, b ? b->frozen : 0, on, b ? b->max * PG : 0, b ? b->used * PG : 0, b ? b->peak * PG : 0, b ? b->kills : 0, b ? b->pct : 0, cpu / 1000000, b ? b->held : 0, b ? b->net : 1, b ? b->denied : 0, b && b->ghost, p->nbytes, b ? b->app : "");
}
static bool number(const char *s, u64 *v) { if (*s < '0' || *s > '9') return false; *v = 0; for (; *s >= '0' && *s <= '9'; s++) { if (*v > ~0ul / 10 - 9) return false; *v = *v * 10 + (u64)(*s - '0'); } return !*s; }
static bool allowed(Proc *p) { return PRIV(cur->p) || (cur->p->euid == p->euid && cur->p->uid == p->uid && !cur->p->box); }      /* who sits in a box does not move its walls, nor those of others */
/* One "name value" on each line. The first that is wrong ends it with an error; those before it hold. */
i64 box_set(Proc *p, char *s) {
    if (!allowed(p)) return -EPERM; if (p->pid == 1 || p->zombie) return -EINVAL;
    while (*s) {
        char *e = strchr(s, '\n'), *next = e ? e + 1 : s + strlen(s); if (e) *e = 0; char *v = strchr(s, ' '); u64 x = 0;
        if (*s) {
            if (!v) return -EINVAL; *v++ = 0;
            if (!strcmp(s, "app") || !strcmp(s, "rule") || !strcmp(s, "rules")) {      /* its name, and its paths; "rules 0" forgets them all */
                bool nm = !strcmp(s, "app"), all = !strcmp(s, "rules"); if (!*v || (nm ? strlen(v) > 39 : all ? strcmp(v, "0") : ((*v != '0' && *v != '1') || v[1] != ' ' || v[2] != '/'))) return -EINVAL;
                if (!p->box) { Box *b = make(); if (!b) return -ENOMEM; move(p, b); } Box *b = p->box;
                if (nm) memcpy(b->app, v, strlen(v) + 1); else if (all) { if (b->rules) kfree(b->rules); b->rules = NULL; }
                else { size_t o = 0, l = strlen(v + 2); if (b->rules) while (b->rules[o]) o += strlen(b->rules + o) + 1; if (o + l + 3 > 4096) return -ENOSPC; char *r = kzalloc(o + l + 3); if (o) memcpy(r, b->rules, o); r[o] = *v; memcpy(r + o + 1, v + 2, l); if (b->rules) kfree(b->rules); b->rules = r; }
                goto ok;
            }
            if (!number(v, &x)) return -EINVAL;
            if (!strcmp(s, "join")) { Proc *q = proc_find((int)MIN(x, 0x7ffffffful)); if (!q || !q->box) return -ESRCH; if (!allowed(q)) return -EPERM; if (p->box == q->box) goto ok; move(p, q->box); goto ok; }
            enum { FROZEN, CPU, MEM, NET, GHOST, NKEY }; static const char *key[NKEY] = { "frozen", "cpu_quota_percent", "max_memory_bytes", "network_allowed", "ghost" }; int k = 0; while (k < NKEY && strcmp(s, key[k])) k++;
            u64 pages = x / PG; if (k == NKEY || (k == CPU ? x > 100 : k == MEM ? x && x < 1048576 : x > 1)) return -EINVAL;
            Box *b = p->box; if (k == FROZEN && x && (p == cur->p || (b && b == cur->p->box))) return -EDEADLK;
            if (k == GHOST) { if (x != 1) return -EINVAL; if ((b && b->ghost) || !p->fs || p->fs->ref > 1 || p->nthreads > 1) return -EBUSY; }      /* only before it runs, and for good */
            if (!b) { if (!(b = make())) return -ENOMEM; move(p, b); }
            if (k == FROZEN) { b->frozen = x; if (x) poke_all(); else wq_wake(&b->wq); }
            else if (k == CPU) { b->pct = x == 100 ? 0 : (u32)x; b->tok_at = now_ns(); b->tok = brim(b); wq_wake(&b->wq); timer_soon(now_ns() + 1); poke_all(); }
            else if (k == MEM) { if (x && pages < b->used) return -EBUSY; b->max = pages; }       /* less than it holds now would only kill it */
            else if (k == GHOST) { char pb[1024], *w = node_path(p->fs->cwd, pb, sizeof pb); Node *g = ghost_new(); b->ghost = node_get(g); Fs *f = p->fs, *mine = cur->p->fs; node_put(f->root); f->root = g; cur->p->fs = f; Node *c = NULL; if (w && walk(-100, w, true, &c, NULL, NULL) == 0 && c) { node_put(f->cwd); f->cwd = c; } else { node_put(f->cwd); f->cwd = node_get(g); } cur->p->fs = mine; }
            else { b->net = x; if (!x) cut_net(b); }
        }
ok:     s = next;
    }
    return 0;
}
