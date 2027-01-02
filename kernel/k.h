/* Krox kernel: one header for everything. x86_64, one processor.
   Rule that keeps it simple and quick: the kernel is never interrupted while it works. Interrupts come
   in user programs and when idle; a thread gives way only where it sleeps. So there are no locks. */
#ifndef K_H
#define K_H
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; typedef int64_t i64; typedef int32_t i32; typedef int16_t i16;
#define PG 4096ul
#define PHYS 0xffff800000000000ul                       /* all RAM is visible here */
#define KBASE 0xffffffff80000000ul
#define P2V(p) ((void *)((u64)(p) + PHYS))
#define V2P(v) ((u64)(v) - PHYS)
#define USER_END 0x7ffffffff000ul
#define UP(x, a) (((x) + (a) - 1) & ~((u64)(a) - 1))
#define DOWN(x, a) ((x) & ~((u64)(a) - 1))
#define MIN(a, b) ({ __typeof__(a) _a = (a); __typeof__(b) _b = (b); _a < _b ? _a : _b; })
#define MAX(a, b) ({ __typeof__(a) _a = (a); __typeof__(b) _b = (b); _a > _b ? _a : _b; })
#define NEL(a) (sizeof(a) / sizeof *(a))
#define unlikely(x) __builtin_expect(!!(x), 0)

/* ---- lib ---- */
void *memcpy(void *, const void *, size_t); void *memset(void *, int, size_t); void *memmove(void *, const void *, size_t); int memcmp(const void *, const void *, size_t);
size_t strlen(const char *); int strcmp(const char *, const char *); int strncmp(const char *, const char *, size_t); char *strchr(const char *, int); char *strrchr(const char *, int);
int vsnprintf(char *, size_t, const char *, va_list); int snprintf(char *, size_t, const char *, ...) __attribute__((format(printf, 3, 4)));
void kprintf(const char *, ...) __attribute__((format(printf, 1, 2))); void panic(const char *, ...) __attribute__((noreturn, format(printf, 1, 2)));
char *kstrdup(const char *); u32 hash_str(const char *, size_t);
static inline void outb(u16 p, u8 v) { __asm__ volatile("outb %0,%1" : : "a"(v), "Nd"(p)); }
static inline void outw(u16 p, u16 v) { __asm__ volatile("outw %0,%1" : : "a"(v), "Nd"(p)); }
static inline void outl(u16 p, u32 v) { __asm__ volatile("outl %0,%1" : : "a"(v), "Nd"(p)); }
static inline u16 inw(u16 p) { u16 v; __asm__ volatile("inw %1,%0" : "=a"(v) : "Nd"(p)); return v; }
static inline u8 inb(u16 p) { u8 v; __asm__ volatile("inb %1,%0" : "=a"(v) : "Nd"(p)); return v; }
static inline u32 inl(u16 p) { u32 v; __asm__ volatile("inl %1,%0" : "=a"(v) : "Nd"(p)); return v; }
static inline void wrmsr(u32 m, u64 v) { __asm__ volatile("wrmsr" : : "c"(m), "a"((u32)v), "d"((u32)(v >> 32))); }
static inline u64 rdmsr(u32 m) { u32 a, d; __asm__ volatile("rdmsr" : "=a"(a), "=d"(d) : "c"(m)); return (u64)d << 32 | a; }
static inline u64 rdtsc(void) { u32 a, d; __asm__ volatile("rdtsc" : "=a"(a), "=d"(d)); return (u64)d << 32 | a; }
static inline void cpuid(u32 l, u32 s, u32 *a, u32 *b, u32 *c, u32 *d) { __asm__ volatile("cpuid" : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d) : "a"(l), "c"(s)); }

