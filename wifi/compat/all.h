/* What Realtek's driver expects around it, for an ordinary program: names and meanings of the kernel interfaces it was written for,
   written anew for KroxOS. Everything runs in one thread: work, timers and interrupts are served from one loop (loop.c),
   and whoever waits runs that loop meanwhile. So locks have nothing to do. */
#pragma once
#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint8_t u8, __u8; typedef uint16_t u16, __u16, __le16, __be16, __sum16; typedef uint32_t u32, __u32, __le32, __be32; typedef unsigned long long u64, __le64, __be64, __u64; typedef int8_t s8; typedef int16_t s16; typedef int32_t s32; typedef long long s64;
typedef u64 dma_addr_t, phys_addr_t, resource_size_t; typedef unsigned gfp_t; typedef s64 ktime_t; typedef int irqreturn_t; typedef struct { int v; } atomic_t; typedef struct { long long counter; } atomic64_t;
#define KERNEL_VERSION(a, b, c) (((a) << 16) + ((b) << 8) + (c))
#define LINUX_VERSION_CODE KERNEL_VERSION(5, 17, 0)
#define RHEL_RELEASE_CODE 0
#define RHEL_RELEASE_VERSION(a, b) (((a) << 8) + (b))
#define __iomem
#define __rcu
#define __user
#define __force
#define __must_check
#define __read_mostly
#define __init
#define __exit
#define __maybe_unused __attribute__((unused))
#define __always_unused __attribute__((unused))
#undef __always_inline
#define __always_inline inline __attribute__((always_inline))
#define noinline __attribute__((noinline))
#define __packed __attribute__((packed))
#define __aligned(n) __attribute__((aligned(n)))
#define __printf(a, b) __attribute__((format(printf, a, b)))
#define __counted_by(x)
#define fallthrough __attribute__((fallthrough))
#define likely(x) __builtin_expect(!!(x), 1)
#define unlikely(x) __builtin_expect(!!(x), 0)
#define READ_ONCE(x) (*(const volatile __typeof__(x) *)&(x))
#define WRITE_ONCE(x, v) (*(volatile __typeof__(x) *)&(x) = (v))
#define barrier() __asm__ volatile("" ::: "memory")
#define mb() __sync_synchronize()
#define wmb() __sync_synchronize()
#define rmb() __sync_synchronize()
#define dma_wmb() __sync_synchronize()
#define EXPORT_SYMBOL(x) struct __hack
#define EXPORT_SYMBOL_GPL(x) struct __hack
#define MODULE_DEVICE_TABLE(a, b) struct __hack
#define MODULE_AUTHOR(x) struct __hack
#define MODULE_DESCRIPTION(x) struct __hack
#define MODULE_LICENSE(x) struct __hack
#define MODULE_FIRMWARE(x) struct __hack
#define MODULE_PARM_DESC(a, b) struct __hack
#define module_param_named(a, b, c, d) struct __hack
#define module_param(a, b, c) struct __hack
#define THIS_MODULE NULL
#define KBUILD_MODNAME "rtw89"
#define GFP_KERNEL 0u
#define GFP_ATOMIC 0u
#define __GFP_ZERO 0u
#define PAGE_SIZE 4096
#define ENOTSUPP 524
typedef unsigned long kernel_ulong_t;
#define BITS_PER_LONG 64
#define BIT(n) (1UL << (n))
#define BIT_ULL(n) (1ULL << (n))
#define GENMASK(h, l) ((~0UL << (l)) & (~0UL >> (63 - (h))))
#define GENMASK_ULL(h, l) GENMASK(h, l)
#define BITS_TO_LONGS(n) (((n) + 63) / 64)
#define DECLARE_BITMAP(n, b) unsigned long n[BITS_TO_LONGS(b)]
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define container_of(p, t, m) ((t *)((char *)(p) - offsetof(t, m)))
#define struct_size(p, m, n) (sizeof(*(p)) + sizeof((p)->m[0]) * (n))
#define struct_size_t(t, m, n) struct_size((t *)NULL, m, n)
#define sizeof_field(t, m) sizeof(((t *)0)->m)
#define offsetofend(t, m) (offsetof(t, m) + sizeof_field(t, m))
#define struct_group(name, ...) union { struct { __VA_ARGS__ }; struct { __VA_ARGS__ } name; }
#define struct_group_tagged(tag, name, ...) union { struct { __VA_ARGS__ }; struct tag { __VA_ARGS__ } name; }
#define static_assert _Static_assert
#define BUILD_BUG_ON(c) ((void)sizeof(char[1 - 2 * !!(c)]))
#define BUILD_BUG_ON_MSG(c, m) do { } while (0)
#define BUILD_BUG_ON_ZERO(c) 0
#define WARN_ON(c) ({ bool _w = !!(c); if (_w) fprintf(stderr, "unexpected: %s (%s:%d)\n", #c, __FILE__, __LINE__); _w; })
#define WARN_ON_ONCE(c) ({ static bool _o; bool _w1 = !!(c); if (_w1 && !_o) { _o = true; WARN_ON(#c[0]); } _w1; })
#define WARN(c, ...) ({ bool _w = !!(c); if (_w) fprintf(stderr, __VA_ARGS__); _w; })
#define WARN_ONCE(c, ...) WARN(c, __VA_ARGS__)
#define min(a, b) ({ __typeof__(a) _a = (a); __typeof__(b) _b = (b); _a < _b ? _a : _b; })
#define max(a, b) ({ __typeof__(a) _a = (a); __typeof__(b) _b = (b); _a > _b ? _a : _b; })
#define min_t(t, a, b) ({ t _a = (a), _b = (b); _a < _b ? _a : _b; })
#define max_t(t, a, b) ({ t _a = (a), _b = (b); _a > _b ? _a : _b; })
#define min3(a, b, c) min(min(a, b), c)
#define max3(a, b, c) max(max(a, b), c)
#define clamp(v, l, h) min(max(v, l), h)
#define clamp_t(t, v, l, h) min_t(t, max_t(t, v, l), h)
#define swap(a, b) do { __typeof__(a) _s = (a); (a) = (b); (b) = _s; } while (0)
#define DIV_ROUND_UP(a, b) (((a) + (b) - 1) / (b))
#define __KERNEL_DIV_ROUND_UP DIV_ROUND_UP
#define BITS_PER_TYPE(t) (sizeof(t) * 8)
#define flex_array_size(p, m, n) (sizeof((p)->m[0]) * (n))
#define typecheck(t, x) ({ t _d; __typeof__(x) _e; (void)(&_d == &_e); 1; })
#define DIV_ROUND_DOWN_ULL(a, b) ((u64)(a) / (b))
#define DIV_ROUND_CLOSEST(x, d) ({ __typeof__(x) _x = (x); __typeof__(d) _d = (d); ((__typeof__(x))-1 > 0 || _x > 0) ? (_x + _d / 2) / _d : (_x - _d / 2) / _d; })
#define do_div(n, b) ({ u32 _r = (u32)((n) % (b)); (n) /= (b); _r; })
static inline u64 div_u64(u64 a, u32 b) { return a / b; } static inline s64 div_s64(s64 a, s32 b) { return a / b; }
#define ALIGN(x, a) (((x) + (a) - 1) & ~((__typeof__(x))(a) - 1))
#define ALIGN_DOWN(x, a) ((x) & ~((__typeof__(x))(a) - 1))
#define IS_ALIGNED(x, a) (!((x) & ((a) - 1)))
#define PTR_ALIGN(p, a) ((__typeof__(p))ALIGN((unsigned long)(p), (a)))
#define round_up(x, y) ((((x) - 1) | ((y) - 1)) + 1)
#define round_down(x, y) ((x) & ~((y) - 1))
#define roundup(x, y) ((((x) + (y) - 1) / (y)) * (y))
#define upper_32_bits(n) ((u32)((u64)(n) >> 32))
#define lower_32_bits(n) ((u32)(n))
#define abs_diff(a, b) ((a) > (b) ? (a) - (b) : (b) - (a))
#define IS_ERR(p) ((unsigned long)(p) >= (unsigned long)-4095)
#define IS_ERR_OR_NULL(p) (!(p) || IS_ERR(p))
#define PTR_ERR(p) ((long)(p))
#define ERR_PTR(e) ((void *)(long)(e))
#define IS_ENABLED(x) 0
#define U8_MAX 0xff
#define S8_MAX 127
#define S8_MIN (-128)
#define U16_MAX 0xffff
#define U32_MAX 0xffffffffu
#define U64_MAX (~0ull)
#define BITS_PER_BYTE 8
#define DECLARE_FLEX_ARRAY(t, n) struct { struct { } __e_##n; t n[]; }
#define S32_MAX 0x7fffffff
#define USEC_PER_MSEC 1000
#define cpu_to_le16(x) ((__le16)(x))
#define cpu_to_le32(x) ((__le32)(x))
#define cpu_to_le64(x) ((__le64)(x))
#define le16_to_cpu(x) ((u16)(x))
#define le32_to_cpu(x) ((u32)(x))
#define le64_to_cpu(x) ((u64)(x))
#define cpu_to_be16(x) ((__be16)__builtin_bswap16((u16)(x)))
#define be16_to_cpu(x) __builtin_bswap16((u16)(x))
#define cpu_to_be32(x) __builtin_bswap32((u32)(x))
#define be32_to_cpu(x) __builtin_bswap32((u32)(x))
#define htons cpu_to_be16
#define ntohs be16_to_cpu
static inline u16 get_unaligned_le16(const void *p) { u16 v; memcpy(&v, p, 2); return v; } static inline u32 get_unaligned_be32(const void *p) { const u8 *b = p; return (u32)b[0] << 24 | (u32)b[1] << 16 | (u32)b[2] << 8 | b[3]; } static inline u32 get_unaligned_le32(const void *p) { u32 v; memcpy(&v, p, 4); return v; }
static inline void put_unaligned_le16(u16 v, void *p) { memcpy(p, &v, 2); } static inline void put_unaligned_le32(u32 v, void *p) { memcpy(p, &v, 4); }
static inline u32 le32_to_cpup(const __le32 *p) { return *p; } static inline u16 le16_to_cpup(const __le16 *p) { return *p; } static inline void le16_add_cpu(__le16 *p, u16 v) { *p = (u16)(*p + v); }
/* fields of registers */
#define __bf_shf(m) (__builtin_ffsll((long long)(m)) - 1)
#define FIELD_PREP(m, v) ((__typeof__(m))(((u64)(v) << __bf_shf(m)) & (m)))
#define FIELD_PREP_CONST(m, v) (((u64)(v) << __builtin_ctzll(m)) & (m))
#define FIELD_GET(m, r) ((__typeof__(m))(((r) & (m)) >> __bf_shf(m)))
#define FIELD_MAX(m) ((__typeof__(m))((m) >> __bf_shf(m)))
#define FIELD_FIT(m, v) (!((((u64)(v)) << __bf_shf(m)) & ~(u64)(m)))
#define BF_(t, n) static __always_inline t n##_encode_bits(u64 v, t f) { return (t)((v << __bf_shf(f)) & f); } static __always_inline t n##_get_bits(t v, t f) { return (t)((v & f) >> __bf_shf(f)); } static __always_inline t n##_replace_bits(t o, u64 v, t f) { return (t)((o & (t)~f) | n##_encode_bits(v, f)); } static __always_inline void n##p_replace_bits(t *p, u64 v, t f) { *p = n##_replace_bits(*p, v, f); }
BF_(u8, u8) BF_(u16, u16) BF_(u32, u32) BF_(u64, u64) BF_(__le16, le16) BF_(__le32, le32) BF_(__le64, le64)
#define hweight8(x) ((unsigned)__builtin_popcount((u8)(x)))
#define hweight16(x) ((unsigned)__builtin_popcount((u16)(x)))
#define hweight32(x) ((unsigned)__builtin_popcount((u32)(x)))
#define hweight_long(x) ((unsigned)__builtin_popcountl(x))
static inline unsigned long __ffs(unsigned long x) { return (unsigned long)__builtin_ctzl(x); } static inline int __ffs64(u64 x) { return __builtin_ctzll(x); } static inline int fls(unsigned x) { return x ? 32 - __builtin_clz(x) : 0; } static inline int ffs_(int x) { return __builtin_ffs(x); } static inline int fls64(u64 x) { return x ? 64 - __builtin_clzll(x) : 0; } static inline int ilog2(u64 x) { return fls64(x) - 1; } static inline unsigned long __fls(unsigned long x) { return 63ul - (unsigned long)__builtin_clzl(x); }
#define ffs(x) __builtin_ffs(x)
static inline s32 sign_extend32(u32 v, int i) { u8 s = (u8)(31 - i); return (s32)(v << s) >> s; } static inline s64 sign_extend64(u64 v, int i) { u8 s = (u8)(63 - i); return (s64)(v << s) >> s; }
static inline void set_bit(unsigned long n, volatile unsigned long *a) { a[n / 64] |= 1ul << n % 64; } static inline void clear_bit(unsigned long n, volatile unsigned long *a) { a[n / 64] &= ~(1ul << n % 64); } static inline bool test_bit(unsigned long n, const volatile unsigned long *a) { return a[n / 64] >> n % 64 & 1; }
static inline bool test_and_set_bit(unsigned long n, volatile unsigned long *a) { bool r = test_bit(n, a); set_bit(n, a); return r; } static inline bool test_and_clear_bit(unsigned long n, volatile unsigned long *a) { bool r = test_bit(n, a); clear_bit(n, a); return r; }
#define __set_bit set_bit
#define __clear_bit clear_bit
#define __test_and_set_bit test_and_set_bit
#define __test_and_clear_bit test_and_clear_bit
static inline unsigned long find_next_bit(const unsigned long *a, unsigned long n, unsigned long i) { while (i < n && !test_bit(i, a)) i++; return i; } static inline unsigned long find_next_zero_bit(const unsigned long *a, unsigned long n, unsigned long i) { while (i < n && test_bit(i, a)) i++; return i; }
#define find_first_bit(a, n) find_next_bit(a, n, 0)
#define find_first_zero_bit(a, n) find_next_zero_bit(a, n, 0)
#define for_each_set_bit(b, a, n) for ((b) = (__typeof__(b))find_first_bit((a), (n)); (b) < (n); (b) = (__typeof__(b))find_next_bit((a), (n), (unsigned long)(b) + 1))
#define bitmap_zero(d, n) memset(d, 0, BITS_TO_LONGS(n) * 8)
#define bitmap_fill(d, n) memset(d, 0xff, BITS_TO_LONGS(n) * 8)
#define bitmap_copy(d, s, n) memcpy(d, s, BITS_TO_LONGS(n) * 8)
static inline unsigned bitmap_weight(const unsigned long *a, unsigned n) { unsigned r = 0; for (unsigned i = 0; i < n; i++) r += test_bit(i, a); return r; } static inline bool bitmap_empty(const unsigned long *a, unsigned n) { return !bitmap_weight(a, n); }
static inline void bitmap_or(unsigned long *d, const unsigned long *a, const unsigned long *b, unsigned n) { for (unsigned i = 0; i < BITS_TO_LONGS(n); i++) d[i] = a[i] | b[i]; }
/* memory */
#define kmalloc(n, f) malloc(n)
#define kzalloc(n, f) calloc(1, n)
#define kcalloc(n, s, f) calloc(n, s)
#define kmalloc_array(n, s, f) calloc(n, s)
#define kfree(p) free((void *)(p))
#define vzalloc(n) calloc(1, n)
#define vmalloc(n) malloc(n)
#define vfree(p) free(p)
#define kfree_rcu(p, m) free(p)
#define kfree_rcu_mightsleep(p) free(p)
static inline void *kmemdup(const void *s, size_t n, gfp_t f) { (void)f; void *p = malloc(n); return p ? memcpy(p, s, n) : p; }
static inline size_t strscpy(char *d, const char *s, size_t n) { size_t l = strlen(s); if (!n) return 0; if (l >= n) l = n - 1; memcpy(d, s, l); d[l] = 0; return l; }
int scnprintf(char *b, size_t n, const char *f, ...) __printf(3, 4);
/* lists */
struct list_head { struct list_head *next, *prev; }; struct hlist_node { struct hlist_node *next, **pprev; }; struct rcu_head { void *x; };
#define LIST_HEAD_INIT(n) { &(n), &(n) }
#define LIST_HEAD(n) struct list_head n = LIST_HEAD_INIT(n)
static inline void INIT_LIST_HEAD(struct list_head *l) { l->next = l->prev = l; } static inline void __list_add(struct list_head *n, struct list_head *p, struct list_head *x) { x->prev = n; n->next = x; n->prev = p; p->next = n; }
static inline void list_add(struct list_head *n, struct list_head *h) { __list_add(n, h, h->next); } static inline void list_add_tail(struct list_head *n, struct list_head *h) { __list_add(n, h->prev, h); } static inline void list_del(struct list_head *n) { n->next->prev = n->prev; n->prev->next = n->next; n->next = n->prev = NULL; }
static inline void list_del_init(struct list_head *n) { n->next->prev = n->prev; n->prev->next = n->next; INIT_LIST_HEAD(n); } static inline bool list_empty(const struct list_head *h) { return h->next == h; } static inline void list_move_tail(struct list_head *n, struct list_head *h) { n->next->prev = n->prev; n->prev->next = n->next; list_add_tail(n, h); } static inline void list_move(struct list_head *n, struct list_head *h) { n->next->prev = n->prev; n->prev->next = n->next; list_add(n, h); }
static inline void list_splice_init(struct list_head *l, struct list_head *h) { if (list_empty(l)) return; struct list_head *a = l->next, *b = l->prev, *x = h->next; a->prev = h; h->next = a; b->next = x; x->prev = b; INIT_LIST_HEAD(l); } static inline void list_splice(struct list_head *l, struct list_head *h) { struct list_head t = *l; if (list_empty(l)) return; (void)t; struct list_head *a = l->next, *b = l->prev, *x = h->next; a->prev = h; h->next = a; b->next = x; x->prev = b; }
#define list_entry(p, t, m) container_of(p, t, m)
#define list_first_entry(h, t, m) list_entry((h)->next, t, m)
#define list_last_entry(h, t, m) list_entry((h)->prev, t, m)
#define list_first_entry_or_null(h, t, m) (list_empty(h) ? NULL : list_first_entry(h, t, m))
#define list_next_entry(p, m) list_entry((p)->m.next, __typeof__(*(p)), m)
#define list_for_each_entry(p, h, m) for (p = list_first_entry(h, __typeof__(*p), m); &p->m != (h); p = list_next_entry(p, m))
#define list_for_each_entry_rcu(p, h, m, ...) list_for_each_entry(p, h, m)
#define list_for_each_entry_safe(p, n, h, m) for (p = list_first_entry(h, __typeof__(*p), m), n = list_next_entry(p, m); &p->m != (h); p = n, n = list_next_entry(n, m))
#define list_add_tail_rcu list_add_tail
#define list_del_rcu list_del
/* locks: almost nothing to do in one thread */
typedef struct { int x; } spinlock_t; struct mutex { int x; }; struct lock_class_key { int x; };
#define spin_lock_init(l) ((void)(l))
#define spin_lock(l) ((void)(l))
#define spin_unlock(l) ((void)(l))
#define spin_lock_bh(l) ((void)(l))
#define spin_unlock_bh(l) ((void)(l))
#define spin_lock_irq(l) ((void)(l))
#define spin_unlock_irq(l) ((void)(l))
#define spin_lock_irqsave(l, f) ((void)(l), (f) = 0)
#define spin_unlock_irqrestore(l, f) ((void)(l), (void)(f))
#define mutex_init(l) ((void)(l))
#define mutex_destroy(l) ((void)(l))
extern int locked;      /* who waits while it holds a mutex must not let other work start */
#define mutex_lock(l) ((void)(l), locked++)
#define mutex_unlock(l) ((void)(l), locked--)
#define lockdep_assert_held(l) ((void)(l))
#define lockdep_assert_wiphy(l) ((void)(l))
#define lockdep_is_held(l) 1
#define local_bh_disable() ((void)0)
#define local_bh_enable() ((void)0)
#define rcu_read_lock() ((void)0)
#define rcu_read_unlock() ((void)0)
#define synchronize_rcu() ((void)0)
#define rcu_dereference(p) (p)
#define rcu_dereference_protected(p, c) (p)
#define rcu_access_pointer(p) (p)
#define rcu_assign_pointer(p, v) ((p) = (v))
#define RCU_INIT_POINTER(p, v) ((p) = (v))
#define atomic_set(a, n) ((a)->v = (n))
#define atomic_read(a) ((a)->v)
#define atomic_inc(a) ((a)->v++)
#define atomic_dec(a) ((a)->v--)
#define atomic_inc_return(a) (++(a)->v)
static inline int atomic_cmpxchg(atomic_t *a, int o, int n) { int r = a->v; if (r == o) a->v = n; return r; }
static inline s64 atomic64_inc_return(atomic64_t *a) { return ++a->counter; }
static inline u64 div_u64_rem(u64 a, u32 b, u32 *r) { *r = (u32)(a % b); return a / b; }
static inline const void *memchr_inv(const void *p, int c, size_t n) { for (const u8 *b = p; n--; b++) if (*b != (u8)c) return b; return NULL; }
#define round_jiffies_relative(x) (x)
/* time, work, waiting: loop.c */
#define HZ 1000
#define jiffies ((unsigned long)now_ms())
u64 now_us(void); static inline u64 now_ms(void) { return now_us() / 1000; }
#define msecs_to_jiffies(x) ((unsigned long)(x))
#define usecs_to_jiffies(x) ((unsigned long)(x) / 1000)
#define jiffies_to_msecs(x) ((unsigned)(x))
#define time_after(a, b) ((long)((b) - (a)) < 0)
#define time_before(a, b) time_after(b, a)
#define time_is_before_jiffies(a) time_after(jiffies, a)
#define time_is_after_jiffies(a) time_before(jiffies, a)
static inline ktime_t ktime_get(void) { return (ktime_t)now_us() * 1000; } static inline u64 ktime_get_ns(void) { return now_us() * 1000; } static inline u64 ktime_get_boottime_ns(void) { return now_us() * 1000; } static inline s64 ktime_ms_delta(ktime_t a, ktime_t b) { return (a - b) / 1000000; } static inline s64 ktime_us_delta(ktime_t a, ktime_t b) { return (a - b) / 1000; }
void udelay(unsigned long us); void fsleep(unsigned long us);
#define mdelay(x) udelay((x) * 1000ul)
#define msleep(x) fsleep((x) * 1000ul)
#define usleep_range(a, b) fsleep(a)
extern bool pretend;      /* no card: only walks the way through the code, to find mistakes in ours */
#define read_poll_timeout(op, val, cond, sleep_us, timeout_us, before, ...) ({ u64 _end = now_us() + (timeout_us); unsigned long _s = (sleep_us); if ((before) && _s) udelay(_s); for (;;) { (val) = op(__VA_ARGS__); if ((cond) || pretend) break; if ((timeout_us) && now_us() > _end) { (val) = op(__VA_ARGS__); break; } udelay(_s ? _s / 4 + 1 : 1); } (cond) || pretend ? 0 : -ETIMEDOUT; })
#define read_poll_timeout_atomic(op, val, cond, d, t, b, ...) read_poll_timeout(op, val, cond, d, t, b, __VA_ARGS__)
struct work_struct; typedef void (*work_func_t)(struct work_struct *); struct work_struct { work_func_t func; struct list_head l; bool queued; }; struct delayed_work { struct work_struct work; struct list_head t; u64 at; bool timed; }; struct workqueue_struct { int x; }; struct completion { unsigned done; };
#define INIT_WORK(w, f) init_work(w, f)
#define INIT_DELAYED_WORK(w, f) init_delayed_work(w, f)
#define to_delayed_work(w) container_of(w, struct delayed_work, work)
void init_work(struct work_struct *w, work_func_t f); void init_delayed_work(struct delayed_work *w, work_func_t f); bool schedule_work(struct work_struct *w); bool schedule_delayed_work(struct delayed_work *w, unsigned long ms); bool cancel_work_sync(struct work_struct *w); bool cancel_delayed_work(struct delayed_work *w);
#define cancel_delayed_work_sync(w) cancel_delayed_work(w)
#define queue_work(q, w) schedule_work(w)
#define queue_delayed_work(q, w, d) schedule_delayed_work(w, d)
#define mod_delayed_work(q, w, d) (cancel_delayed_work(w), schedule_delayed_work(w, d))
#define delayed_work_pending(w) ((w)->timed || (w)->work.queued)
#define work_pending(w) ((w)->queued)
void flush_work(struct work_struct *w);
#define flush_delayed_work(w) flush_work(&(w)->work)
#define flush_workqueue(q) ((void)(q))
static struct workqueue_struct wq_one __maybe_unused;
#define WQ_UNBOUND 0
#define WQ_HIGHPRI 0
#define alloc_workqueue(...) (&wq_one)
#define destroy_workqueue(q) ((void)(q))
static inline void init_completion(struct completion *c) { c->done = 0; } static inline void reinit_completion(struct completion *c) { c->done = 0; } static inline void complete(struct completion *c) { c->done++; } static inline void complete_all(struct completion *c) { c->done = 1u << 30; }
unsigned long wait_for_completion_timeout(struct completion *c, unsigned long ms);
#define wait_for_completion(c) ((void)wait_for_completion_timeout(c, 3600000))
void loop_once(u64 until_us);      /* serves interrupts and work; returns at the latest then */
/* messages */
struct device; extern int verbose; void say_dev(const char *level, const char *f, ...) __printf(2, 3);
#define dev_err(d, ...) ((void)(d), say_dev("error", __VA_ARGS__))
#define dev_warn(d, ...) ((void)(d), say_dev("warning", __VA_ARGS__))
#define dev_info(d, ...) ((void)(d), say_dev("info", __VA_ARGS__))
#define dev_dbg(d, ...) ((void)0)
#define dev_err_probe(d, e, ...) (dev_err(d, __VA_ARGS__), (e))
#define pr_err(...) say_dev("error", __VA_ARGS__)
#define pr_info(...) say_dev("info", __VA_ARGS__)
#define print_hex_dump_bytes(...) ((void)0)
#define print_hex_dump(...) ((void)0)
/* random, averages */
u32 get_random_u32(void); void get_random_bytes(void *p, size_t n); static inline void get_random_mask_addr(u8 *b, const u8 *a, const u8 *m) { get_random_bytes(b, 6); for (int i = 0; i < 6; i++) b[i] = (u8)((b[i] & ~m[i]) | (a[i] & m[i])); }
#define DECLARE_EWMA(name, prec, wr) struct ewma_##name { unsigned long internal; }; static inline void ewma_##name##_init(struct ewma_##name *e) { e->internal = 0; } static inline unsigned long ewma_##name##_read(const struct ewma_##name *e) { return e->internal >> (prec); } static inline void ewma_##name##_add(struct ewma_##name *e, unsigned long v) { unsigned long i = e->internal; e->internal = i ? ((i * ((wr) - 1)) + (v << (prec))) / (wr) : v << (prec); }
struct seq_file { int x; };
#define seq_printf(m, ...) ((void)(m), (void)printf(__VA_ARGS__))
#define seq_puts(m, s) ((void)(m), (void)fputs(s, stdout))
#include "net.h"
#include "pci.h"
#include "mac80211.h"
