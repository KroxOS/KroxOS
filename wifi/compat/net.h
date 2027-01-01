/* packets */
#pragma once
struct net_device { int x; }; struct sk_buff { struct sk_buff *next, *prev; struct list_head list; u8 *head, *data, *tail_, *end_; unsigned len; u16 mac, net, protocol; u16 queue_mapping; u32 priority; u8 ip_summed; char cb[64] __aligned(8); };
struct sk_buff_head { struct sk_buff *next, *prev; u32 qlen; spinlock_t lock; };
#define CHECKSUM_NONE 0
#define CHECKSUM_UNNECESSARY 1
struct sk_buff *dev_alloc_skb(unsigned n); void kfree_skb(struct sk_buff *s); struct sk_buff *skb_copy(const struct sk_buff *s, gfp_t f);
#define alloc_skb(n, f) dev_alloc_skb(n)
#define dev_kfree_skb(s) kfree_skb(s)
#define dev_kfree_skb_any(s) kfree_skb(s)
#define dev_kfree_skb_irq(s) kfree_skb(s)
#define skb_clone skb_copy
void skb_over(const struct sk_buff *s, const char *what);
static inline u8 *skb_tail_pointer(const struct sk_buff *s) { return s->data + s->len; } static inline unsigned skb_headroom(const struct sk_buff *s) { return (unsigned)(s->data - s->head); } static inline unsigned skb_tailroom(const struct sk_buff *s) { return (unsigned)(s->end_ - s->data - s->len); }
static inline void *skb_put(struct sk_buff *s, unsigned n) { void *p = s->data + s->len; if (n > skb_tailroom(s)) skb_over(s, "put"); s->len += n; return p; } static inline void *skb_put_zero(struct sk_buff *s, unsigned n) { return memset(skb_put(s, n), 0, n); } static inline void *skb_put_data(struct sk_buff *s, const void *d, unsigned n) { return memcpy(skb_put(s, n), d, n); }
static inline void skb_put_u8(struct sk_buff *s, u8 v) { *(u8 *)skb_put(s, 1) = v; }
static inline void *skb_push(struct sk_buff *s, unsigned n) { if (n > skb_headroom(s)) skb_over(s, "push"); s->data -= n; s->len += n; return s->data; } static inline void *skb_pull(struct sk_buff *s, unsigned n) { if (n > s->len) return NULL; s->len -= n; return s->data += n; } static inline void skb_reserve(struct sk_buff *s, unsigned n) { s->data += n; } static inline void skb_trim(struct sk_buff *s, unsigned n) { if (n < s->len) s->len = n; }
static inline void skb_reset_mac_header(struct sk_buff *s) { s->mac = (u16)(s->data - s->head); } static inline u8 *skb_mac_header(const struct sk_buff *s) { return s->head + s->mac; } static inline void skb_set_queue_mapping(struct sk_buff *s, u16 q) { s->queue_mapping = q; } static inline u16 skb_get_queue_mapping(const struct sk_buff *s) { return s->queue_mapping; } static inline unsigned skb_headlen(const struct sk_buff *s) { return s->len; }
static inline bool skb_is_nonlinear(const struct sk_buff *s) { (void)s; return false; } static inline int skb_linearize(struct sk_buff *s) { (void)s; return 0; }
static inline void skb_queue_head_init(struct sk_buff_head *q) { q->next = q->prev = (struct sk_buff *)q; q->qlen = 0; } static inline u32 skb_queue_len(const struct sk_buff_head *q) { return q->qlen; } static inline bool skb_queue_empty(const struct sk_buff_head *q) { return !q->qlen; }
#define __skb_queue_head_init skb_queue_head_init
static inline void skb_queue_tail(struct sk_buff_head *q, struct sk_buff *s) { s->next = (struct sk_buff *)q; s->prev = q->prev; q->prev->next = s; q->prev = s; q->qlen++; } static inline void skb_queue_head(struct sk_buff_head *q, struct sk_buff *s) { s->prev = (struct sk_buff *)q; s->next = q->next; q->next->prev = s; q->next = s; q->qlen++; } static inline void skb_unlink(struct sk_buff *s, struct sk_buff_head *q) { s->next->prev = s->prev; s->prev->next = s->next; s->next = s->prev = NULL; q->qlen--; }
static inline struct sk_buff *skb_peek(const struct sk_buff_head *q) { return q->qlen ? q->next : NULL; } static inline struct sk_buff *skb_dequeue(struct sk_buff_head *q) { struct sk_buff *s = skb_peek(q); if (s) skb_unlink(s, q); return s; }
static inline void skb_queue_purge(struct sk_buff_head *q) { struct sk_buff *s; while ((s = skb_dequeue(q))) kfree_skb(s); } static inline void skb_queue_splice_init(struct sk_buff_head *a, struct sk_buff_head *b) { struct sk_buff *s; while ((s = skb_dequeue(a))) skb_queue_tail(b, s); }
#define __skb_queue_tail skb_queue_tail
#define __skb_dequeue skb_dequeue
#define __skb_unlink skb_unlink
#define __skb_queue_purge skb_queue_purge
#define skb_queue_splice_tail_init skb_queue_splice_init
#define skb_queue_walk(q, s) for (s = (q)->next; s != (struct sk_buff *)(q); s = s->next)
#define skb_queue_walk_safe(q, s, n) for (s = (q)->next, n = s->next; s != (struct sk_buff *)(q); s = n, n = s->next)
/* addresses */
#define ETH_ALEN 6
#define ETH_P_IP 0x0800
#define ETH_P_IPV6 0x86dd
#define ETH_P_ARP 0x0806
#define ETH_P_PAE 0x888e
#define IPPROTO_UDP_ 17
struct ethhdr { u8 h_dest[6], h_source[6]; __be16 h_proto; } __packed; struct iphdr { u8 ihl : 4, version : 4, tos; __be16 tot_len, id, frag_off; u8 ttl, protocol; __sum16 check; __be32 saddr, daddr; }; struct udphdr { __be16 source, dest, len; __sum16 check; }; struct arphdr { __be16 ar_hrd, ar_pro; u8 ar_hln, ar_pln; __be16 ar_op; };
#ifndef IPPROTO_UDP
#define IPPROTO_UDP 17
#endif
static inline void ether_addr_copy(u8 *d, const u8 *s) { memcpy(d, s, 6); } static inline bool ether_addr_equal(const u8 *a, const u8 *b) { return !memcmp(a, b, 6); } static inline bool is_zero_ether_addr(const u8 *a) { return !memcmp(a, "\0\0\0\0\0", 6); } static inline bool is_multicast_ether_addr(const u8 *a) { return a[0] & 1; } static inline bool is_broadcast_ether_addr(const u8 *a) { return !memcmp(a, "\xff\xff\xff\xff\xff\xff", 6); } static inline bool is_valid_ether_addr(const u8 *a) { return !is_multicast_ether_addr(a) && !is_zero_ether_addr(a); } static inline void eth_zero_addr(u8 *a) { memset(a, 0, 6); } static inline void eth_broadcast_addr(u8 *a) { memset(a, 0xff, 6); }
#define ARPHRD_ETHER 1
#define ARPOP_REPLY 2
#define IPPROTO_ICMP 1
static const u8 rfc1042_header[6] __aligned(2) __maybe_unused = { 0xaa, 0xaa, 3, 0, 0, 0 };
/* Where the network header is: whoever hands a packet down says so with skb_set_network_header. */
static inline void skb_set_network_header(struct sk_buff *s, int off) { s->net = (u16)(s->data - s->head + off); } static inline struct iphdr *ip_hdr(const struct sk_buff *s) { return (struct iphdr *)(s->head + s->net); } static inline struct udphdr *udp_hdr(const struct sk_buff *s) { return (struct udphdr *)(s->head + s->net + ip_hdr(s)->ihl * 4); }
int pskb_expand_head(struct sk_buff *s, int head, int tail, gfp_t f);
/* receiving in portions */
struct napi_struct { int (*poll)(struct napi_struct *, int); bool on, asked; }; 
static inline void netif_napi_add(struct net_device *d, struct napi_struct *n, int (*f)(struct napi_struct *, int), ...) { (void)d; n->poll = f; } static inline void netif_napi_del(struct napi_struct *n) { n->poll = NULL; } static inline void napi_enable(struct napi_struct *n) { n->on = true; } static inline void napi_disable(struct napi_struct *n) { n->on = false; } static inline void napi_synchronize(struct napi_struct *n) { (void)n; } void napi_schedule(struct napi_struct *n); static inline bool napi_complete_done(struct napi_struct *n, int w) { (void)w; n->asked = false; return true; } static inline bool napi_is_scheduled(struct napi_struct *n) { return n->asked; }
#define NAPI_POLL_WEIGHT 64
static inline void init_dummy_netdev(struct net_device *d) { (void)d; }
