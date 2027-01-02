/* Signals. */
#include "k.h"
static bool ignored(Proc *p, int s) { u64 h = p->sh ? p->sh->a[s].h : 0; return h == 1 || (h == 0 && (s == SIGCHLD || s == SIGCONT || s == SIGURG || s == SIGWINCH)); }
bool sig_waiting(Thread *t) { return t->killed || ((t->pend.pend | t->p->pend.pend) & ~t->mask); }
static void put(Pending *q, int s, Siginfo *si) { if (q->pend & SIGBIT(s)) return; q->pend |= SIGBIT(s); Sq *x = kmalloc(sizeof *x); if (si) x->i = *si; else { memset(&x->i, 0, sizeof x->i); x->i.code = 128; } x->i.signo = s; x->n = q->q; q->q = x; }
bool sig_take(Pending *q, int s, Siginfo *si) { if (!(q->pend & SIGBIT(s))) return false; q->pend &= ~SIGBIT(s); for (Sq **p = &q->q; *p; p = &(*p)->n) if ((*p)->i.signo == s) { Sq *x = *p; if (si) *si = x->i; *p = x->n; kfree(x); break; } return true; }
extern void sigfd_kick(Proc *);
static void cont(Proc *p) { if (!p->stopped) return; p->stopped = false; p->cont_told = true; EACH(i, &p->threads) { Thread *t = OF(i, Thread, inproc); if (t->state == T_STOP) { t->state = T_SLEEP; wake_t(t); } } if (p->parent) wq_wake(&p->parent->wait); }
static bool pre(Proc *p, int s) {
    if (p->zombie) return false;
    if (s == SIGCONT) { for (int k = SIGSTOP; k <= SIGTTOU; k++) sig_take(&p->pend, k, NULL); cont(p); }
    if (s == SIGKILL) cont(p);
    if (p->pid == 1 && p->sh->a[s].h == 0) return false;
    return true;
}
static bool blocked_all(Proc *p, int s) { EACH(i, &p->threads) if (!(OF(i, Thread, inproc)->mask & SIGBIT(s))) return false; return true; }
void sig_send(Proc *p, int s, Siginfo *si) {
    if (s < 1 || s > 64 || !pre(p, s) || (ignored(p, s) && !blocked_all(p, s))) return;
    put(&p->pend, s, si); sigfd_kick(p);
    EACH(i, &p->threads) { Thread *t = OF(i, Thread, inproc); if (!(t->mask & SIGBIT(s)) || s == SIGKILL) { if (t->state == T_SLEEP && (t->intr || s == SIGKILL)) wake_t(t); else poke(t); if (s != SIGKILL) break; } }
}
void sig_send_t(Thread *t, int s, Siginfo *si) { if (s < 1 || s > 64 || !pre(t->p, s) || (ignored(t->p, s) && !(t->mask & SIGBIT(s)))) return; if (s == SIGKILL) { sig_send(t->p, s, si); return; } put(&t->pend, s, si); sigfd_kick(t->p); if (t->state == T_SLEEP && t->intr && !(t->mask & SIGBIT(s))) wake_t(t); else poke(t); }
void sig_group(int g, int s) { EACH(i, &procs) { Proc *p = OF(i, Proc, all); if (p->pgid == g && !p->zombie) sig_send(p, s, NULL); } }
void sig_fault(int s, int code, u64 a) {
    Sigact *h = &cur->p->sh->a[s]; if (h->h <= 1 || cur->mask & SIGBIT(s)) { h->h = 0; cur->mask &= ~SIGBIT(s); if (cur->p->pid == 1) panic("The first program crashed: signal %d at %lx, address %lx", s, cur->regs->rip, a); extern bool sig_verbose; if (sig_verbose) kprintf("%s[%d]: signal %d at %lx, address %lx, stack %lx\n", cur->comm, cur->tid, s, cur->regs->rip, a, cur->regs->rsp); }
    Siginfo si = { .signo = s, .code = code }; si.addr = a; sig_take(&cur->pend, s, NULL); put(&cur->pend, s, &si);
}
bool sig_verbose = true;
typedef struct { u64 r8, r9, r10, r11, r12, r13, r14, r15, rdi, rsi, rbp, rbx, rdx, rax, rcx, rsp, rip, eflags; u16 cs, gs, fs, ss; u64 err, trapno, oldmask, cr2, fpstate, rsv[8]; } Sc;
typedef struct { u64 flags, link; u64 ss_sp; i32 ss_flags, pad; u64 ss_size; Sc sc; u64 mask; } Uc;
typedef struct { u64 ret; Uc uc; Siginfo si; } Frame;
static void stop(int s) {
    Proc *p = cur->p; p->stopped = true; p->stop_told = false; p->code = s << 8 | 0x7f; if (p->parent) { if (!(p->parent->sh->a[SIGCHLD].flags & 1)) { Siginfo si = { .signo = SIGCHLD, .code = 5 }; si.k.pid = p->pid; si.k.status = s; sig_send(p->parent, SIGCHLD, &si); } wq_wake(&p->parent->wait); }
    while (p->stopped && !cur->killed) { cur->state = T_STOP; schedule(); }
}
void sig_deliver(Regs *r, bool sys) {
    i64 rv = (i64)r->rax; bool re = sys && r->no == 256 && rv == -ERESTART; Pending *q;
    for (;;) {
        if (cur->killed) proc_exit(cur->p->code, false);
        u64 w = (cur->pend.pend | cur->p->pend.pend) & ~cur->mask; if (!w) break;
        int s = w & SIGBIT(SIGKILL) ? SIGKILL : __builtin_ctzl(w) + 1; q = cur->pend.pend & SIGBIT(s) ? &cur->pend : &cur->p->pend; Siginfo si; sig_take(q, s, &si); Sigact *a = &cur->p->sh->a[s], act = *a;
        if (s == SIGKILL || (act.h == 0 && s != SIGSTOP)) {
            if (ignored(cur->p, s) && s != SIGKILL) continue;
            if (s == SIGTSTP || s == SIGTTIN || s == SIGTTOU) { stop(s); continue; }
            proc_exit(s, true);
        }
        if (s == SIGSTOP) { stop(s); continue; }
        if (act.h == 1) continue;
        if (re) { if (act.flags & 0x10000000) { r->rax = r->err; r->rip -= 2; } else r->rax = (u64)-EINTR; re = false; }
        u64 sp = r->rsp - 128; if (act.flags & 0x08000000 && cur->altsz && !(cur->altfl & 2) && !(r->rsp > cur->altsp && r->rsp <= cur->altsp + cur->altsz)) sp = cur->altsp + cur->altsz;
        u64 fp = DOWN(sp - fpu_size - 4, 64); sp = DOWN(fp - sizeof(Frame), 16) - 8; Frame f; memset(&f, 0, sizeof f); f.ret = act.restorer; f.si = si; f.uc.flags = 7; f.uc.ss_sp = cur->altsp; f.uc.ss_size = cur->altsz; f.uc.ss_flags = cur->altsz ? 0 : 2; f.uc.mask = cur->has_saved ? cur->saved : cur->mask; cur->has_saved = false;
        Sc *c = &f.uc.sc; *c = (Sc){ r->r8, r->r9, r->r10, r->r11, r->r12, r->r13, r->r14, r->r15, r->rdi, r->rsi, r->rbp, r->rbx, r->rdx, r->rax, r->rcx, r->rsp, r->rip, r->flags, (u16)r->cs, seg_now(1), seg_now(0), 0x2b, r->err, r->no, f.uc.mask, s == SIGSEGV || s == SIGBUS ? si.addr : 0, fp, { 0 } };
        fpu_save(cur); u32 *sw = (u32 *)((u8 *)cur->fpu + 464); memset(sw, 0, 48); if (fpu_size > 512) { sw[0] = 0x46505853; sw[1] = fpu_size + 4; *(u64 *)(sw + 2) = 7; sw[4] = fpu_size; } u32 end = 0x46505845;
        if (copy_out((void *)fp, cur->fpu, fpu_size) || PUT(fp + fpu_size, end) || copy_out((void *)sp, &f, sizeof f)) { cur->p->sh->a[SIGSEGV].h = 0; proc_exit(SIGSEGV, true); }
        r->rip = act.h; r->rsp = sp; r->rdi = (u64)s; r->rsi = sp + offsetof(Frame, si); r->rdx = sp + offsetof(Frame, uc); r->rax = 0; r->flags &= ~0x500ul; r->no = 0; r->cs = 0x33; r->ss = 0x2b;
        cur->mask |= act.mask; if (!(act.flags & 0x40000000)) cur->mask |= SIGBIT(s);
        cur->mask &= ~(SIGBIT(SIGKILL) | SIGBIT(SIGSTOP)); if (act.flags & 0x80000000) a->h = 0;
    }
    if (re) { r->rax = r->err; r->rip -= 2; }
    if (cur->has_saved) { cur->mask = cur->saved; cur->has_saved = false; }
}
i64 sig_return(Regs *r) {
    Uc u; u64 sp = r->rsp; if (GET(u, sp)) { proc_exit(SIGSEGV, true); } Sc *c = &u.sc;
    r->r8 = c->r8; r->r9 = c->r9; r->r10 = c->r10; r->r11 = c->r11; r->r12 = c->r12; r->r13 = c->r13; r->r14 = c->r14; r->r15 = c->r15; r->rdi = c->rdi; r->rsi = c->rsi; r->rbp = c->rbp; r->rbx = c->rbx; r->rdx = c->rdx; r->rax = c->rax; r->rcx = c->rcx; r->rsp = c->rsp; r->rip = c->rip; r->flags = (c->eflags & 0x40dd5) | 0x202; r->no = 0; r->cs = c->cs == 0x23 ? 0x23 : 0x33; r->ss = 0x2b;      /* back into 32-bit code, if it came from there */
    if (r->rip >= USER_END) proc_exit(SIGSEGV, true);
    cur->mask = u.mask & ~(SIGBIT(SIGKILL) | SIGBIT(SIGSTOP)); cur->altsp = u.ss_sp; cur->altsz = u.ss_flags & 2 ? 0 : u.ss_size;
    if (c->fpstate) { if (!copy_in(cur->fpu, (void *)c->fpstate, fpu_size)) { u32 *sw = (u32 *)((u8 *)cur->fpu + 464); memset(sw, 0, 48); *(u32 *)((u8 *)cur->fpu + 24) &= 0xffff; if (fpu_size > 512) { u64 *h = (u64 *)((u8 *)cur->fpu + 512); extern u64 xmask; h[0] &= xmask; memset(h + 1, 0, 56); } fpu_load(cur); } }
    return 0;
}
