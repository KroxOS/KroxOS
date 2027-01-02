/* Threads, processes, sleeping and waking.
   Four levels, and the highest one that has somebody runs:
     0  the screen: threads of programs with nice below 0 (X, window manager, bar, compositor)
     1  just woken: answers quickly, then sleeps again
     2  working: used more than a moment since it last slept
     3  background: nice 10 and above
   A thread that wakes with a higher level takes the processor at once: from programs at any instruction, inside the kernel
   at the marked places (breathe). Nobody stays on 0 or 1 by working: after a while of work without sleep a thread goes down.
   There is no fixed tick. The clock is set to the next moment something is due; with nothing to do the processor sleeps. */
#include "k.h"
void switch_to(u64 *old, u64 new_); void new_thread(void); void set_kstack(u64);
Thread *cur; List procs; int nprocs; u64 stat_ctx, stat_fork; enum { LV = 4 }; static List qs[LV], timed; bool resched; static u64 ran_at[LV], tick_last; static bool arm_; static u64 armed = ~0ul, soft_at = ~0ul, slice_end; void net_tick(u64); u64 net_next(void); void i2c_tick(u64); u64 i2c_next(void); static List tid_hash[256]; static int next_tid = 1; static u64 idle_ksp; static Thread *corpse; u64 idle_tsc;
enum { KSTACK = 4 };
/* What belongs to the processor that holds the lock (smp.c). */
void sched_swap(Cpu *c, bool in); void sched_swap(Cpu *c, bool in) { if (in) { cur = c->cur; resched = c->resched; arm_ = c->arm; armed = c->armed; slice_end = c->slice_end; idle_ksp = c->idle_ksp; tick_last = c->last; } else { c->cur = cur; c->resched = resched; c->arm = arm_; c->armed = armed; c->slice_end = slice_end; c->idle_ksp = idle_ksp; c->last = tick_last; } }
void sched_init(void) { li(&procs); for (int i = 0; i < LV; i++) li(&qs[i]); li(&timed); for (int i = 0; i < 256; i++) li(&tid_hash[i]); }
Thread *thread_find(int tid) { EACH(i, &tid_hash[tid & 255]) { Thread *t = OF(i, Thread, hash); if (t->tid == tid) return t; } return NULL; }
Proc *proc_find(int pid) { EACH(i, &procs) { Proc *p = OF(i, Proc, all); if (p->pid == pid) return p; } return NULL; }

