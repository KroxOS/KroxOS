/* Several processors. Programs run on all of them at the same time; inside the kernel there is one at a time, whoever holds the big lock.
   What belongs to one processor (who runs, when its time is over, which address space is loaded) is kept in ordinary variables that always
   show the processor that holds the lock: they are put in place when the lock is taken and put away when it is given back. So the rest of
   the kernel reads as if there were one processor, and with one processor none of this runs.
   Only two things happen without the lock: waiting for it, and dropping old page translations when another processor asks (vector 0x42). */
#include "k.h"
Cpu cpus[NCPU]; int ncpu = 1; volatile bool smp; static volatile u32 taken = 1, wait_n;      /* the first processor starts with the lock */ extern u64 pml4[], pdpt[]; extern u8 tramp[], tramp_end[]; extern u8 cpu_ids[]; extern int ncpu_found;
void ipi(u32 apic, u32 what); void sched_swap(Cpu *c, bool in); extern u64 mm_active; extern bool low_ok;
static void drop(Cpu *c) { if (c->flush) { u64 x; __asm__ volatile("mov %%cr3,%0; mov %0,%%cr3" : "=r"(x) : : "memory"); __atomic_store_n(&c->flush, 0, __ATOMIC_RELEASE); } }
/* Not a queue: in a virtual machine a processor may be standing still, and everybody behind it in the queue would stand still with it. */
void klock(void) {
    if (!smp) return; Cpu *c = &cpus[me()];
    if (__atomic_exchange_n(&taken, 1, __ATOMIC_ACQUIRE)) { __atomic_fetch_add(&wait_n, 1, __ATOMIC_RELAXED); do { while (taken) { drop(c); __asm__ volatile("pause"); } } while (__atomic_exchange_n(&taken, 1, __ATOMIC_ACQUIRE)); __atomic_fetch_sub(&wait_n, 1, __ATOMIC_RELAXED); }
    c->held = 1; sched_swap(c, true); mm_active = c->active;
}
void kunlock(void) { if (!smp) return; Cpu *c = &cpus[me()]; c->active = mm_active; sched_swap(c, false); c->held = 0; __atomic_store_n(&taken, 0, __ATOMIC_RELEASE); }
/* Long work lets the others in. */
void kshare(void) { if (!smp || !wait_n) return; kunlock(); Cpu *c = &cpus[me()]; for (int i = 0; i < 2000 && !taken && wait_n; i++) { drop(c); __asm__ volatile("pause"); } klock(); }
void flush_c(void) { drop(&cpus[me()]); extern void la_eoi(void); la_eoi(); }
/* Before a page that was taken out of an address space can be used for something else, nobody may still see it there. */
void shoot(Mm *m) {
    if (!smp) return; u32 i = me(); for (int c = 0; c < ncpu; c++) if (c != (int)i && (!m || cpus[c].active == m->cr3)) { __atomic_store_n(&cpus[c].flush, 1, __ATOMIC_SEQ_CST); ipi(cpus[c].apic, 0x42); }
    u64 e = rdtsc() + tsc_khz * 3000; for (int c = 0; c < ncpu; c++) if (c != (int)i) while (__atomic_load_n(&cpus[c].flush, __ATOMIC_ACQUIRE)) { __asm__ volatile("pause"); if (rdtsc() > e) panic("Processor %d does not answer", c); }
}
static void nudge(Cpu *c) { c->resched = true; ipi(c->apic, 0x43); }
/* This thread has something new to look at; if it runs on another processor, that one comes into the kernel. */
void poke(Thread *t) { if (smp) for (int c = 0; c < ncpu; c++) if (c != (int)me() && cpus[c].cur == t) nudge(&cpus[c]); }
void poke_all(void) { if (smp) for (int c = 0; c < ncpu; c++) if (c != (int)me() && cpus[c].cur) nudge(&cpus[c]); }
/* A thread of this level waits for a processor: one that sleeps, or one that does something less urgent, takes it. */
bool cpu_offer(Thread *t, int lvl) {
    Cpu *low = NULL; for (int c = 0; c < ncpu; c++) { Cpu *k = &cpus[c]; if (c == (int)me() || !(t->cpu_mask >> c & 1)) continue; if (k->idle) { k->idle = 0; nudge(k); return true; } if (k->cur && k->cur->lvl > lvl && !k->resched && (!low || k->cur->lvl > low->cur->lvl)) low = k; }
    if (!low || (cur && cur->lvl >= low->cur->lvl && t->cpu_mask >> me() & 1)) return false; nudge(low); return true;
}
static void nap(u32 us) { u64 e = rdtsc() + tsc_khz * us / 1000; while (rdtsc() < e) __asm__ volatile("pause"); }
void smp_init(int most) {
    bool early = false; for (int i = 0; i < ncpu_found; i++) early |= cpu_ids[i] == cpus[0].apic; if (!early || ncpu_found < 2 || most < 2) return;
    if (!low_ok) { kprintf("The memory where other processors start is taken; one processor works\n"); return; }
    static u8 was[4096]; memcpy(was, P2V(0x8000), 4096); memcpy(P2V(0x8000), tramp, (size_t)(tramp_end - tramp)); pml4[0] = ((u64)pdpt - KBASE) | 3; extern u32 tr_cr3, tr_idx; extern u64 tr_sp; u64 off = 0x8000 - (u64)tramp; u32 *pc = P2V((u64)&tr_cr3 + off), *pi = P2V((u64)&tr_idx + off); u64 *ps = P2V((u64)&tr_sp + off); *pc = (u32)((u64)pml4 - KBASE);
    for (int i = 0; i < ncpu_found && ncpu < MIN(most, NCPU); i++) {
        if (cpu_ids[i] == cpus[0].apic) continue; Cpu *c = &cpus[ncpu]; memset(c, 0, sizeof *c); c->apic = cpu_ids[i]; c->idx = (u32)ncpu; c->active = (u64)pml4 - KBASE; c->armed = ~0ul; *pi = (u32)ncpu; *ps = (u64)P2V(pcontig(4)) + 4 * PG; __asm__ volatile("mfence");
        ipi(c->apic, 0xc500); nap(200); ipi(c->apic, 0x8500); nap(10000); for (int t = 0; t < 2 && !c->on; t++) { ipi(c->apic, 0x4608); for (int w = 0; w < (t ? 2000 : 20) && !c->on; w++) nap(100); }
        if (c->on) ncpu++; else { kprintf("Processor %u did not start\n", c->apic); ipi(c->apic, 0xc500); nap(200); ipi(c->apic, 0x8500); nap(1000); }
    }
    /* every processor has a clock of its own; only when they agree can a thread move from one to another */
    u64 off_ = 0; for (int i = 1; i < ncpu; i++) { Cpu *c = &cpus[i]; u64 best = ~0ul, d = 0; for (int k = 0; k < 50; k++) { u64 a = rdtsc(); __atomic_store_n(&c->on, 2, __ATOMIC_SEQ_CST); while (c->on == 2) __asm__ volatile("pause"); u64 b = rdtsc(), m = c->last; if (b - a < best) { best = b - a; d = m < a ? a - m : m > b ? m - b : 0; } } off_ = MAX(off_, d); }
    memcpy(P2V(0x8000), was, 4096); pml4[0] = 0; u64 x; __asm__ volatile("mov %%cr3,%0; mov %0,%%cr3" : "=r"(x) : : "memory"); if (off_ > tsc_khz / 100) { kprintf("The clocks of the processors differ by %lu us; one processor works\n", off_ * 1000 / tsc_khz); for (int i = 1; i < ncpu; i++) { ipi(cpus[i].apic, 0xc500); nap(200); ipi(cpus[i].apic, 0x8500); } ncpu = 1; }
    if (ncpu > 1) { extern void idle_place(void); idle_place(); cpus[0].held = 1; cpus[0].on = 1; __atomic_store_n(&smp, true, __ATOMIC_SEQ_CST); kprintf("%d processors\n", ncpu); }
}
void cpu_up(u32 i); void ap_main(u32 i); void ap_main(u32 i) { cpu_up(i); Cpu *c = &cpus[i]; c->on = 1; while (!smp) { if (c->on == 2) { c->last = rdtsc(); __atomic_store_n(&c->on, 1, __ATOMIC_SEQ_CST); } __asm__ volatile("pause"); } c->last = 0; klock(); idle_loop(); }
