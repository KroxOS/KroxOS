/* Start-up, traps, clock. */
#include "k.h"
extern int ncpu_found; char cmdline[512]; Fb fb; u64 tsc_khz, boot_real; static u64 tsc0, tsc_mul = 1ul << 32;
extern u64 vectors[256]; void load_segs(void); void sys_entry(void), sys_entry32(void); extern u8 ucopy[], ucopy_end[], ustr[], ustr_end[], ucopy_bad[];
static struct __attribute__((packed)) { u16 lo, sel; u8 ist, type; u16 mid; u32 hi, z; } idt[256];
u32 fpu_size = 512; static bool have_xsave, have_opt; u64 xmask;

static u8 cmos(u8 r) { outb(0x70, r); return inb(0x71); }
static u64 read_rtc(void) {
    for (int i = 0; i < 1000000 && cmos(10) & 0x80; i++) {}
    u32 s = cmos(0), m = cmos(2), h = cmos(4), d = cmos(7), mo = cmos(8), y = cmos(9), b = cmos(11);
#define BCD(x) x = (x & 15) + (x >> 4) * 10
    if (!(b & 4)) { BCD(s); BCD(m); bool pm = h & 0x80; h &= 0x7f; BCD(h); if (pm) h |= 0x80; BCD(d); BCD(mo); BCD(y); }
    if (!(b & 2) && h & 0x80) h = (h & 0x7f) % 12 + 12;
    y += 2000; u64 yy = y - (mo <= 2), mm = mo + (mo > 2 ? -3 : 9), days = yy * 365 + yy / 4 - yy / 100 + yy / 400 + (153 * mm + 2) / 5 + d - 1 - 719468; return days * 86400 + h * 3600 + m * 60 + s;
}
u64 now_ns(void) { u64 t = rdtsc() - tsc0; if ((i64)t < 0) t = 0; return (u64)((unsigned __int128)t * tsc_mul >> 32); }
/* How fast does the processor count? It may say so itself; else the old timer tells, or the clock of the power management. Newer machines have
   the old timer switched off: nothing here may wait for ever. */