/* how long a thread may work and still count as quick */
static int level(Thread *t, bool gave_way) { u64 ms = t->burst / tsc_khz; int n = t->p->nice; if (n >= 10) return 3; if (gave_way) return 2; return n < 0 && ms < 40 ? 0 : ms < 8 ? 1 : 2; }
/* With several processors a thread goes where nobody works, or where the work is less urgent than its own. */
static bool here(const Thread *t) { return !smp || t->cpu_mask >> me() & 1; }
static void put_on(Thread *t, int l, bool front) { if (t->queued) return; if (lempty(&qs[l])) ran_at[l] = now_ns(); t->queued = true; t->lvl = l; if (front) ladd(&qs[l], &t->run); else laddt(&qs[l], &t->run); arm_ = true; bool mine = here(t); if (!smp) { if (!cur || cur->state != T_RUN || l < cur->lvl) resched = true; } else if (t == cur) { if (!mine) cpu_offer(t, l); } else if (mine && !resched && (!cur || cur->state != T_RUN)) resched = true; else if (!cpu_offer(t, l) && mine && cur && l < cur->lvl) resched = true; }
static void enqueue(Thread *t, bool woken) { if (woken && !t->tired) t->burst = 0;      /* who slept because its share was used up was not idle */ put_on(t, level(t, false), false); }
static Thread *first(int l) { EACH(i, &qs[l]) { Thread *t = OF(i, Thread, run); if (here(t)) return t; } return NULL; }
static int top_level(void) { for (int i = 0; i < LV; i++) if (first(i)) return i; return LV; }
/* Who works or waits behind is never forgotten: after a while without a turn its level gets one. */
static int pick(void) { static const u64 most[LV] = { 0, 0, 40000000, 250000000 }; u64 n = now_ns(); for (int i = 2; i < LV; i++) if (n - ran_at[i] > most[i] && first(i)) return i; return top_level(); }
/* A timer of a program or of the network is due at this time. */
void timer_soon(u64 at) { if (at && at < soft_at) { soft_at = at; arm_ = true; } }
/* One of the others wakes up by then anyway and looks at everything that is due. */
static bool seen_to(u64 at, u64 n) { if (smp) for (int c = 0; c < ncpu; c++) if (c != (int)me() && cpus[c].armed > n && cpus[c].armed <= at) return true; return false; }
static void arm(void) {
    arm_ = false; u64 n = now_ns(), at = soft_at; at = MIN(at, MIN(net_next(), i2c_next())); if (!lempty(&timed)) at = MIN(at, OF(timed.n, Thread, tq)->wake_at); if (seen_to(at, n)) at = ~0ul;
    if (cur && (smp || top_level() < LV)) at = MIN(at, slice_end);
    if (cur && (cur->p->vt[0] || cur->p->vt[1])) at = MIN(at, n + 4000000);
    if (cur && cur->p->box) at = MIN(at, box_due(cur->p->box, n));
    at = MIN(at, n + 2 * SEC); if (at < armed || armed <= n) { armed = at; clock_at(at); }
}
void wake_t(Thread *t) { if (t->state == T_SLEEP) { t->state = T_RUN; t->wakeflag = true; if (t->timed) { ldel(&t->tq); t->timed = false; } enqueue(t, true); } }
static void stack_put(u8 *);
static void sig_drop(Pending *q) { while (q->q) { Sq *x = q->q; q->q = x->n; kfree(x); } }
static void reap_corpse(void) { if (corpse) { Thread *t = corpse; corpse = NULL; stack_put(t->kstack); sig_drop(&t->pend); kfree(((void **)t->fpu)[-1]); kfree(t); } }
static void run_timers(void) {
    if (lempty(&timed)) return;
    u64 n = now_ns(); EACH(i, &timed) { Thread *t = OF(i, Thread, tq); if (t->wake_at > n) break; ldel(&t->tq); t->timed = false; t->state = T_RUN; enqueue(t, true); }
}
bool show_errs; static struct Rl { int tid, nr; u64 a, b, c, d; i64 v; } *rl_; static u32 rl_n;      /* only with errs=1 */
void last_calls(void) { bool q = con_quiet; con_quiet = true; kprintf("-- last calls of %d %s\n", cur->tid, cur->comm); if (!rl_) return; for (u32 i = 0; i < 8192; i++) { struct Rl *l = &rl_[(rl_n + i) & 8191]; if (l->tid == cur->tid) kprintf("  %d(%lx, %lx, %lx, %lx) = %ld\n", l->nr, l->a, l->b, l->c, l->d, l->v); } con_quiet = q; }
 u64 sc_n[512], sc_t[512], pf_n, pf_t;
static bool gave_way;
void schedule(void) {
    Thread *o = cur; u64 ts = rdtsc(); if (o) { u64 ran = ts - o->t_in; o->st += ran; cpus[me()].tst += ran; o->t_in = ts; o->burst += ts - o->t_run; if (o->state != T_DEAD && o->p->box) box_ran(o->p->box, ts - o->t_run); o->t_run = ts; if (o->state == T_RUN) { put_on(o, level(o, gave_way), now_ns() < slice_end && !gave_way); } }
    gave_way = false; int l; if (smp && (l = pick()) == LV) {
        if (o) { /* away from this thread's stack, which another processor may go on with; the idle loop below has one of its own */
            if (o->state != T_DEAD) { fpu_save(o); o->fs = rdmsr(0xc0000100); if (o->wow) { o->gs = rdmsr(0xc0000102); seg_save(o); } } cur = NULL; mm_use(NULL); switch_to(&o->ksp, idle_ksp); reap_corpse(); return; }
        do { Cpu *c = &cpus[me()]; resched = false; arm(); u64 a = rdtsc(); c->idle = 1; kunlock(); __asm__ volatile("sti; hlt; cli"); klock(); c->idle = 0; a = rdtsc() - a; idle_tsc += a; c->tidle += a; } while ((l = pick()) == LV);
    }
    while ((l = pick()) == LV) {
        /* nothing to do: the processor sleeps until an interrupt */
        Thread *keep = cur; cur = NULL; arm(); u64 a = rdtsc(); __asm__ volatile("sti; hlt; cli"); cur = keep; a = rdtsc() - a; idle_tsc += a; cpus[me()].tidle += a;
    }
    Thread *t = first(l); ldel(&t->run); t->queued = false; resched = false; arm_ = true; ran_at[l] = now_ns(); slice_end = ran_at[l] + (l == 3 ? 12000000 : 6000000); ts = rdtsc(); t->t_run = ts; if (t == o) { o->t_in = ts; return; }
    if (o && o->state != T_DEAD) { fpu_save(o); o->fs = rdmsr(0xc0000100); if (o->wow) { o->gs = rdmsr(0xc0000102); seg_save(o); } } t->t_in = ts;
    stat_ctx++; cur = t; mm_use(t->p->mm); set_kstack((u64)t->kstack + KSTACK * PG); if (t->wow || (o ? o->wow : smp)) seg_load(t); wrmsr(0xc0000100, t->fs); wrmsr(0xc0000102, t->gs); fpu_load(t); 
    switch_to(o ? &o->ksp : &idle_ksp, t->ksp); reap_corpse();
}
/* Long work inside the kernel stops here for a moment: interrupts come in, and who is more urgent goes first. Only where the
   caller holds references to everything it goes on with. */