/* ---- lists ---- */
typedef struct List { struct List *n, *p; } List;
static inline void li(List *l) { l->n = l->p = l; }
static inline bool lempty(const List *l) { return l->n == l; }
static inline void ladd(List *at, List *x) { x->n = at->n; x->p = at; at->n->p = x; at->n = x; }
static inline void laddt(List *h, List *x) { ladd(h->p, x); }
static inline void ldel(List *x) { x->n->p = x->p; x->p->n = x->n; x->n = x->p = x; }
#define OF(ptr, T, m) ((T *)((char *)(ptr) - offsetof(T, m)))
#define EACH(it, h) for (List *it = (h)->n, *it##_n = it->n; it != (h); it = it##_n, it##_n = it->n)

/* ---- memory ---- */
void pmm_init(u64 mb); u64 palloc(void); u64 pallocz(void); void pref(u64 p); void pput(u64 p); u32 pcount(u64 p); u64 pcontig(u32 n); void pmm_give(u64 p, u64 len); bool mem_want(u64 pages);
void img_init(const u8 *, u64 len, u64 total); u64 img_page(u64 no, u64 lo, u64 hi); bool img_has(u64 no); void img_fetch(u64 no, u64 lo, u64 hi); void disk_irq(int n); extern u32 disk_pci, usb_pci; void img_part(u64 at, u64 len); bool img_in_ram(void); void img_drop(u64 n); extern u64 img_cached, img_reads;
extern u64 mem_total, mem_free; u64 mem_spare(void); void *kmalloc(size_t); void *kmalloc_try(size_t); void *kzalloc(size_t); void kfree(void *); void *krealloc(void *, size_t); size_t ksize(void *);
struct Node; struct File;
typedef struct { u64 a, e; u32 prot, flags; struct Node *n; u64 off; u64 phys; } Vma;   /* phys: device memory */
typedef struct Mm { int ref; u64 cr3; Vma *v; int nv, cap; u64 brk0, brk, hint, stack_lo; u64 rss, arg0, arg1, env0, env1; } Mm;
enum { PTE_P = 1, PTE_W = 2, PTE_U = 4, PTE_WC = 1 << 3 | 0, PTE_IMG = 1 << 9 /* a page of the system image: may be dropped */, PTE_DEV = 1 << 10 };
#define PTE_NX (1ul << 63)
Mm *mm_new(void); Mm *mm_fork(Mm *); void mm_put(Mm *); void mm_use(Mm *); int mm_fault(Mm *, u64 addr, bool write, bool exec, bool may_sleep); Vma *vma_at(Mm *, u64);
i64 mm_map(Mm *, u64 addr, u64 len, u32 prot, u32 flags, struct Node *, u64 off, u64 phys); i64 mm_unmap(Mm *, u64, u64); i64 mm_protect(Mm *, u64, u64, u32); i64 mm_remap(Mm *, u64, u64, u64, u32, u64); u64 mm_phys(Mm *, u64); u64 mm_next(Mm *, u64 a, u64 e); Vma *vma_next(Mm *, u64); void mm_zap(Mm *, u64 a, u64 e);
u64 rnd(void); void rng_get(void *, size_t), rng_add(const void *, size_t), rng_event(u32 what), rng_init(void), guard_early(void), guard_cpu(void), guard_map(void); extern bool has_smap, has_smep;      /* guard.c */
void mm_drop_file(struct Node *, u64 from);
enum { PROT_R = 1, PROT_W = 2, PROT_X = 4, MAP_SHARED = 1, MAP_PRIVATE = 2, MAP_FIXED = 16, MAP_ANON = 32, MAP_GROWSDOWN = 256, MAP_NORESERVE = 0x4000, MAP_POPULATE = 0x8000, MAP_FIXED_NOREPLACE = 0x100000, VM_RO = 1 << 29 /* may never be written: the file was opened for reading */ };
int copy_in(void *k, const void *u, size_t n); int copy_out(void *u, const void *k, size_t n); i64 str_in(char *k, const void *u, size_t max); /* 0 or -EFAULT */
#define GET(k, u) copy_in(&(k), (const void *)(u), sizeof(k))
#define PUT(u, k) copy_out((void *)(u), &(k), sizeof(k))
bool user_ok(const void *, size_t);