u32 pm_timer; static u64 by_self(void) { u32 top, a, b, c, d; cpuid(0, 0, &top, &b, &c, &d); if (top < 0x15 || b != 0x756e6547) return 0; cpuid(0x15, 0, &a, &b, &c, &d); if (!a || !b) return 0; if (c) return (u64)c * b / a / 1000; if (top < 0x16) return 0; cpuid(0x16, 0, &a, &b, &c, &d); return (a & 0xffff) * 1000ul; }
static u64 by_pit(void) { outb(0x61, (inb(0x61) & 0xfd) | 1); outb(0x43, 0xb0); outb(0x42, (u8)(59659 & 255)); outb(0x42, 59659 >> 8); u64 a = rdtsc(), b; while (!(inb(0x61) & 0x20)) if (rdtsc() - a > 2000000000ul) return 0; b = rdtsc(); return (b - a) / 50; }      /* 50 ms */
static u64 by_pm(void) { if (!pm_timer) return 0; u32 t = inl((u16)pm_timer); u64 a = rdtsc(); while (((inl((u16)pm_timer) - t) & 0xffffff) < 178977) if (rdtsc() - a > 2000000000ul) return 0; return (rdtsc() - a) / 50; }
static bool sane(u64 k) { return k > 400000 && k < 10000000; }
void time_init(void) {
    const char *who = "it says so"; tsc_khz = by_self(); if (!sane(tsc_khz)) { who = "old timer"; tsc_khz = by_pit(); } if (!sane(tsc_khz)) { who = "power clock"; tsc_khz = by_pm(); } if (!sane(tsc_khz)) { who = "guessed"; tsc_khz = 2000000; }
    kprintf("clock: %lu MHz (%s)\n", tsc_khz / 1000, who); tsc_mul = (1000000ul << 32) / tsc_khz; tsc0 = rdtsc(); boot_real = read_rtc() * SEC;
    u32 div = 1193182 / 250; outb(0x43, 0x34); outb(0x40, (u8)div); outb(0x40, (u8)(div >> 8));  /* 250 ticks a second */
}
/* The clock of the processor itself (local APIC), set anew for each next moment. Without one, the old timer ticks 250 times a second. */
static volatile u32 *la; static bool dl_msr; static u64 la_mul;
static bool x2; static u32 la_r(u32 r) { return x2 ? (u32)rdmsr(0x800 + r / 16) : la[r / 4]; } static void la_w(u32 r, u32 v) { if (x2) wrmsr(0x800 + r / 16, v); else la[r / 4] = v; }      /* newer machines may start with it behind special registers only */
void la_eoi(void); void la_eoi(void) { la_w(0xb0, 0); }
void ipi(u32 apic, u32 what); void ipi(u32 apic, u32 what) { what |= 0x4000; if (x2) { __asm__ volatile("mfence"); wrmsr(0x830, (u64)apic << 32 | what); return; } la_w(0x310, apic << 24); la_w(0x300, what); for (int i = 0; i < 1000000 && la_r(0x300) & 1 << 12; i++) __asm__ volatile("pause"); }
static void clock_init(void) {
    u32 a, b, c, d; cpuid(1, 0, &a, &b, &c, &d); if (!(d & 1 << 9)) return;
    u64 base = rdmsr(0x1b); x2 = base & 1 << 10; wrmsr(0x1b, base | 1 << 11); extern void map_regs(u64, u64); base = DOWN(base & 0xffffff000ul, PG); if (!x2) map_regs(base, PG); la = P2V(base);
    la_w(0xf0, 0x1ff); la_w(0x80, 0); la_w(0x350, 0x700); la_w(0x360, 0x400); la_w(0x3e0, 3); la_w(0x320, 1 << 16 | 0x40);
    dl_msr = c >> 24 & 1; if (dl_msr) la_w(0x320, 2 << 17 | 0x40); else { la_w(0x380, ~0u); u64 e = rdtsc() + tsc_khz * 10; while (rdtsc() < e) {} u32 n = ~0u - la_r(0x390); la_w(0x380, 0); la_mul = ((u64)n << 32) / 10000000; la_w(0x320, 0x40); }
    outb(0x21, inb(0x21) | 1);                                                         /* the old timer is quiet from now on */
}
void clock_at(u64 at) {
    if (!la) return; u64 n = now_ns(), ns = at > n ? at - n : 0;
    if (dl_msr) wrmsr(0x6e0, rdtsc() + MAX(ns * (tsc_khz / 1000) / 1000, 200ul)); else la_w(0x380, (u32)MIN(MAX(ns * la_mul >> 32, 1ul), 0xfffffffful));
}
static void fpu_init(void) {
    u32 a, b, c, d; cpuid(1, 0, &a, &b, &c, &d);
    if (c & 1 << 26) { u64 r; __asm__ volatile("mov %%cr4,%0" : "=r"(r)); r |= 1 << 18; __asm__ volatile("mov %0,%%cr4" : : "r"(r)); cpuid(13, 0, &a, &b, &c, &d); xmask = a & 0xe7; __asm__ volatile("xsetbv" : : "c"(0), "a"((u32)xmask), "d"(0)); cpuid(13, 0, &a, &b, &c, &d); fpu_size = MAX(b, 576u); have_xsave = true; cpuid(13, 1, &a, &b, &c, &d); have_opt = a & 1; }
}
void fpu_save(Thread *t) { if (have_opt) __asm__ volatile("xsaveopt (%0)" : : "r"(t->fpu), "a"((u32)xmask), "d"(0) : "memory"); else if (have_xsave) __asm__ volatile("xsave (%0)" : : "r"(t->fpu), "a"((u32)xmask), "d"(0) : "memory"); else __asm__ volatile("fxsave (%0)" : : "r"(t->fpu) : "memory"); }
void fpu_load(Thread *t) { if (have_xsave) __asm__ volatile("xrstor (%0)" : : "r"(t->fpu), "a"((u32)xmask), "d"(0) : "memory"); else __asm__ volatile("fxrstor (%0)" : : "r"(t->fpu) : "memory"); }

