/* One loop serves everything: the interrupts of the card, work that was put off, and timers. Who waits runs it meanwhile. */
#include "all.h"
#include "krox.h"
#include <stdarg.h>
#include <time.h>
int verbose; static LIST_HEAD(works); static LIST_HEAD(timers); static struct napi_struct *nap; int locked;
u64 now_us(void) { static u64 first; struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); u64 u = (u64)t.tv_sec * 1000000 + (u64)t.tv_nsec / 1000; if (!first) first = u - 1000000; return u - first; }
void udelay(unsigned long us) { u64 e = now_us() + us; if (us > 200) { struct timespec t = { (time_t)(us / 1000000), (long)(us % 1000000) * 1000 }; nanosleep(&t, NULL); } while (now_us() < e) {} }
void fsleep(unsigned long us) { udelay(us); }
void init_work(struct work_struct *w, work_func_t f) { w->func = f; w->queued = false; INIT_LIST_HEAD(&w->l); }
void init_delayed_work(struct delayed_work *w, work_func_t f) { init_work(&w->work, f); w->timed = false; INIT_LIST_HEAD(&w->t); }
bool schedule_work(struct work_struct *w) { if (w->queued) return false; w->queued = true; list_add_tail(&w->l, &works); return true; }
bool schedule_delayed_work(struct delayed_work *w, unsigned long ms) { if (w->timed || w->work.queued) return false; if (!ms) return schedule_work(&w->work); w->timed = true; w->at = now_us() + (u64)ms * 1000; list_add_tail(&w->t, &timers); return true; }
bool cancel_work_sync(struct work_struct *w) { if (!w->queued) return false; w->queued = false; list_del_init(&w->l); return true; }
bool cancel_delayed_work(struct delayed_work *w) { bool r = cancel_work_sync(&w->work); if (w->timed) { w->timed = false; list_del_init(&w->t); r = true; } return r; }
void flush_work(struct work_struct *w) { if (cancel_work_sync(w)) w->func(w); }
void napi_schedule(struct napi_struct *n) { if (!n->on) return; n->asked = true; nap = n; }
static void irqs(void) { struct pci_dev *d = &card; if (d->hard && d->hard(d->irq, d->who) == IRQ_WAKE_THREAD && d->soft) d->soft(d->irq, d->who); for (int i = 0; i < 64 && nap && nap->on && nap->asked; i++) nap->poll(nap, NAPI_POLL_WEIGHT); }
/* While somebody holds the lock of the driver no work starts, as it would have to wait for it. Interrupts are served all the same. */
void loop_once(u64 until) {
    irqs(); u64 n = now_us(), next = until; struct delayed_work *w, *x; list_for_each_entry_safe(w, x, &timers, t) { if (w->at <= n) { w->timed = false; list_del_init(&w->t); schedule_work(&w->work); } else next = min(next, w->at); }
    if (!locked && !list_empty(&works)) { struct work_struct *k = list_first_entry(&works, struct work_struct, l); cancel_work_sync(k); k->func(k); return; }
    if (next > n) host_wait(min(next - n, host_rest));
}
unsigned long wait_for_completion_timeout(struct completion *c, unsigned long ms) { u64 e = now_us() + (u64)ms * 1000; while (!c->done && now_us() < e) loop_once(e); if (!c->done) return 0; c->done--; return max(1ul, (unsigned long)(now_us() < e ? (e - now_us()) / 1000 : 0)); }
void say_dev(const char *lv, const char *f, ...) { va_list a; va_start(a, f); fprintf(stderr, "[%7.3f] card %s: ", (double)now_us() / 1e6 - 1, lv); vfprintf(stderr, f, a); va_end(a); size_t n = strlen(f); if (!n || f[n - 1] != '\n') fputc('\n', stderr); }
int scnprintf(char *b, size_t n, const char *f, ...) { va_list a; va_start(a, f); int r = vsnprintf(b, n, f, a); va_end(a); return r >= (int)n ? (int)n - 1 : r; }
/* ---- packets: all of them lie in the memory the card may reach ---- */
struct sk_buff *dev_alloc_skb(unsigned n) { enum { ROOM = 64 }; struct sk_buff *s = calloc(1, sizeof *s); u8 *p = s ? arena_get(n + ROOM + 320) : NULL; if (!p) { free(s); return NULL; } s->head = p; s->data = p + ROOM; s->end_ = p + n + ROOM + 320; INIT_LIST_HEAD(&s->list); return s; }
void kfree_skb(struct sk_buff *s) { if (!s) return; arena_put(s->head); free(s); }
struct sk_buff *skb_copy(const struct sk_buff *s, gfp_t f) { (void)f; struct sk_buff *n = dev_alloc_skb((unsigned)(s->end_ - s->head)); if (!n) return n; n->data = n->head + (s->data - s->head); memcpy(skb_put(n, s->len), s->data, s->len); memcpy(n->cb, s->cb, sizeof n->cb); n->priority = s->priority; n->protocol = s->protocol; n->queue_mapping = s->queue_mapping; n->mac = s->mac; n->net = s->net; return n; }
int pskb_expand_head(struct sk_buff *s, int h, int t, gfp_t f) { (void)f; unsigned room = skb_headroom(s), n = s->len; u8 *p = arena_get(room + (unsigned)h + n + skb_tailroom(s) + (unsigned)t); if (!p) return -ENOMEM; u8 *d = p + room + h; memcpy(d, s->data, n); s->end_ = d + n + skb_tailroom(s) + t; s->mac = (u16)(s->mac + h); s->net = (u16)(s->net + h); arena_put(s->head); s->head = p; s->data = d; return 0; }
void skb_over(const struct sk_buff *s, const char *w) { fprintf(stderr, "packet too small for %s: room %u, %u used, %u behind\n", w, skb_headroom(s), s->len, skb_tailroom(s)); abort(); }
u32 get_random_u32(void) { u32 v; get_random_bytes(&v, 4); return v; }
void get_random_bytes(void *p, size_t n) { static FILE *f; if (!f) f = fopen("/dev/urandom", "rb"); if (!f || fread(p, 1, n, f) != n) { fprintf(stderr, "no random numbers\n"); exit(1); } }
const u8 *cfg80211_find_ie(u8 id, const u8 *p, int n) { while (n >= 2 && n >= p[1] + 2) { if (*p == id) return p; n -= p[1] + 2; p += p[1] + 2; } return NULL; }
const struct element *cfg80211_find_elem(u8 id, const u8 *p, int n) { return (const struct element *)cfg80211_find_ie(id, p, n); }