void breathe(void) { if (!cur) return; __asm__ volatile("sti; nop; cli"); kshare(); if (resched || (now_ns() >= slice_end && top_level() < LV)) schedule(); if (arm_) arm(); /* the clock rings once: without this nobody who sleeps would be woken until we are done */ }
void yield(void) { kshare(); gave_way = true; schedule(); }      /* behind everybody who works: the one it waits for may be among them */
static void idle_first(void) { reap_corpse(); idle_loop(); }
/* The first processor reads the first program from the disk before it ever had nothing to do: a place to wait has to be there already. */
void idle_place(void); void idle_place(void) { u64 *k = (u64 *)((u8 *)P2V(pcontig(4)) + 4 * PG); *--k = 0; *--k = (u64)idle_first; for (int i = 0; i < 6; i++) *--k = 0; idle_ksp = (u64)k; }
void idle_loop(void) { do schedule(); while (smp); panic("the first thread came back"); }
static void sleep_queue(u64 at) { cur->wake_at = at; List *i = timed.p; while (i != &timed && OF(i, Thread, tq)->wake_at > at) i = i->p; ladd(i, &cur->tq); cur->timed = true; arm_ = true; }
/* Sleeps until woken. 0 woken, -EINTR a signal came, -ETIMEDOUT. deadline 0: none. */
static int snooze(u64 deadline, bool intr) {
    if (intr && sig_waiting(cur)) return -EINTR;
    if (deadline && now_ns() >= deadline) return -ETIMEDOUT;
    cur->state = T_SLEEP; cur->intr = intr; cur->wakeflag = false; if (deadline) sleep_queue(deadline);
    schedule(); if (cur->wakeflag) return intr && sig_waiting(cur) ? -EINTR : 0; return -ETIMEDOUT;
}
int wq_sleep(Wq *q, u64 deadline, bool intr) { Went e = { .t = cur }; laddt(&q->l, &e.l); int r = snooze(deadline, intr); ldel(&e.l); return r; }
void wq_wake_n(Wq *q, int n) { EACH(i, &q->l) { Went *e = OF(i, Went, l); if (e->ep) { ep_hit(e->ep); continue; } if (e->hit) *e->hit = true; if (e->t->state == T_SLEEP) { wake_t(e->t); if (!--n) return; } } }
void wq_free(Wq *q) { EACH(i, &q->l) ldel(i); }     /* its owner goes: nobody may stay linked to it */
void wq_wake(Wq *q) { wq_wake_n(q, -1); }
int sleep_until(u64 d) { Wq q; wq_init(&q); int r = wq_sleep(&q, d ? d : ~0ul >> 1, true); return r == -ETIMEDOUT ? 0 : -EINTR; }
int poll_sleep(u64 deadline) { return snooze(deadline, true); }