/* ---- processors (smp.c) ---- */
enum { NCPU = 16 }; typedef struct __attribute__((packed)) { u32 z; u64 rsp0, rsp1, rsp2, z1, ist[7], z2; u16 z3, io; } Tss;
typedef struct Cpu { u64 kstack, ustack; u32 idx; volatile u32 held; /* boot.S knows these places */ u32 apic; volatile u32 flush, on, idle; struct Thread *cur; volatile bool resched; bool arm; u64 armed, slice_end, idle_ksp, active, last, tut, tst, tidle; u64 gdt[16]; Tss tss; u8 ist[4096] __attribute__((aligned(16))); } Cpu;
extern Cpu cpus[NCPU]; extern int ncpu; extern volatile bool smp; static inline u32 me(void) { u32 v; __asm__ volatile("movl %%gs:16,%0" : "=r"(v)); return v; }
void klock(void); void kunlock(void); void kshare(void); void shoot(Mm *); void poke(struct Thread *); void poke_all(void); bool cpu_offer(struct Thread *t, int lvl); i64 ucas(u64 a, u32 old, u32 new_);      /* 1 changed, 0 it was something else, -14 */ void smp_init(int most);

/* ---- threads and processes ---- */
typedef struct { u64 r15, r14, r13, r12, rbp, rbx, r11, r10, r9, r8, rax, rcx, rdx, rsi, rdi, no, err, rip, cs, flags, rsp, ss; } Regs;
typedef struct Wq { List l; } Wq;
typedef struct Went { List l; struct Thread *t; bool *hit; struct Epi *ep; } Went;
typedef struct { u64 h, flags, restorer, mask; } Sigact;
typedef struct { i32 signo, err, code, pad; union { struct { i32 pid, uid, status, pad2; i64 ut, st; } k; u64 addr; struct { i32 pid, uid; u64 val; } q; struct { i32 tid, over; u64 val; } t; u8 raw[112]; }; } Siginfo;
typedef struct { int ref; Sigact a[65]; } Sighand;
typedef struct { int ref; struct File **f; u8 *cloexec; int n, low; } Fdt;     /* low: every number below is taken */
typedef struct { int ref; struct Node *cwd, *root; u32 umask; } Fs;
typedef struct Sq { struct Sq *n; Siginfo i; } Sq;
typedef struct { u64 pend; Sq *q; } Pending;
typedef struct Box { int id, n; bool frozen, net; struct Node *ghost; u32 pct; i64 tok; u64 tok_at, cpu, held, max, used, peak, kills, denied; Wq wq; char app[40], *rules; } Box;      /* box.c; memory in frames, time in ns */
typedef struct Proc { bool keep, caps; Box *box; u64 nbytes, dbytes; /* over the network, from the disk */ u64 vt[2], viv[2];
    int pid, ppid, pgid, sid; struct Proc *parent; List kids, sib, all, threads; int nthreads; Mm *mm; Fdt *fd; Fs *fs; Sighand *sh; Pending pend;
    u32 uid, gid, euid, egid, suid, sgid; int code; bool zombie, stopped, stop_told, cont_told, dead_group, dumpable; struct Tty *tty; Wq wait; char comm[16]; char *exe; u64 ut, st, cut, cst, start; int exitsig; u64 rl[16][2]; List timers; u64 alarm, alarm_iv; int nice, oom; int refs; bool execed; int pdeath;
    struct Node *procdir;
} Proc;
enum { T_RUN, T_SLEEP, T_STOP, T_DEAD };
typedef struct Thread {
    u64 ksp; u8 *kstack; Regs *regs; int tid, state; Proc *p; List run, inproc; u64 fs, gs; void *fpu; u64 mask, saved; bool has_saved, intr, hi, queued, killed, in_sys; Pending pend; u64 wake_at; bool timed; int lvl; bool tired; u64 burst, t_run; u64 clear_tid, robust; u64 altsp, altsz; int altfl; struct Thread *vfork; bool vfwait; List hash; u64 ut, st, t_in; char comm[16]; int syscall; List tq; bool wakeflag; u64 cpu_mask; bool wow; u16 sel[4]; u64 tls[3]; /* runs 32-bit code too: ds es fs gs, and its own segments */
} Thread;
extern Thread *cur; extern int nprocs; extern List procs; extern u64 stat_ctx, stat_fork;
void sched_init(void); void schedule(void); void yield(void); void wake_t(Thread *); int wq_sleep(Wq *, u64 deadline, bool intr); void wq_wake(Wq *); void wq_wake_n(Wq *, int); static inline void wq_init(Wq *q) { li(&q->l); }
int sleep_until(u64 deadline); /* 0 time came, -EINTR signal */
void tick(Regs *); void timer_soon(u64 at); void breathe(void); void clock_at(u64 at); extern bool resched; void idle_loop(void) __attribute__((noreturn));
Thread *thread_new(Proc *, u64 stack_src); Thread *thread_find(int tid); Proc *proc_find(int pid); void proc_exit(int code, bool group) __attribute__((noreturn)); i64 do_clone(Regs *, u64 fl, u64 sp, u64 ptid, u64 ctid, u64 tls, int sig); i64 do_wait(int pid, u64 st, int opt, u64 ru, u64 info, int idtype); i64 do_exec(const char *path, char **argv, char **envp, Regs *);
void seg_save(Thread *); void seg_load(Thread *); void seg_reset(void); u16 seg_now(int gs); void fpu_save(Thread *); void fpu_load(Thread *); extern u32 fpu_size;
void proc_uname(char *six65);