/* ---- segments, for 32-bit code inside a 64-bit program (Wine) ---- */
static bool seg_ok(const Thread *t, u16 s) { return !s || s == 0x2b || s == 0x23 || s == 0x33 || ((s == 0x63 || s == 0x6b || s == 0x73) && t->tls[(s - 0x63) / 8] >> 47 & 1); }
void seg_save(Thread *t) { __asm__ volatile("movw %%ds,%0; movw %%es,%1; movw %%fs,%2; movw %%gs,%3" : "=m"(t->sel[0]), "=m"(t->sel[1]), "=m"(t->sel[2]), "=m"(t->sel[3])); }
/* fs and gs get their bases after this from schedule; our own gs is put right here. */
void seg_load(Thread *t) { u16 s[4]; Cpu *c = &cpus[me()]; for (int i = 0; i < 3; i++) cpus[me()].gdt[12 + i] = t->wow ? t->tls[i] : 0; for (int i = 0; i < 4; i++) s[i] = t->wow && seg_ok(t, t->sel[i]) ? t->sel[i] : 0; __asm__ volatile("movw %0,%%ds; movw %1,%%es; movw %2,%%fs; movw %3,%%gs" : : "r"(s[0]), "r"(s[1]), "r"(s[2]), "r"(s[3])); wrmsr(0xc0000101, (u64)c); }
void seg_reset(void) { if (!cur->wow) return; cur->wow = false; memset(cur->sel, 0, sizeof cur->sel); memset(cur->tls, 0, sizeof cur->tls); seg_load(cur); }
u16 seg_now(int gs) { u16 v; if (!cur->wow) return 0; if (gs) __asm__ volatile("movw %%gs,%0" : "=r"(v)); else __asm__ volatile("movw %%fs,%0" : "=r"(v)); return v; }
static i64 set_area(u64 u) {
    struct { u32 no, base, limit, fl; } d; if (GET(d, u)) return -EFAULT; int i; if (d.no == ~0u) { for (i = 0; i < 3 && cur->tls[i]; i++) {} if (i == 3) return -ESRCH; d.no = (u32)(12 + i); if (PUT(u, d.no)) return -EFAULT; } else { if (d.no < 12 || d.no > 14) return -EINVAL; i = (int)d.no - 12; } u64 e = 0; u32 c = d.fl >> 1 & 3; if (c > 1) return -EINVAL;
    if (!(!d.base && !d.limit && (d.fl & 0x3f) == 0x28)) e = (d.limit & 0xffff) | (u64)(d.base & 0xffffff) << 16 | (u64)((d.fl & 32 ? 0x70u : 0xf0u) | c << 2 | (d.fl & 8 ? 0u : 2u) | 1u) << 40 | (u64)(d.limit >> 16 & 15) << 48 | (u64)(d.fl >> 6 & 1) << 52 | (u64)(d.fl & 1) << 54 | (u64)(d.fl >> 4 & 1) << 55 | (u64)(d.base >> 24) << 56;
    u64 fs = rdmsr(0xc0000100); cur->tls[i] = e; cur->gs = rdmsr(0xc0000102); cur->wow = true; seg_save(cur); seg_load(cur); wrmsr(0xc0000100, cur->sel[2] == d.no * 8 + 3 ? d.base : fs); wrmsr(0xc0000102, cur->gs); return 0;
}
void net_irq(int); void usb_irq(int); bool msi_to(u32 *dest); bool msi_to(u32 *dest) { if (!la) return false; *dest = x2 ? la_r(0x20) : la_r(0x20) >> 24; return *dest < 256; }      /* where a device sends its interrupt straight to the processor */
void pic_open(int n) { if (n >= 8) outb(0xa1, inb(0xa1) & (u8)~(1 << (n - 8))); else outb(0x21, inb(0x21) & (u8)~(1 << n)); }
/* Newer machines bring the keyboard's interrupt only through the IOAPIC; then the old controller is not to bring it as well. */
static void irq_new(int n, u32 vec) {
    extern u32 ioapic_of(int n, u32 *pin, u32 *how); u32 pin, how, at = ioapic_of(n, &pin, &how), dest; extern void map_regs(u64, u64); if (!at || !msi_to(&dest)) return; map_regs(at, 0x20); volatile u32 *io = P2V((u64)at);
    io[0] = 1; if ((io[4] >> 16 & 255) < pin) return; io[0] = 0x11 + pin * 2; io[4] = dest << 24; io[0] = 0x10 + pin * 2; io[4] = vec | how; if (n >= 8) outb(0xa1, inb(0xa1) | (u8)(1 << (n - 8))); else outb(0x21, inb(0x21) | (u8)(1 << n));
}
void irq_input(bool aux); void irq_input(bool aux) { irq_new(1, 0x44); if (aux) irq_new(12, 0x45); }
static void eoi(u64 n) { if (n >= 40) outb(0xa0, 0x20); outb(0x20, 0x20); }
static void trap_do(Regs *r);
/* From a program, or out of the sleep of an idle processor, the lock is taken first. Towards a program user_exit gives it back. */
void trap_c(Regs *r) { bool took = smp && !cpus[me()].held; if (took) klock(); trap_do(r); if (took && !(r->cs & 3)) kunlock(); }
static void trap_do(Regs *r) {
    u64 n = r->no; bool user = r->cs & 3;
    if (user && cur) { cur->regs = r; u64 t = rdtsc(); cur->ut += t - cur->t_in; cpus[me()].tut += t - cur->t_in; cur->t_in = t; }
    if (n >= 32 && n < 48) {
        eoi(n); rng_event((u32)n); switch (n - 32) { case 0: tick(r); break; case 1: kbd_irq(); break; case 12: mouse_irq(); break; case 4: serial_irq(); break; default: disk_irq((int)n - 32); net_irq((int)n - 32); usb_irq((int)n - 32); { extern void snd_irq(int); snd_irq((int)n - 32); } break; } if (user && resched) schedule(); return;      /* a key or the mouse woke the screen: it goes on now, not later */
    }
    if (n == 0x40) { la_w(0xb0, 0); tick(r); if (user && resched) schedule(); return; }
    if (n == 0x47) { extern void card_irq(void); la_w(0xb0, 0); rng_event(0x47); card_irq(); if (user && resched) schedule(); return; }
    if (n == 0x46) { extern void snd_irq(int); la_w(0xb0, 0); snd_irq(-2); if (user && resched) schedule(); return; }
    if (n == 0x44 || n == 0x45) { rng_event((u32)n); if (n == 0x44) kbd_irq(); else mouse_irq(); la_w(0xb0, 0); /* after the key is read: one that lasts would come twice */ if (user && resched) schedule(); return; }
    if (n == 0x41) { la_w(0xb0, 0); rng_event(0x41); usb_irq(-1); if (user && resched) schedule(); return; }
    if (n == 0x43) { la_w(0xb0, 0); if (user && resched) schedule(); return; }
    if (n == 0xff) return; if (n == 0x80 && user) { r->rax = (u64)((u32)r->rax == 243 ? set_area((u32)r->rbx) : -ENOSYS); return; }      /* the one old call Wine makes from 64-bit code */
    u64 a = 0; if (n == 14) __asm__ volatile("mov %%cr2,%0" : "=r"(a));
    bool copies = (r->rip >= (u64)ucopy && r->rip < (u64)ucopy_end) || (r->rip >= (u64)ustr && r->rip < (u64)ustr_end);      /* only there the kernel may touch what belongs to a program */
    if (n == 14 && a < USER_END && cur && cur->p->mm && (user || copies)) {
        extern u64 pf_n, pf_t; u64 t0 = rdtsc(); int s = mm_fault(cur->p->mm, a, r->err & 2, r->err & 16, user); if (trace_name[0] && (trace_name[0] == '*' || !strcmp(cur->comm, trace_name))) { pf_n++; pf_t += rdtsc() - t0; } if (!s) return;
        if (user) { sig_fault(s, 1, a); return; }
    }
    if (!user && n == 14 && copies) { r->rip = (u64)ucopy_bad; return; }
    if (user) {
        extern bool show_errs; extern void last_calls(void); if (show_errs) last_calls();
        static const u8 sig[32] = { [0] = SIGFPE, [1] = SIGTRAP, [3] = SIGTRAP, [4] = SIGSEGV, [5] = SIGSEGV, [6] = SIGILL, [12] = SIGBUS, [13] = SIGSEGV, [14] = SIGSEGV, [16] = SIGFPE, [17] = SIGBUS, [19] = SIGFPE };
        sig_fault(n < 32 && sig[n] ? sig[n] : SIGILL, n == 0 ? 1 : 128, n == 14 ? a : r->rip); return;
    }
    panic("Trap %lu, code %lx, at %lx, address %lx, stack %lx", n, r->err, r->rip, a, r->rsp);
}
static void cpu_regs(Cpu *c) {
    u64 *gdt = c->gdt; Tss *ts = &c->tss;
    gdt[1] = 0x00af9a000000ffff; gdt[2] = 0x00cf92000000ffff; gdt[4] = 0x00cffa000000ffff; gdt[5] = 0x00cff2000000ffff; gdt[6] = 0x00affa000000ffff;      /* programs: 32-bit code 0x23, data 0x2b, 64-bit code 0x33, as on Linux: Wine knows them by number */
    u64 t = (u64)ts; gdt[8] = (sizeof *ts - 1) | (t & 0xffffff) << 16 | 0x89ul << 40 | (t >> 24 & 255) << 56; gdt[9] = t >> 32; ts->io = sizeof *ts; ts->ist[0] = (u64)c->ist + sizeof c->ist;
    struct __attribute__((packed)) { u16 l; u64 a; } g = { sizeof c->gdt - 1, (u64)gdt }, i = { sizeof idt - 1, (u64)idt }; __asm__ volatile("lgdt %0" : : "m"(g)); load_segs(); __asm__ volatile("ltr %w0" : : "r"(0x40));
    extern u8 flush_ipi[]; if (!c->idx) for (int n = 0; n < 256; n++) { u64 v = n == 0x42 ? (u64)flush_ipi : vectors[n]; idt[n].lo = (u16)v; idt[n].sel = 8; idt[n].ist = n == 8 || n == 2 ? 1 : 0; idt[n].type = n == 3 || n == 4 || n == 0x80 ? 0xee : 0x8e; idt[n].mid = (u16)(v >> 16); idt[n].hi = (u32)(v >> 32); }
    __asm__ volatile("lidt %0" : : "m"(i));
    if (!c->idx) { outb(0x20, 0x11); outb(0xa0, 0x11); outb(0x21, 32); outb(0xa1, 40); outb(0x21, 4); outb(0xa1, 2); outb(0x21, 1); outb(0xa1, 1); outb(0x21, 0xe8); outb(0xa1, 0xef); }   /* timer, keyboard, serial, mouse */
    wrmsr(0xc0000081, 0x23ul << 48 | 8ul << 32); wrmsr(0xc0000082, (u64)sys_entry); wrmsr(0xc0000083, (u64)sys_entry32); wrmsr(0x174, 0); /* 32-bit code: one door that says no, and one that is shut */ wrmsr(0xc0000084, 0x47700); wrmsr(0xc0000101, 0); wrmsr(0xc0000102, (u64)c); wrmsr(0xc0000101, (u64)c);
}
static u64 pat;
void cpu_up(u32 i); void cpu_up(u32 i) {          /* another processor puts itself into the same state as the first */
    cpu_regs(&cpus[i]); wrmsr(0x277, pat); guard_cpu(); fpu_init(); if (x2) wrmsr(0x1b, rdmsr(0x1b) | 1 << 10 | 1 << 11); la_w(0xf0, 0x1ff); la_w(0x80, 0); la_w(0x350, 1 << 16); la_w(0x360, 0x400); la_w(0x3e0, 3); la_w(0x320, dl_msr ? 2 << 17 | 0x40 : 0x40);
}
void set_kstack(u64 top) { Cpu *c = &cpus[me()]; c->tss.rsp0 = top; c->kstack = top; }
void acpi_init(const u8 *), acpi_off(void), acpi_reset(void);
void power_off(void) { acpi_off(); outw(0x604, 0x2000); outw(0xb004, 0x2000); outw(0x4004, 0x3400); con_quiet = false; kprintf("\nIt is now safe to turn off the computer.\n"); for (;;) __asm__ volatile("cli; hlt"); }
void power_reset(void) { acpi_reset(); outb(0xcf9, 2); outb(0xcf9, 6); for (volatile int i = 0; i < 10000000; i++) {} for (int i = 0; i < 100000 && inb(0x64) & 2; i++) {} outb(0x64, 0xfe); for (volatile int i = 0; i < 100000000; i++) {} struct __attribute__((packed)) { u16 l; u64 a; } z = { 0, 0 }; __asm__ volatile("lidt %0; int3" : : "m"(z)); for (;;) {} }