void proc_timers(u64 now);
void tick(Regs *r) {
    u64 n = now_ns(), dt = MIN(n - tick_last, 5000000ul); tick_last = n; armed = ~0ul; arm_ = true;
    run_timers(); if (n >= net_next()) net_tick(n); if (n >= i2c_next()) i2c_tick(n);
    if (n >= soft_at) { soft_at = ~0ul; proc_timers(n); }
    if (!cur || !(r->cs & 3)) return;
    for (int i = 0; i < 2; i++) { u64 *v = &cur->p->vt[i]; if (*v) { if (*v > dt) *v -= dt; else { *v = cur->p->viv[i]; sig_send(cur->p, i ? SIGPROF : SIGVTALRM, NULL); } } }
    if (n >= slice_end) { if (top_level() < LV) resched = true; else if (smp) slice_end = n + 6000000; }
}
/* Runs on every way back to a program. 1: registers were changed, take the slow way out. */
int user_exit(Regs *r) {
    cur->regs = r; int ch = 0;
again: for (;;) { if (cur->p->box) box_gate(); if (!resched) break; schedule(); } if (arm_) arm();
    while (sig_waiting(cur) || cur->has_saved || (cur->in_sys && r->no == 256 && (i64)r->rax == -ERESTART)) { u64 rip = r->rip, sp = r->rsp; sig_deliver(r, cur->in_sys); cur->in_sys = false; if (rip != r->rip || sp != r->rsp) ch = 1; if (!sig_waiting(cur) && !cur->has_saved) break; ch = 1; }
    if (unlikely(resched || box_shut(cur->p)) && !cur->killed) goto again;      /* a signal may have made it wait, and meanwhile the gate was closed */
    cur->in_sys = false; u64 t = rdtsc(); cur->st += t - cur->t_in; cpus[me()].tst += t - cur->t_in; cur->t_in = t; kunlock(); return ch;
}
int sys_c(Regs *r) {
    klock();
    u64 t = rdtsc(); cur->ut += t - cur->t_in; cpus[me()].tut += t - cur->t_in; cur->t_in = t; cur->regs = r; cur->in_sys = true; cur->syscall = (int)r->rax; r->no = 256; r->err = r->rax;
    u64 nr = r->rax, a1 = r->rdi, a2 = r->rsi, a3 = r->rdx, sc0 = rdtsc(); (void)a1; (void)a2; (void)a3; i64 v = unlikely(cur->killed) ? -EINTR : syscall(r);      /* another processor may have ended the program while this thread was on its way here */ if (show_errs) { if (!rl_) rl_ = kzalloc(8192 * sizeof *rl_); struct Rl *l = &rl_[rl_n++ & 8191]; *l = (struct Rl){ cur->tid, (int)nr, a1, a2, a3, r->r10, v }; } if (show_errs && v < 0 && v > -512 && v != -EAGAIN && v != -ENOENT && v != -ETIMEDOUT && v != -EINTR && v != -EINPROGRESS) { bool q = con_quiet; con_quiet = true; kprintf("[%d %s] call %lu(%lx, %lx, %lx, %lx) = %ld\n", cur->tid, cur->comm, nr, a1, a2, a3, r->r10, v); con_quiet = q; } if (trace_name[0] && (trace_name[0] == '*' || !strcmp(cur->comm, trace_name))) { if (nr == 257 && rdtsc() - sc0 > tsc_khz) { char nm[128]; str_in(nm, (void *)a2, 127); bool q = con_quiet; con_quiet = true; kprintf("slow open %s %lu us %lx\n", nm, (rdtsc() - sc0) * 1000 / tsc_khz, a3); con_quiet = q; } if (nr < 512) { sc_n[nr]++; sc_t[nr] += rdtsc() - sc0; } } if (r->no == 256) r->rax = (u64)v;   /* no is changed by exec and sigreturn, which set every register */
    return r->no != 256 || r->cs != 0x33 || cur->wow;      /* sysret leaves a stack segment behind that 32-bit code cannot use on some processors */
}