/* ---- limits ---- */
void box_ran(Box *, u64 tsc); u64 box_due(Box *, u64 now); void box_gate(void); bool box_shut(Proc *); void box_enter(Proc *, Box *); void box_leave(Proc *); i64 box_text(Proc *, char *, size_t); i64 box_set(Proc *, char *); bool box_path(struct Node *n); extern const struct Ops radar_ops; bool box_offline(u32 ip, u16 port);
void box_pay(u64 frames); u8 box_id(void); void box_free_frame(u8 id); bool box_room(u64 frames); bool box_room_file(void); int box_need(bool may_sleep); bool mm_owners(void); u64 mm_own(Mm *, u8 id); void mm_disown(u8 id); u64 owned(u64 frame);

/* ---- signals ---- */
void sig_send(Proc *, int sig, Siginfo *); void sig_send_t(Thread *, int sig, Siginfo *); void sig_group(int pgid, int sig); bool sig_waiting(Thread *); void sig_deliver(Regs *, bool from_sys); i64 sig_return(Regs *); void sig_fault(int sig, int code, u64 addr); bool sig_take(Pending *, int sig, Siginfo *);
#define SIGBIT(s) (1ul << ((s) - 1))
enum { SIGHUP = 1, SIGINT, SIGQUIT, SIGILL, SIGTRAP, SIGABRT, SIGBUS, SIGFPE, SIGKILL, SIGUSR1, SIGSEGV, SIGUSR2, SIGPIPE, SIGALRM, SIGTERM, SIGSTKFLT, SIGCHLD, SIGCONT, SIGSTOP, SIGTSTP, SIGTTIN, SIGTTOU, SIGURG, SIGXCPU, SIGXFSZ, SIGVTALRM, SIGPROF, SIGWINCH, SIGIO, SIGPWR, SIGSYS };

/* ---- time ---- */
extern u64 tsc_khz; u64 now_ns(void); extern u64 boot_real; void time_init(void);
#define SEC 1000000000ul
typedef struct { i64 s, ns; } Ts; typedef struct { i64 s, us; } Tv;
static inline u64 ts_ns(Ts t) { return t.s < 0 ? 0 : t.s > 9000000000l ? ~0ul >> 1 : (u64)t.s * SEC + (u64)t.ns; }
static inline Ts ns_ts(u64 n) { return (Ts){ (i64)(n / SEC), (i64)(n % SEC) }; }