/* Before there is a screen to write on: one square for each step that was reached. */
static void mark(int n) {
    static u64 t3[512] __attribute__((aligned(4096))), t2[512] __attribute__((aligned(4096))); extern u64 pml4[]; if (!fb.phys || fb.bpp != 32) return;
    if (!n) { pml4[508] = ((u64)t3 - KBASE) | 3; t3[0] = ((u64)t2 - KBASE) | 3; for (u64 i = 0; i < 4; i++) t2[i] = (DOWN(fb.phys, 2ul << 20) + (i << 21)) | 0x93; }
    volatile u8 *p = (volatile u8 *)(0xffff000000000000ul | 508ul << 39) + fb.phys % (2ul << 20); for (u32 y = 8; y < 32; y++) for (u32 x = 0; x < 24; x++) *(volatile u32 *)(p + y * fb.pitch + (8 + 32 * (u32)n + x) * 4) = n & 1 ? 0xffffff : 0xff3b24;
}
static bool opt(const char *k, char *out, size_t n) { size_t l = strlen(k); for (const char *p = cmdline; *p;) { while (*p == ' ') p++; if (!strncmp(p, k, l)) { p += l; size_t i = 0; while (*p && *p != ' ' && i + 1 < n) out[i++] = *p++; out[i] = 0; return true; } while (*p && *p != ' ') p++; } return false; }
void kmain(u32 mb) {
    outb(0x3f9, 0); outb(0x3fb, 0x80); outb(0x3f8, 1); outb(0x3f9, 0); outb(0x3fb, 3); outb(0x3fa, 0xc7); outb(0x3fc, 0x0b); outb(0x3f9, 1);
    const u8 *img = NULL, *img2 = NULL, *rsdp = NULL; u64 len = 0, len2 = 0; con_quiet = true;
    for (u32 *t = P2V((u64)mb + 8); t[0]; t = (u32 *)((u8 *)t + UP(t[1], 8))) {
        if (t[0] == 1) snprintf(cmdline, sizeof cmdline, "%s", (char *)(t + 2));
        if (t[0] == 3 && !strcmp((char *)(t + 4), "part")) { u64 n = t[3] - t[2]; if (!img) img = P2V((u64)t[2]); img_part(t[2], n); len += n; continue; }      /* the system in pieces: GRUB need not find one large hole */
        if (t[0] == 3) { if (!img) { img = P2V((u64)t[2]); len = t[3] - t[2]; } else if (!img2) { img2 = P2V((u64)t[2]); len2 = t[3] - t[2]; } }
        if (t[0] == 15 || (t[0] == 14 && !rsdp)) rsdp = (u8 *)(t + 2);
        if (t[0] == 8) { u8 *b = (u8 *)t; fb.phys = *(u64 *)(t + 2); fb.pitch = t[4]; fb.w = t[5]; fb.h = t[6]; fb.bpp = b[28]; if (b[29] == 1) { fb.rp = b[32]; fb.gp = b[34]; fb.bp = b[36]; } else fb.phys = 0; }
    }
    mark(0); cpu_regs(&cpus[0]); mark(1); rng_init(); guard_early(); mark(2); guard_cpu(); mark(3); pmm_init(mb); mark(4); fpu_init(); mark(5); con_init(); con_quiet = false; kprintf("Krox starts\n"); acpi_init(rsdp); kprintf("firmware tables: %d processors\n", ncpu_found); time_init(); clock_init();
    kprintf("\033[1;31mKrox\033[0m kernel 1.5, %lu MB of memory, processor at %lu MHz, screen %ux%u\n", mem_total / 256, tsc_khz / 1000, fb.w, fb.h);
    sched_init(); kprintf("starting the other processors\n");
    { char n[4] = ""; int k = NCPU; if (opt("cpus=", n, 4)) k = n[0] - '0' + (n[1] ? (n[0] - '0') * 9 + n[1] - '0' : 0); pat = rdmsr(0x277); if (la) { cpus[0].apic = x2 ? la_r(0x20) : la_r(0x20) >> 24; smp_init(k); } } guard_map(); rng_add(&boot_real, 8); kprintf("memory is guarded\n");
    fs_init(img, len); if (img2) fs_over(img2, len2); ipc_init(); tty_init(); dev_init(); procfs_init(); kprintf("files, keyboard\n"); input_init(); kprintf("USB\n"); { extern void usb_init(void); usb_init(); extern void i2c_init(void); i2c_init(); } kprintf("network, sound\n"); { extern void net_init(void), snd_init(void); net_init(); snd_init(); extern void card_init(void); card_init(); }
    { char g[4] = ""; extern void guard_test(int); if (opt("guardtest=", g, 4)) guard_test(g[0] - '0'); }
    char init[128] = "/sbin/init"; opt("init=", init, sizeof init); { extern bool show_errs; char e[4] = ""; opt("errs=", e, 4); show_errs = e[0]; } opt("trace=", trace_name, 16);
    Thread *t = thread_new(NULL, 0);
    memcpy(t->comm, "init", 5); memcpy(t->p->comm, "init", 5);
    extern void start_init(Thread *, const char *); kprintf("first program: %s\n", init); start_init(t, init); idle_loop();
}