/* ---- birth ---- */
/* Kernel stacks are cut from larger pieces and used again, so a new thread is quick. */
static void *stacks;
static u8 *stack_get(void) { if (!stacks) { u64 a = pcontig(KSTACK * 16); for (int i = 0; i < 16; i++) { void **s = P2V(a + (u64)i * KSTACK * PG); *s = stacks; stacks = s; } } void **s = stacks; stacks = *s; return (u8 *)s; }
static void stack_put(u8 *s) { *(void **)s = stacks; stacks = s; }
Thread *thread_new(Proc *p, u64 stack_src) {
    (void)stack_src; Thread *t = kzalloc(sizeof *t); t->kstack = stack_get(); t->tid = next_tid++; li(&t->run); li(&t->tq); laddt(&tid_hash[t->tid & 255], &t->hash); t->cpu_mask = (1u << ncpu) - 1;
    u8 *raw = kzalloc(fpu_size + 80); u8 *al = (u8 *)UP((u64)raw + 8, 64); ((void **)al)[-1] = raw; t->fpu = al; *(u16 *)al = 0x37f; *(u32 *)(al + 24) = 0x1f80;
    if (!p) { p = kzalloc(sizeof *p); p->pid = p->pgid = p->sid = t->tid; li(&p->kids); li(&p->sib); li(&p->threads); li(&p->timers); wq_init(&p->wait); laddt(&procs, &p->all); nprocs++; p->start = now_ns(); p->exitsig = SIGCHLD; p->dumpable = true;
        for (int i = 0; i < 16; i++) p->rl[i][0] = p->rl[i][1] = ~0ul; p->rl[3][0] = 8 << 20; p->rl[7][0] = 1024; p->rl[7][1] = 524288; p->rl[13][0] = p->rl[13][1] = 30; p->rl[4][0] = 0; p->rl[6][0] = p->rl[6][1] = 1024; }
    t->killed = p->dead_group || (cur && cur->p == p && cur->killed);      /* born into a program that ends */
    t->p = p; laddt(&p->threads, &t->inproc); p->nthreads++; return t;
}
static void ready(Thread *t) { Regs *r = t->regs = (Regs *)((u64)t->kstack + KSTACK * PG) - 1; (void)r; u64 *s = (u64 *)r; *--s = (u64)new_thread; for (int i = 0; i < 6; i++) *--s = 0; t->ksp = (u64)s; }
void start_init(Thread *t, const char *path) {
    Proc *p = t->p; p->fd = kzalloc(sizeof(Fdt)); p->fd->ref = 1; p->fs = kzalloc(sizeof(Fs)); p->fs->ref = 1; p->fs->cwd = node_get(root); p->fs->root = node_get(root); p->fs->umask = 022; p->sh = kzalloc(sizeof(Sighand)); p->sh->ref = 1;
    ready(t); Regs *r = t->regs; memset(r, 0, sizeof *r); cur = t; File *f; if (file_open(-100, "/dev/console", O_RDWR | O_NOCTTY, 0, &f) == 0) { fd_add(f, false, 0); fd_add(file_get(f), false, 0); fd_add(file_get(f), false, 0); }
    char *av[] = { (char *)path, NULL }, *ev[] = { "PATH=/usr/sbin:/usr/bin:/sbin:/bin", "HOME=/root", "TERM=linux", NULL }; i64 e = do_exec(path, av, ev, r); if (e) panic("The first program %s did not start (%ld)", path, -e);
    ready(t);      /* it may have waited for the disk here, on the stack of the start */ fpu_load(t); t->fs = 0; cur = NULL; t->state = T_RUN; enqueue(t, true);
}
i64 do_clone(Regs *r, u64 fl, u64 sp, u64 ptid, u64 ctid, u64 tls, int sig) {
    if ((fl & 0x10000 && !(fl & 0x800)) || (fl & 0x800 && !(fl & 0x100))) return -EINVAL;
    if (mem_free < 8192) mem_want(8192); if (mem_free < (PRIV(cur->p) ? 3000 : 8192)) return -ENOMEM; if (nprocs > 4000 || (PRIV(cur->p) ? 0 : nprocs > 3500)) return -EAGAIN; if (!PRIV(cur->p) && !(fl & 0x10000)) { u64 k = 0; EACH(i, &procs) k += OF(i, Proc, all)->uid == cur->p->uid; if (k >= cur->p->rl[6][0]) return -EAGAIN; }
    Proc *o = cur->p; Thread *t; stat_fork++;
    if (fl & 0x10000) t = thread_new(o, 0);
    else {
        t = thread_new(NULL, 0); Proc *p = t->p; Proc *par = fl & 0x8000 ? o->parent : o; p->parent = par; p->ppid = par ? par->pid : 0; if (par) laddt(&par->kids, &p->sib);
        p->pgid = o->pgid; p->sid = o->sid; p->tty = o->tty; p->uid = o->uid; p->gid = o->gid; p->euid = o->euid; p->egid = o->egid; p->suid = o->suid; p->sgid = o->sgid; p->exitsig = sig; p->nice = o->nice; box_enter(p, o->box); memcpy(p->rl, o->rl, sizeof p->rl); memcpy(p->comm, o->comm, 16); p->exe = o->exe ? kstrdup(o->exe) : NULL;
        if (fl & 0x100) { p->mm = o->mm; o->mm->ref++; } else p->mm = mm_fork(o->mm);
        if (fl & 0x400) { p->fd = o->fd; o->fd->ref++; } else p->fd = fdt_copy(o->fd);
        if (fl & 0x200) { p->fs = o->fs; o->fs->ref++; } else { p->fs = kmalloc(sizeof(Fs)); *p->fs = *o->fs; p->fs->ref = 1; node_get(p->fs->cwd); node_get(p->fs->root); }
        if (fl & 0x800) { p->sh = o->sh; o->sh->ref++; } else { p->sh = kmalloc(sizeof(Sighand)); *p->sh = *o->sh; p->sh->ref = 1; if (fl & 0x100000000ul) for (int i = 1; i < 65; i++) if (p->sh->a[i].h > 1) p->sh->a[i].h = 0; }
    }
    ready(t); *t->regs = *r; t->regs->rax = 0; if (sp) t->regs->rsp = sp;
    t->mask = cur->mask; memcpy(t->comm, cur->comm, 16); fpu_save(cur); memcpy(t->fpu, cur->fpu, fpu_size); t->fs = fl & 0x80000 ? tls : rdmsr(0xc0000100); t->gs = rdmsr(0xc0000102); if (cur->wow) { t->wow = true; memcpy(t->tls, cur->tls, sizeof t->tls); seg_save(t); }
    if (!(fl & 0x100) ) { t->altsp = cur->altsp; t->altsz = cur->altsz; t->altfl = cur->altfl; }
    i32 id = t->tid; if (fl & 0x100000) PUT(ptid, id);
    if (fl & 0x200000) t->clear_tid = ctid;
    if (fl & 0x1000000) { if (fl & 0x100) PUT(ctid, id); else if (!(ctid & 3) && ctid < USER_END && !mm_fault(t->p->mm, ctid, true, false, false)) { u64 q = mm_phys(t->p->mm, ctid); if (q) *(i32 *)P2V(q) = id; } }
    bool vf = fl & 0x4000; if (vf) { t->vfork = cur; cur->vfwait = true; }
    t->state = T_RUN; enqueue(t, true); while (vf && cur->vfwait) { cur->state = T_SLEEP; cur->intr = false; schedule(); }
    return id;
}
/* A child made with vfork no longer needs its parent's memory. */
void vfork_done(Thread *t) { if (t->vfork) { Thread *p = t->vfork; t->vfork = NULL; p->vfwait = false; wake_t(p); } }