/* ---- files ---- */
enum { S_FIFO = 0010000, S_CHR = 0020000, S_DIR = 0040000, S_BLK = 0060000, S_REG = 0100000, S_LNK = 0120000, S_SOCK = 0140000, S_FMT = 0170000 };
enum { O_WRONLY = 1, O_RDWR = 2, O_ACC = 3, O_CREAT = 0100, O_EXCL = 0200, O_NOCTTY = 0400, O_TRUNC = 01000, O_APPEND = 02000, O_NONBLOCK = 04000, O_DIRECTORY = 0200000, O_NOFOLLOW = 0400000, O_CLOEXEC = 02000000, O_PATH = 010000000, O_TMPFILE = 020200000 };
enum { POLLIN = 1, POLLPRI = 2, POLLOUT = 4, POLLERR = 8, POLLHUP = 16, POLLNVAL = 32, POLLRDNORM = 64, POLLWRNORM = 256, POLLRDHUP = 0x2000 };
typedef struct Dent { List sib; struct Dent *hnext; struct Node *dir, *n; /* NULL: a name taken away in a ghost layer */ u32 h; bool through; /* the real thing, seen through a layer */ char name[]; } Dent;
typedef struct PollCtx { Went *e; int n, cap; bool hit; struct Epi *ep; } PollCtx; void ep_hit(struct Epi *); void wq_free(Wq *);
void poll_on(PollCtx *, Wq *); int poll_file(struct File *, PollCtx *);
typedef struct Ops {
    i64 (*open)(struct File *); void (*close)(struct File *); i64 (*read)(struct File *, void *u, size_t, u64 *pos); i64 (*write)(struct File *, const void *u, size_t, u64 *pos);
    int (*poll)(struct File *, PollCtx *); i64 (*ioctl)(struct File *, u32, u64); i64 (*mmap)(struct File *, u64 *phys, u64 off, u64 len);
} Ops;
typedef struct Node {
    int ref; u32 mode, uid, gid, nlink; u64 ino, size, rdev; Ts at, mt, ct; List kids; struct Node *parent; Dent *dent;      /* folders */
    u64 *pages; u64 npages; u64 base, basesz;                                                                            /* files: changed pages, and the packed original */
    char *link; const Ops *ops; void *priv; struct Node *(*lookup)(struct Node *, const char *, size_t); int (*list)(struct Node *, int i, char *name, u32 *mode); i64 (*gen)(struct Node *, char *buf, size_t); int arg, arg2; Wq wq; u32 seals; bool dyn; int locks; struct Node *under; u64 usz; struct Save *save; /* store.c */ bool full, own, live;     /* ghost.c: what lies below, how much of it still shows, all names taken over, changed here, always the real one */
} Node;
typedef struct File { bool watched; List eps; /* the epolls that watch it */ int ref; u32 flags; u64 pos; Node *n; const Ops *ops; void *priv; char *path; char *text; size_t textn; } File;
void fs_init(const u8 *img, u64 len); void fs_over(const u8 *img, u64 len); Node *node_new(u32 mode); void node_put(Node *); static inline Node *node_get(Node *n) { n->ref++; return n; }
i64 walk(int dfd, const char *path, bool follow, Node **out, Node **dir, char *last); Node *mkpath(const char *path, u32 mode); Node *mkdev(const char *path, u32 mode, u32 rdev, const Ops *); Node *mkgen(const char *path, i64 (*g)(Node *, char *, size_t)); Node *mktext(const char *path, const char *text); Node *dir_find(Node *, const char *, size_t); i64 dir_add(Node *, const char *, Node *); void dir_del(Dent *);
i64 node_read(Node *, void *, size_t, u64 off, bool user); i64 node_write(Node *, const void *, size_t, u64 off, bool user); i64 node_resize(Node *, u64); u64 node_page(Node *, u64 idx, bool write); bool node_img(Node *, u64 idx); char *node_path(Node *, char *buf, size_t);
File *file_new(const Ops *, void *priv, u32 flags); void file_put(File *); static inline File *file_get(File *f) { f->ref++; return f; } File *fd_file(int fd); int fd_add(File *, bool cloexec, int min); i64 fd_close(int); Fdt *fdt_copy(Fdt *); void fdt_put(Fdt *);
i64 file_open(int dfd, const char *path, u32 flags, u32 mode, File **out); i64 sys_poll_core(void *fds, u64 n, u64 deadline);
extern Node *root; void dev_init(void); void procfs_init(void);
#define MKDEV(a, b) ((a) << 8 | (b))