/* ---- death ---- */
static void reap(Proc *p) { if (p->parent) { p->parent->cut += p->ut + p->cut; p->parent->cst += p->st + p->cst; } ldel(&p->sib); ldel(&p->all); nprocs--; sig_drop(&p->pend); kfree(p->exe); if (p->procdir) { p->procdir->priv = NULL; node_put(p->procdir); } kfree(p); }
void proc_exit(int code, bool group) {
    Thread *t = cur; Proc *p = t->p;
    if (group && !p->dead_group) { p->dead_group = true; p->code = code; EACH(i, &p->threads) { Thread *o = OF(i, Thread, inproc); if (o != t) { o->killed = true; if (o->state == T_STOP) { o->state = T_RUN; enqueue(o, true); } else { wake_t(o); poke(o); } } } }
    if (t->clear_tid && p->mm) { i32 z = 0; if (!PUT(t->clear_tid, z)) futex_wake_addr(t->clear_tid, 1); }
    if (t->robust && p->mm) { /* locks held by a dead thread are marked and passed on */
        u64 head = t->robust, e = 0; i64 off = 0; GET(off, head + 8); GET(e, head); for (int k = 0; k < 2048 && e && e != head; k++) { u32 w; if (GET(w, (e & ~1ul) + (u64)off)) break; if ((w & 0x3fffffff) == (u32)t->tid) { while (!ucas((e & ~1ul) + (u64)off, w, (w & 0x80000000u) | 0x40000000)) if (GET(w, (e & ~1ul) + (u64)off)) break; futex_wake_addr((e & ~1ul) + (u64)off, 1); } if (GET(e, e & ~1ul)) break; } }
    vfork_done(t); ldel(&t->hash); ldel(&t->inproc); p->nthreads--; u64 now = rdtsc(); t->st += now - t->t_in; t->t_in = now; p->ut += t->ut; p->st += t->st;
    if (p->nthreads == 0) {
        if (!p->dead_group) p->code = code;
        if (p->pid == 1) panic("The first program ended (code %x)", p->code);
        extern void proc_timers_free(Proc *); proc_timers_free(p); tty_hangup_session(p);
        Mm *m = p->mm; Fdt *fd = p->fd; p->fd = NULL; if (fd) { p->fd = fd; fdt_put(fd); p->fd = NULL; } mm_use(NULL); p->mm = NULL; mm_put(m);
        if (!--p->fs->ref) { node_put(p->fs->cwd); node_put(p->fs->root); kfree(p->fs); }
        p->fs = NULL; if (!--p->sh->ref) kfree(p->sh);
        p->sh = NULL; Proc *in = proc_find(1);
        EACH(i, &p->kids) { Proc *k = OF(i, Proc, sib); ldel(&k->sib); k->parent = in; k->ppid = 1; laddt(&in->kids, &k->sib); if (k->pdeath) sig_send(k, k->pdeath, NULL); if (k->zombie) wq_wake(&in->wait); }
        box_leave(p); p->zombie = true; Proc *par = p->parent; bool gone = !par;
        if (par) { Sigact *a = &par->sh->a[SIGCHLD]; bool ign = p->exitsig == SIGCHLD && (a->h == 1 || a->flags & 2); Siginfo si = { .signo = p->exitsig, .code = p->code & 127 ? 2 : 1 }; si.k.pid = p->pid; si.k.uid = (i32)p->uid; si.k.status = p->code & 127 ? p->code & 127 : p->code >> 8 & 255; if (p->exitsig) sig_send(par, p->exitsig, &si); wq_wake(&par->wait); if (ign) gone = true; }
        if (gone) reap(p);
    }
    t->state = T_DEAD; reap_corpse(); corpse = t; schedule(); panic("a dead thread ran");
}
i64 do_wait(int pid, u64 ust, int opt, u64 uru, u64 uinfo, int idt) {
    Proc *p = cur->p; bool info = idt >= 0; if (!info) opt |= 4;
    for (;;) {
        bool any = false;
        EACH(i, &p->kids) {
            Proc *k = OF(i, Proc, sib); if (info ? idt == 1 ? k->pid != pid : idt == 2 ? k->pgid != (pid ? pid : p->pgid) : false : pid > 0 ? k->pid != pid : pid == 0 ? k->pgid != p->pgid : pid < -1 ? k->pgid != -pid : false) continue;
            any = true; int st = -1, code = 0, val = 0;
            if (k->zombie && opt & 4) { st = k->code; code = st & 127 ? st & 128 ? 3 : 2 : 1; val = st & 127 ? st & 127 : st >> 8 & 255; }
            else if (k->stopped && !k->stop_told && opt & 2) { st = k->code; code = 5; val = st >> 8 & 255; if (!(opt & 0x1000000)) k->stop_told = true; }
            else if (k->cont_told && opt & 8) { st = 0xffff; code = 6; val = SIGCONT; if (!(opt & 0x1000000)) k->cont_told = false; }
            if (st < 0) continue;
            int id = k->pid; if (ust && PUT(ust, st)) return -EFAULT;
            if (uru) { u64 z[18] = { 0 }; z[0] = (k->ut + k->cut) / tsc_khz / 1000; z[1] = (k->ut + k->cut) / (tsc_khz / 1000 + 1) % 1000000; z[2] = (k->st + k->cst) / tsc_khz / 1000; z[3] = (k->st + k->cst) / (tsc_khz / 1000 + 1) % 1000000; copy_out((void *)uru, z, sizeof z); }
            if (uinfo) { Siginfo s = { .signo = SIGCHLD, .code = code }; s.k.pid = id; s.k.uid = (i32)k->uid; s.k.status = val; if (PUT(uinfo, s)) return -EFAULT; }
            if (k->zombie && !(opt & 0x1000000)) reap(k);
            return info ? 0 : id;
        }
        if (!any) return -ECHILD;
        if (opt & 1) { if (uinfo) { Siginfo s = { 0 }; PUT(uinfo, s); } return 0; }
        if (wq_sleep(&p->wait, 0, true) == -EINTR) return -ERESTART;
    }
}
void rehash(Thread *t) { laddt(&tid_hash[t->tid & 255], &t->hash); }