/* ---- what lasts (store.c) ---- */
bool sv_on(void); void sv_touch(Node *); void sv_page(Node *, u64 i); void sv_cut(Node *, u64 size); void sv_mapped(Node *); void sv_new(Node *); void sv_link(Node *, Node *d, const char *name); void sv_gone(Node *d, const char *name); void sv_moved(Node *, Node *d, const char *was, Node *q, const char *now); void sv_free(Node *); i64 sv_sync(bool all); i64 sv_fsync(Node *); void sv_end(void); extern const Ops save_ops;
u64 img_slots(u64 n); void img_place(u64 no, u32 page); u32 img_where(u64 no); bool img_sys(u64 no); int disk_raw(int op, u64 page, const u64 *pg, u32 n); extern u64 part_lo, part_n; extern bool disk_ours;

/* ---- ghost layers ---- */
Node *shade_find(Node *d, const char *s, size_t n); void dir_fill(Node *d); Node *ghost_new(void); void ghost_free(Node *); Node *ghost_up(Node *n, Node *top); void shade_fresh(Node *);

/* ---- devices ---- */
typedef struct Tty Tty;
typedef struct { u64 phys; u32 w, h, pitch, bpp; u8 rp, gp, bp; } Fb; extern Fb fb;
void con_init(void); void con_write(const char *, size_t); extern bool con_quiet; void tty_init(void); void tty_input(Tty *, const char *, size_t); extern Tty *tty0; void input_init(void); void kbd_irq(void); void mouse_irq(void); void serial_irq(void); bool con_graphics(void); void tty_hangup_session(Proc *); void ipc_init(void); void futex_wake_addr(u64 uaddr, int n); i64 syscall(Regs *);
void power_off(void) __attribute__((noreturn)); void power_reset(void) __attribute__((noreturn)); extern char cmdline[512];

enum { EPERM = 1, ENOENT = 2, ESRCH = 3, EINTR = 4, EIO = 5, ENXIO = 6, E2BIG = 7, ENOEXEC = 8, EBADF = 9, ECHILD = 10, EAGAIN = 11, ENOMEM = 12, EACCES = 13, EFAULT = 14, ENOTBLK = 15, EBUSY = 16, EEXIST = 17, EXDEV = 18, ENODEV = 19, ENOTDIR = 20, EISDIR = 21, EINVAL = 22, ENFILE = 23, EMFILE = 24, ENOTTY = 25, EFBIG = 27, ENOSPC = 28, ESPIPE = 29, EROFS = 30, EMLINK = 31, EPIPE = 32, ERANGE = 34, ENAMETOOLONG = 36, ENOSYS = 38, ENOTEMPTY = 39, ELOOP = 40, ENODATA = 61, EOVERFLOW = 75, ENOTSOCK = 88, EDESTADDRREQ = 89, EMSGSIZE = 90, EPROTOTYPE = 91, ENOPROTOOPT = 92, EPROTONOSUPPORT = 93, EOPNOTSUPP = 95, EAFNOSUPPORT = 97, ENOLCK = 37, EADDRINUSE = 98, ENETUNREACH = 101, ECONNRESET = 104, EISCONN = 106, ENOTCONN = 107, ETIMEDOUT = 110, ECONNREFUSED = 111, EALREADY = 114, EINPROGRESS = 115, ERESTART = 512 };

#define PRIV(p) (!(p)->euid || (p)->caps)
extern char trace_name[16];
enum { EADDRNOTAVAIL = 99, EDEADLK = 35, ENETDOWN = 100 };
bool may(struct Node *, int);
#endif
