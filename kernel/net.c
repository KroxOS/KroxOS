/* The network: card drivers (virtio-net, Intel e1000), ARP, IPv4, UDP, TCP, and getting an address by DHCP.
 * Packets are handled in the card's interrupt or in the clock tick. The kernel is never interrupted while it works
 * (see k.h), so nothing here needs a lock. Addresses and ports are kept in network order throughout. */
#include "sock.h"
#define SW16(x) __builtin_bswap16(x)
#define SW32(x) __builtin_bswap32(x)
u64 rnd(void);
u32 net_ip; static u32 mask, gate, dns[3]; static int ndns; static u8 mac[6]; static bool have; static u64 rxb, txb, rxp, txp;
bool net_up(void) { return net_ip != 0; }

/* ================= cards ================= */
enum { NBUF = 128, BUF = 2048, VH = 10 };
static u8 *rxbuf, *txbuf; static int irq = -1; static bool dirty;          /* dirty: packets wait for the card to be told */
static u8 *(*tx_slot)(void); static void (*tx_go)(u32 len), (*tx_tell)(void), (*rx_poll)(void); static bool (*irq_mine)(void);
static void eth_in(u8 *p, u32 n);

/* ---- virtio, the card of virtual machines ---- */
typedef struct { u64 a; u32 len; u16 fl, next; } VDesc; typedef struct { u16 fl, idx, ring[]; } VAvail; typedef struct { u16 fl, idx; struct { u32 id, len; } ring[]; } VUsed;
typedef struct { u16 n, next, last; VDesc *d; VAvail *a; volatile VUsed *u; } Vq; static Vq rq, tq; static u16 vio;
static bool vq_make(Vq *q, u16 no) {
    outw(vio + 14, no); u16 n = 0; { u32 v = inl(vio + 12); n = (u16)v; } if (!n || n > 4096) return false;
    u64 sz = UP(16ul * n + 6 + 2ul * n, PG) + UP(6 + 8ul * n, PG); u64 p = pcontig((u32)(sz / PG)); u8 *v = P2V(p); memset(v, 0, sz);
    q->n = n; q->d = (VDesc *)v; q->a = (VAvail *)(v + 16ul * n); q->u = (VUsed *)(v + UP(16ul * n + 6 + 2ul * n, PG)); outl(vio + 8, (u32)(p / PG)); return true;
}
static u8 *v_slot(void) { if ((u16)(tq.next - tq.u->idx) >= MIN(tq.n, NBUF)) return NULL; return txbuf + (tq.next % NBUF % tq.n) * BUF + VH; }
static void v_go(u32 len) {
    u16 i = tq.next % NBUF % tq.n; memset(txbuf + i * BUF, 0, VH); tq.d[i] = (VDesc){ V2P(txbuf + i * BUF), len + VH, 0, 0 }; tq.a->ring[tq.next % tq.n] = i;
    __asm__ volatile("" ::: "memory"); tq.next++; tq.a->idx = tq.next; dirty = true;
}
static void v_tell(void) { __asm__ volatile("mfence"); if (!(tq.u->fl & 1)) outw(vio + 16, 1); }
static void v_poll(void) {
    bool any = false;
    while (rq.last != rq.u->idx) {
        __asm__ volatile("" ::: "memory"); u32 id = rq.u->ring[rq.last % rq.n].id, len = rq.u->ring[rq.last % rq.n].len; if (len > VH && len <= BUF && id < rq.n) eth_in(rxbuf + id * BUF + VH, len - VH);
        rq.a->ring[rq.next % rq.n] = (u16)id; __asm__ volatile("" ::: "memory"); rq.next++; rq.a->idx = rq.next; rq.last++; any = true;
    }
    if (any) { __asm__ volatile("mfence"); if (!(rq.u->fl & 1)) outw(vio + 16, 0); }
}
static bool v_mine(void) { return inb(vio + 19) & 1; }
static bool v_init(u32 bar) {
    if (!(bar & 1)) return false;
    vio = (u16)(bar & ~3u); outb(vio + 18, 0); outb(vio + 18, 1); outb(vio + 18, 3); u32 f = inl(vio); outl(vio + 4, f & (1u << 5 | 1u << 27)); for (int i = 0; i < 6; i++) mac[i] = inb(vio + 20 + i);
    if (!vq_make(&rq, 0) || !vq_make(&tq, 1)) return false; tq.a->fl = 1;                       /* no interrupt for what was sent */
    for (u16 i = 0; i < MIN(rq.n, NBUF); i++) { rq.d[i] = (VDesc){ V2P(rxbuf + i * BUF), BUF, 2, 0 }; rq.a->ring[i] = i; } rq.next = rq.a->idx = MIN(rq.n, NBUF); __asm__ volatile("mfence");
    outb(vio + 18, 7); outw(vio + 16, 0); tx_slot = v_slot; tx_go = v_go; tx_tell = v_tell; rx_poll = v_poll; irq_mine = v_mine; return true;
}

/* ---- Intel e1000 and e1000e ---- */
typedef struct { u64 a; u16 len, sum; u8 st, err; u16 sp; } RxD; typedef struct { u64 a; u16 len; u8 cso, cmd, st, css; u16 sp; } TxD;
static volatile u32 *er; static volatile RxD *erx; static volatile TxD *etx; static u32 en, el;
#define ER(o) er[(o) / 4]
static u8 *e_slot(void) { u32 i = en % NBUF; if (etx[i].cmd && !(etx[i].st & 1)) return NULL; return txbuf + i * BUF; }
static void e_go(u32 len) { u32 i = en % NBUF; if (len < 60) { memset(txbuf + i * BUF + len, 0, 60 - len); len = 60; } etx[i].a = V2P(txbuf + i * BUF); etx[i].len = (u16)len; etx[i].st = 0; etx[i].cmd = 0x0b; en++; dirty = true; }
static void e_tell(void) { __asm__ volatile("mfence"); ER(0x3818) = en % NBUF; }
static void e_poll(void) { bool any = false; while (erx[el].st & 1) { if (erx[el].st & 2 && !erx[el].err && erx[el].len <= BUF) eth_in(rxbuf + el * BUF, erx[el].len); erx[el].st = 0; any = true; el = (el + 1) % NBUF; } if (any) { __asm__ volatile("mfence"); ER(0x2818) = (el + NBUF - 1) % NBUF; } }
static bool e_mine(void) { return ER(0xc0) != 0; }
static bool e_init(u64 bar) {
    extern void map_regs(u64, u64); map_regs(bar, 0x20000); er = P2V(bar); ER(0xd8) = ~0u; ER(0) |= 1u << 26; for (u64 e = now_ns() + 20000000; now_ns() < e;) {} ER(0xd8) = ~0u; (void)ER(0xc0); ER(0) = (ER(0) | 0x40) & ~(1u << 31 | 1u << 3);
    u32 l = ER(0x5400), h = ER(0x5404); memcpy(mac, &l, 4); memcpy(mac + 4, &h, 2); if (!l && !(h & 0xffff)) return false; for (u32 i = 0; i < 128; i++) ER(0x5200 + i * 4) = 0;
    u64 p = pcontig(2); memset(P2V(p), 0, 2 * PG); erx = P2V(p); etx = P2V(p + PG); for (int i = 0; i < NBUF; i++) erx[i].a = V2P(rxbuf + i * BUF);
    ER(0x2800) = (u32)p; ER(0x2804) = (u32)(p >> 32); ER(0x2808) = NBUF * 16; ER(0x2810) = 0; ER(0x2818) = NBUF - 1; ER(0x100) = 1u << 1 | 1u << 15 | 1u << 26;
    ER(0x3800) = (u32)(p + PG); ER(0x3804) = (u32)((p + PG) >> 32); ER(0x3808) = NBUF * 16; ER(0x3810) = 0; ER(0x3818) = 0; ER(0x410) = 0x602006; ER(0x400) = 1u << 1 | 1u << 3 | 0xfu << 4 | 0x40u << 12 | 1u << 28; ER(0xd0) = 1u << 7 | 1u << 4 | 1u << 6 | 1u << 2;
    tx_slot = e_slot; tx_go = e_go; tx_tell = e_tell; rx_poll = e_poll; irq_mine = e_mine; return true;
}

/* ---- a phone, or another network device on USB (usb.c does the wires) ---- */
enum { US = 32, UH = 64 }; static u32 un, uflying; void usb_net_send(u8 *frame, u32 len), usb_net_go(void), usb_events(void);
static u8 *u_slot(void) { return uflying >= US ? NULL : txbuf + un % US * BUF + UH; } static void u_go(u32 len) { un++; uflying++; dirty = true; usb_net_send(txbuf + (un - 1) % US * BUF + UH, len); }
static bool u_mine(void) { return false; } static bool on_usb;
void net_usb_in(u8 *p, u32 n) { if (on_usb && n >= 14 && n <= 1514) eth_in(p, n); } void net_usb_sent(void) { if (uflying) uflying--; }

/* ---- Wi-Fi: the card is driven by a program (card.c), which takes what we send and gives what comes ---- */
enum { AS = 64 }; static u32 a_in, a_out; static u16 a_len[AS]; static bool on_air; void card_tx(void);
static u8 *a_slot(void) { return a_in - a_out >= AS ? NULL : txbuf + a_in % AS * BUF; } static void a_go(u32 len) { a_len[a_in % AS] = (u16)len; a_in++; dirty = true; } static void a_tell(void) { card_tx(); } static void a_poll(void) {}
bool net_air_has(void); bool net_air_has(void) { return on_air && a_in != a_out; } i64 net_air_out(u8 *p, size_t n); i64 net_air_out(u8 *p, size_t n) { if (!net_air_has()) return 0; u32 l = a_len[a_out % AS]; if (l > n) { a_out++; return 0; } memcpy(p, txbuf + a_out % AS * BUF, l); a_out++; return l; }

/* ---- finding them ---- */
static u32 pr(u32 at, u32 o) { outl(0xcf8, at | o); return inl(0xcfc); }
static void pw(u32 at, u32 o, u32 v) { outl(0xcf8, at | o); outl(0xcfc, v); }
static void pci_scan(u32 bus, int depth) {
    for (u32 d = 0; d < 32; d++) for (u32 fn = 0; fn < 8; fn++) {
        u32 at = 1u << 31 | bus << 16 | d << 11 | fn << 8, id = pr(at, 0); if (id == ~0u) { if (!fn) break; continue; } u32 cls = pr(at, 8) >> 16, hdr = pr(at, 12) >> 16 & 0xff;
        if (cls == 0x604 && depth < 8) { u32 sub = pr(at, 0x18) >> 8 & 0xff; if (sub > bus) pci_scan(sub, depth + 1); }
        else if (!have && cls == 0x200) {
            u32 bar = pr(at, 0x10); u64 b64 = bar & ~15ul; if ((bar & 7) == 4) b64 |= (u64)pr(at, 0x14) << 32; pw(at, 4, (pr(at, 4) & 0xffff & ~(1u << 10)) | 7);
            if ((id & 0xffff) == 0x1af4 && id >> 16 == 0x1000) have = v_init(bar);
            else if (id == 0x100e8086 || id == 0x100f8086 || id == 0x10d38086 || id == 0x10ea8086 || id == 0x15028086 || id == 0x15038086) have = e_init(b64);
            if (have) irq = (int)(pr(at, 0x3c) & 0xff);
        } else if (at != disk_pci && at != usb_pci) pw(at, 4, (pr(at, 4) & 0xffff) | 1u << 10);                            /* no driver: its interrupt line stays quiet */
        if (!fn && !(hdr & 0x80)) break;
    }
}
static u8 *slot(void) { u8 *b = tx_slot(); if (b) return b; tx_tell(); u64 e = rdtsc() + tsc_khz * 2; while (!(b = tx_slot()) && rdtsc() < e) __asm__ volatile("pause"); return b; }
static u32 drop;      /* netdrop=N at the start: loses one packet in N, to test */
static void sent(u32 n) { if (drop && rnd() % drop == 0) return; txb += n; txp++; tx_go(n); }
static u64 net_at; static void when(void); static void flush(void) { if (dirty) { dirty = false; tx_tell(); when(); } }

/* ================= ARP and IP ================= */
static u32 sum(const void *p, u32 n, u32 s) { const u8 *b = p; u64 t = s; while (n >= 32) { const u32 *w = (const u32 *)b; t += (u64)w[0] + w[1] + w[2] + w[3]; t += (u64)w[4] + w[5] + w[6] + w[7]; b += 32; n -= 32; } while (n >= 2) { t += *(const u16 *)b; b += 2; n -= 2; } if (n) t += *b; while (t >> 16) t = (t & 0xffff) + (t >> 16); return (u32)t; }
static u32 pseudo(u32 a, u32 b, u8 proto, u32 n) { u64 t = (u64)a + b + ((u32)proto << 8) + SW16((u16)n); while (t >> 16) t = (t & 0xffff) + (t >> 16); return (u32)t; }
typedef struct { u32 ip; u8 mac[6]; bool ok; int tries; u64 at; u8 *wait[8]; u16 wn[8]; int nw; } Arp; static Arp arps[32];
static void arp_send(int op, const u8 *to, u32 tip) { u8 *f = slot(); if (!f) return; memcpy(f, to, 6); memcpy(f + 6, mac, 6); static const u8 h[8] = { 8, 6, 0, 1, 8, 0, 6, 4 }; memcpy(f + 12, h, 8); f[20] = 0; f[21] = (u8)op; memcpy(f + 22, mac, 6); memcpy(f + 28, &net_ip, 4); if (op == 1) memset(f + 32, 0, 6); else memcpy(f + 32, to, 6); memcpy(f + 38, &tip, 4); sent(42); }
static const u8 all[6] = { 255, 255, 255, 255, 255, 255 };
static Arp *arp_get(u32 ip) { Arp *old = &arps[0]; for (u32 i = 0; i < NEL(arps); i++) { if (arps[i].ip == ip) return &arps[i]; if (arps[i].at < old->at) old = &arps[i]; } for (int i = 0; i < old->nw; i++) kfree(old->wait[i]); memset(old, 0, sizeof *old); old->ip = ip; return old; }
static void arp_in(const u8 *f, u32 n) {
    if (n < 42) return; u32 sip, tip; memcpy(&sip, f + 28, 4); memcpy(&tip, f + 38, 4); if (!sip) return;
    for (u32 i = 0; i < NEL(arps); i++) { Arp *a = &arps[i]; if (a->ip != sip) continue; memcpy(a->mac, f + 22, 6); a->ok = true; a->tries = 0; a->at = now_ns(); for (int k = 0; k < a->nw; k++) { u8 *b = slot(); if (b) { memcpy(b, a->wait[k], a->wn[k]); memcpy(b, a->mac, 6); sent(a->wn[k]); } kfree(a->wait[k]); } a->nw = 0; }
    if (f[21] == 1 && net_ip && tip == net_ip) arp_send(2, f + 22, sip);
}
/* One packet at a time is put together right in the card's buffer: ip_new gives the place for the contents, ip_go sends. */
static u8 *cf; static u32 cdst; static u16 ipid;
static u8 *ip_new(u32 dst, u8 proto) { if (!have || !(cf = slot())) return NULL; cdst = dst; u8 *p = cf + 14; memcpy(cf + 6, mac, 6); cf[12] = 8; cf[13] = 0; p[0] = 0x45; p[1] = 0; ipid++; p[4] = (u8)(ipid >> 8); p[5] = (u8)ipid; p[6] = 0x40; p[7] = 0; p[8] = 64; p[9] = proto; p[10] = p[11] = 0; memcpy(p + 12, &net_ip, 4); memcpy(p + 16, &dst, 4); return p + 20; }
static void ip_go(u32 n) {
    u8 *p = cf + 14; n += 20; p[2] = (u8)(n >> 8); p[3] = (u8)n; u16 c = (u16)~sum(p, 20, 0); memcpy(p + 10, &c, 2); n += 14; u32 d = cdst; u8 top = (u8)d;
    if (d == ~0u || (mask && (d | mask) == ~0u && !((d ^ net_ip) & mask))) memcpy(cf, all, 6);
    else if (top >= 224 && top < 240) { u8 m[6] = { 1, 0, 0x5e, p[17] & 127, p[18], p[19] }; memcpy(cf, m, 6); }
    else {
        u32 hop = (d ^ net_ip) & mask ? gate : d; Arp *a = arp_get(hop); u64 now = now_ns();
        if (!a->ok) { if (a->nw < 8) { a->wait[a->nw] = kmalloc(n); memcpy(a->wait[a->nw], cf, n); a->wn[a->nw++] = (u16)n; } if (!a->tries) { a->tries = 1; a->at = now; arp_send(1, all, hop); } return; }
        memcpy(cf, a->mac, 6); sent(n); if (now - a->at > 300 * SEC) { a->at = now; arp_send(1, a->mac, hop); } return;
    }
    sent(n);
}
static void arp_tick(u64 now) { for (u32 i = 0; i < NEL(arps); i++) { Arp *a = &arps[i]; if (!a->ip || a->ok || !a->tries || now - a->at < SEC) continue; if (a->tries++ >= 5) { for (int k = 0; k < a->nw; k++) kfree(a->wait[k]); a->nw = 0; a->tries = 0; a->ip = 0; a->at = 0; } else { a->at = now; arp_send(1, all, a->ip); } } }

/* ================= UDP ================= */
static void udp_raw(u32 dst, u16 sp, u16 dp, const void *d, u32 n) { u8 *u = ip_new(dst, 17); if (!u) return; u16 l = SW16((u16)(n + 8)), c = 0; memcpy(u, &sp, 2); memcpy(u + 2, &dp, 2); memcpy(u + 4, &l, 2); memcpy(u + 6, &c, 2); memcpy(u + 8, d, n); c = (u16)~sum(u, n + 8, pseudo(net_ip, dst, 17, n + 8)); if (!c) c = 0xffff; memcpy(u + 6, &c, 2); ip_go(n + 8); }
i64 udp_send(Sock *s, u32 ip, u16 port, const u8 *d, u32 n) { u16 sp; memcpy(&sp, s->name + 2, 2); udp_raw(ip, sp, port, d, n); flush(); return n; }
static Sock *udp_find(u32 rip, u16 rport, u16 port) { Sock *best = NULL; EACH(i, &socks) { Sock *s = OF(i, Sock, all); if (s->type != 2 || s->fam != 2 || !s->name || s->closed || memcmp(s->name + 2, &port, 2)) continue; if (s->rip) { if (s->rip == rip && s->rport == rport) return s; continue; } if ((u8)s->name[4] == 127 || s->dst) continue; best = s; } return best; }
static void dhcp_in(const u8 *d, u32 n);
static void udp_in(u32 src, u32 dst, const u8 *u, u32 n) {
    if (n < 8) return; u16 sp, dp, l; memcpy(&sp, u, 2); memcpy(&dp, u + 2, 2); memcpy(&l, u + 4, 2); u32 ln = SW16(l); if (ln < 8 || ln > n) return; if ((u[6] | u[7]) && sum(u, ln, pseudo(src, dst, 17, ln)) != 0xffff) return;
    if (dp == SW16(68)) { dhcp_in(u + 8, ln - 8); return; } Sock *s = udp_find(src, sp, dp); if (!s || s->qlen + ln > SOCKBUF || s->qn >= SOCKMSG) return;
    Msg *m = kmalloc(sizeof *m + ln); memset(m, 0, sizeof *m); m->len = ln - 8; memcpy(m->d, u + 8, ln - 8); m->name = kzalloc(16); m->name[0] = 2; memcpy(m->name + 2, &sp, 2); memcpy(m->name + 4, &src, 4); m->nlen = 16; laddt(&s->q, &m->l); s->qn++; s->qlen += m->len; s->act++; wq_wake(&s->wq);
}

/* ================= TCP ================= */
enum { SYN_SENT = 1, OPEN, OVER }; enum { FIN = 1, SYN = 2, RST = 4, PSH = 8, ACK = 16, WS = 3 };
typedef struct { List l; u32 seq, n; bool fin; u8 d[]; } Seg;
typedef struct Tcb { List l; Sock *q; int st; u32 rip; u16 lp, rp; u32 una, nxt, top, swnd, wl; int ws, rws; u32 mss, cwnd, ssth; int dups, tries; u32 rcv, adv; bool ackdue, fin_acked, fin_got, scaled, probe; u64 srtt, rttv, rto, rto_at, t_at, end_at; u32 t_seq; List ooo; u32 ooon; } Tcb;
static List tcbs;
static i32 sd(u32 a, u32 b) { return (i32)(a - b); }
static u32 room(Tcb *t) { Sock *s = t->q->peer; u32 u = (s ? s->qlen : 0) + t->ooon; return u >= SOCKBUF ? 0 : SOCKBUF - u; }
static void seg(Tcb *t, u32 seq, u8 fl, u32 off, u32 n) {
    u8 *h = ip_new(t->rip, 6); if (!h) return; u32 hl = 20; memcpy(h, &t->lp, 2); memcpy(h + 2, &t->rp, 2); u32 v = SW32(seq); memcpy(h + 4, &v, 4); v = fl & ACK ? SW32(t->rcv) : 0; memcpy(h + 8, &v, 4);
    u32 w = room(t); if (fl & SYN) { static const u8 o[8] = { 2, 4, 1460 >> 8, 1460 & 255, 1, 3, 3, WS }; memcpy(h + 20, o, 8); hl = 28; w = MIN(w, 65535u); } else { if (t->scaled) w = MIN(w >> WS, 65535u) << WS; else w = MIN(w, 65535u); if (sd(t->rcv + w, t->adv) < 0) w = t->adv - t->rcv; t->adv = t->rcv + w; if (t->scaled) w >>= WS; }
    h[12] = (u8)(hl << 2); h[13] = fl; u16 x = SW16((u16)w); memcpy(h + 14, &x, 2); memset(h + 16, 0, 4);
    u32 left = n; u8 *d = h + hl; if (n) EACH(i, &t->q->q) { Msg *m = OF(i, Msg, l); u32 k = m->len - m->off; if (off >= k) { off -= k; continue; } k = MIN(k - off, left); memcpy(d, m->d + m->off + off, k); d += k; left -= k; off = 0; if (!left) break; }
    x = (u16)~sum(h, hl + n, pseudo(net_ip, t->rip, 6, hl + n)); memcpy(h + 16, &x, 2); if (fl & ACK) t->ackdue = false; ip_go(hl + n);
}
static void refuse(u32 src, const u8 *h, u32 n) { /* nobody has this connection */
    if (h[13] & RST) return; u32 seq, ack; memcpy(&seq, h + 4, 4); memcpy(&ack, h + 8, 4); u32 hl = h[12] >> 4 << 2; u32 end = SW32(seq) + (n - hl) + !!(h[13] & SYN) + (h[13] & FIN); u16 a, b; memcpy(&a, h, 2); memcpy(&b, h + 2, 2);
    bool wa = h[13] & ACK; u8 *o = ip_new(src, 6); if (!o) return; memset(o, 0, 20); memcpy(o, &b, 2); memcpy(o + 2, &a, 2); if (wa) memcpy(o + 4, &ack, 4); else { u32 v = SW32(end); memcpy(o + 8, &v, 4); } o[12] = 0x50; o[13] = wa ? RST : RST | ACK; u16 x = (u16)~sum(o, 20, pseudo(net_ip, src, 6, 20)); memcpy(o + 16, &x, 2); ip_go(20);
}
/* The program's socket loses its partner; what it already got can still be read. */
static void tcp_end(Tcb *t, int err) {
    Sock *q = t->q, *s = q->peer; if (s) { if (err) s->err = err; s->connecting = false; q->peer = s->peer = NULL; s->act++; wq_wake(&s->wq); sk_put(q); sk_put(s); } wq_wake(&q->wq); q->net = NULL; q->closed = true; sk_put(q);
    EACH(i, &t->ooo) { Seg *g = OF(i, Seg, l); ldel(&g->l); kfree(g); } ldel(&t->l); kfree(t);
}
/* The program may no longer use the network: the other side hears it at once. */
void net_cut(Sock *q) { Tcb *t = q->net; if (!t) return; if (t->st == OPEN) seg(t, t->nxt, RST | ACK, 0, 0); tcp_end(t, ENETDOWN); flush(); when(); }
static void out(Tcb *t) {
    if (t->st != OPEN) return; Sock *q = t->q; u32 total = q->qlen; bool fin = !q->peer || q->peer->shut_w; u32 wnd = MIN(t->swnd, t->cwnd); if (t->probe && !wnd) wnd = 1;
    for (;;) {
        u32 off = t->nxt - t->una; if (off >= total) break; if (off >= wnd) break; u32 n = MIN(t->mss, MIN(total - off, wnd - off)); if (n < t->mss && off + n < total && off) break;
        seg(t, t->nxt, off + n == total ? ACK | PSH : ACK, off, n); if (!t->t_at && sd(t->nxt, t->top) >= 0) { t->t_at = now_ns(); t->t_seq = t->nxt + n; } t->nxt += n; if (sd(t->nxt, t->top) > 0) t->top = t->nxt;
    }
    if (fin && !t->fin_acked && t->nxt - t->una == total) { seg(t, t->nxt, ACK | FIN, 0, 0); t->nxt++; if (sd(t->nxt, t->top) > 0) t->top = t->nxt; }
    t->probe = false; if (!t->rto_at && (t->nxt != t->una || total)) t->rto_at = now_ns() + t->rto;
}
void tcp_kick(Sock *q) { Tcb *t = q->net; if (!t) return; if (!q->peer && t->st == SYN_SENT) { tcp_end(t, 0); return; } if (!q->peer && !t->end_at) t->end_at = now_ns() + 60 * SEC; out(t); flush(); when(); }
void tcp_room(Sock *q) { Tcb *t = q->net; if (!t || t->st != OPEN || t->fin_got) return; if (sd(t->rcv + room(t), t->adv) >= SOCKBUF / 4 || (t->adv - t->rcv < 2 * t->mss && room(t) >= 4 * t->mss)) { seg(t, t->nxt, ACK, 0, 0); flush(); } }
i64 tcp_connect(Sock *s, u32 ip, u16 port) {
    if (mem_free < 4096 && !mem_want(4096)) return -ENOMEM; Tcb *t = kzalloc(sizeof *t); Sock *q = sk_new(1); q->fam = 2; q->taken = true; q->name = kzalloc(17); q->name[0] = 2; memcpy(q->name + 2, &port, 2); memcpy(q->name + 4, &ip, 4); q->namelen = 16;
    q->peer = s; s->peer = q; q->ref++; s->ref++; q->net = t; s->connecting = true; s->err = 0; t->q = q; t->st = SYN_SENT; t->rip = ip; t->rp = port; memcpy(&t->lp, s->name + 2, 2); t->una = (u32)rnd(); t->nxt = t->top = t->una + 1; t->mss = 536; t->cwnd = 14600; t->ssth = 1u << 30; t->rto = SEC; li(&t->ooo); laddt(&tcbs, &t->l);
    t->t_at = now_ns(); t->t_seq = t->nxt; t->rto_at = t->t_at + t->rto; seg(t, t->una, SYN, 0, 0); flush(); return 0;
}
static void deliver(Tcb *t, const u8 *d, u32 n) {
    Sock *s = t->q->peer; t->rcv += n; if (!s || !n) return; Msg *last = lempty(&s->q) ? NULL : OF(s->q.p, Msg, l);
    if (last && sizeof(Msg) + last->len + n <= ksize(last)) { memcpy(last->d + last->len, d, n); last->len += n; } else { Msg *m = kmalloc(sizeof *m + (n > 700 ? 11800u : MAX(n, 700u))); memset(m, 0, sizeof *m); m->len = n; memcpy(m->d, d, n); laddt(&s->q, &m->l); s->qn++; }
    s->qlen += n; s->act++; wq_wake(&s->wq);
}
static void got_fin(Tcb *t) { if (t->fin_got) return; t->fin_got = true; t->rcv++; t->ackdue = true; t->q->shut_w = true; if (t->q->peer) { t->q->peer->act++; wq_wake(&t->q->peer->wq); } }
static void tcp_in(u32 src, u32 dst, const u8 *h, u32 n) {
    if (n < 20) return; u32 hl = h[12] >> 4 << 2; if (hl < 20 || hl > n || sum(h, n, pseudo(src, dst, 6, n)) != 0xffff) return; u16 rp, lp, w; memcpy(&rp, h, 2); memcpy(&lp, h + 2, 2); memcpy(&w, h + 14, 2); u32 seq, ack, wnd = SW16(w); memcpy(&seq, h + 4, 4); memcpy(&ack, h + 8, 4); seq = SW32(seq); ack = SW32(ack); u8 fl = h[13];
    Tcb *t = NULL; EACH(i, &tcbs) { Tcb *x = OF(i, Tcb, l); if (x->lp == lp && x->rp == rp && x->rip == src) { t = x; break; } } if (!t) { refuse(src, h, n); return; } if (tcbs.n != &t->l) { ldel(&t->l); ladd(&tcbs, &t->l); }
    const u8 *d = h + hl; n -= hl; u64 now = now_ns(); Sock *q = t->q;
    if (t->st == SYN_SENT) {
        if (!(fl & ACK) || ack != t->nxt) return; if (fl & RST) { tcp_end(t, ECONNREFUSED); return; } if (!(fl & SYN)) return;
        for (u32 o = 20; o < hl && h[o];) { if (h[o] == 1) { o++; continue; } if (o + 1 >= hl || h[o + 1] < 2 || o + h[o + 1] > hl) break; if (h[o] == 2 && h[o + 1] == 4) t->mss = MIN(1460u, MAX(64u, (u32)h[o + 2] << 8 | h[o + 3])); if (h[o] == 3) { t->scaled = true; t->ws = MIN(14, h[o + 2]); } o += h[o + 1]; }
        t->st = OPEN; t->una = ack; t->rcv = seq + 1; t->adv = t->rcv + 65535; t->swnd = wnd; t->cwnd = 10 * t->mss; t->rto_at = 0; t->tries = 0; if (t->t_at) { t->srtt = now - t->t_at; t->rttv = t->srtt / 2; t->rto = MAX(200000000ul, t->srtt + 4 * t->rttv); t->t_at = 0; } t->ackdue = true;
        q->connected = true; Sock *s = q->peer; if (s) { s->connecting = false; s->connected = true; s->act++; wq_wake(&s->wq); } out(t); if (t->ackdue) seg(t, t->nxt, ACK, 0, 0); return;
    }
    if (fl & RST) { if (seq == t->rcv) tcp_end(t, t->fin_got && t->fin_acked ? 0 : ECONNRESET); else if (sd(seq, t->rcv) >= 0 && sd(seq, t->adv) <= 0) t->ackdue = true; return; }      /* a guess into the window does not end it (RFC 5961) */ if (fl & SYN || !(fl & ACK)) { t->ackdue = true; return; }
    /* what the other side has of ours */
    wnd <<= t->ws; if (sd(ack, t->top) > 0) { t->ackdue = true; return; }
    if (sd(ack, t->una) > 0) {
        u32 k = ack - t->una, got = MIN(k, q->qlen); if (k > q->qlen) t->fin_acked = true; q->qlen -= got;
        while (got) { Msg *m = OF(q->q.n, Msg, l); u32 z = MIN(got, m->len - m->off); m->off += z; got -= z; if (m->off == m->len) { ldel(&m->l); q->qn--; msg_free(m); } }
        t->una = ack; if (sd(t->nxt, t->una) < 0) t->nxt = t->una; t->dups = 0; t->tries = 0; if (t->t_at && sd(ack, t->t_seq) >= 0) { u64 r = now - t->t_at; t->t_at = 0; u64 df = r > t->srtt ? r - t->srtt : t->srtt - r; t->rttv = (3 * t->rttv + df) / 4; t->srtt = (7 * t->srtt + r) / 8; } t->rto = MAX(200000000ul, t->srtt + 4 * t->rttv);
        t->cwnd = MIN(t->cwnd + (t->cwnd < t->ssth ? MIN(k, 2 * t->mss) : MAX(1u, t->mss * t->mss / t->cwnd)), 4u << 20); t->rto_at = 0; wq_wake(&q->wq);
    } else if (ack == t->una && !n && !(fl & FIN) && wnd == t->swnd && t->nxt != t->una && ++t->dups == 3) { t->ssth = MAX((t->nxt - t->una) / 2, 2 * t->mss); t->cwnd = t->ssth; t->t_at = 0; u32 z = MIN(t->mss, q->qlen); if (z) seg(t, t->una, ACK, 0, z); }
    if (sd(ack, t->una) >= 0) { if (wnd && !t->swnd) t->rto_at = 0; t->swnd = wnd; }
    /* what it sends */
    bool fin = fl & FIN; if (n || fin) {
        if (n && !q->peer) { u8 *o = ip_new(src, 6); if (o) { memset(o, 0, 20); memcpy(o, &t->lp, 2); memcpy(o + 2, &t->rp, 2); u32 v = SW32(t->nxt); memcpy(o + 4, &v, 4); o[12] = 0x50; o[13] = RST; u16 x = (u16)~sum(o, 20, pseudo(net_ip, src, 6, 20)); memcpy(o + 16, &x, 2); ip_go(20); } tcp_end(t, 0); return; } /* closed here: nobody will read it */
        t->ackdue = true; i32 old = sd(t->rcv, seq); if (old > 0) { if ((u32)old > n) return; d += old; n -= (u32)old; seq += (u32)old; }
        if (seq == t->rcv) { deliver(t, d, n); if (fin) got_fin(t);
            while (!lempty(&t->ooo)) { Seg *g = OF(t->ooo.n, Seg, l); if (sd(g->seq, t->rcv) > 0) break; u32 sk = t->rcv - g->seq; ldel(&g->l); t->ooon -= g->n; if (sk <= g->n) { deliver(t, g->d + sk, g->n - sk); if (g->fin) got_fin(t); } kfree(g); }
        } else if (sd(seq + n, t->adv) <= 0 && t->ooon < SOCKBUF) { List *at = &t->ooo; EACH(i, &t->ooo) { Seg *g = OF(i, Seg, l); if (g->seq == seq && g->n >= n) { at = NULL; break; } if (sd(g->seq, seq) > 0) { at = i; break; } } if (at) { Seg *g = kmalloc(sizeof *g + n); g->seq = seq; g->n = n; g->fin = fin; memcpy(g->d, d, n); laddt(at, &g->l); t->ooon += n; } seg(t, t->nxt, ACK, 0, 0); }
    }
    out(t); if (t->fin_got && t->fin_acked && t->st == OPEN) { if (t->ackdue) seg(t, t->nxt, ACK, 0, 0); t->st = OVER; t->rto_at = 0; t->end_at = now + 2 * SEC; }
}
static void tcp_acks(void) { EACH(i, &tcbs) { Tcb *t = OF(i, Tcb, l); if (t->ackdue && t->st != SYN_SENT) seg(t, t->nxt, ACK, 0, 0); } }
static void tcp_tick(u64 now) {
    EACH(i, &tcbs) { Tcb *t = OF(i, Tcb, l);
        if (t->end_at && now >= t->end_at) { tcp_end(t, 0); continue; } if (!t->rto_at || now < t->rto_at) continue;
        if (t->st == SYN_SENT) { if (++t->tries > 5) { tcp_end(t, ETIMEDOUT); continue; } t->t_at = 0; t->rto *= 2; t->rto_at = now + t->rto; seg(t, t->una, SYN, 0, 0); continue; }
        t->rto_at = 0; bool idle = t->nxt == t->una && !t->swnd; if (t->nxt == t->una && !t->q->qlen) continue; if (++t->tries > (idle ? 60 : 12)) { tcp_end(t, ETIMEDOUT); continue; }
        if (!idle && t->swnd) { t->ssth = MAX((t->nxt - t->una) / 2, 2 * t->mss); t->cwnd = t->mss; } t->nxt = t->una; t->t_at = 0; t->dups = 0; t->rto = MIN(t->rto * 2, 30 * SEC); t->probe = true; out(t); }
}

/* ================= an address of our own (DHCP) ================= */
static u32 xid, offer, server; static int dst_ = 0, dtry; static u64 dnext; static Node *resolv;       /* 1 asked, 2 chosen, 3 have it */
static void dhcp_send(int type) {
    u8 b[300]; memset(b, 0, sizeof b); b[0] = b[1] = 1; b[2] = 6; memcpy(b + 4, &xid, 4); b[10] = 0x80; if (type == 3 && net_ip) memcpy(b + 12, &net_ip, 4); memcpy(b + 28, mac, 6); static const u8 ck[4] = { 99, 130, 83, 99 }; memcpy(b + 236, ck, 4); u8 *o = b + 240; *o++ = 53; *o++ = 1; *o++ = (u8)type;
    if (type == 3 && !net_ip) { *o++ = 50; *o++ = 4; memcpy(o, &offer, 4); o += 4; *o++ = 54; *o++ = 4; memcpy(o, &server, 4); o += 4; } static const u8 nm[] = { 12, 4, 'k', 'r', 'o', 'x', 55, 4, 1, 3, 6, 51, 255 }; memcpy(o, nm, sizeof nm); udp_raw(~0u, SW16(68), SW16(67), b, 300);
}
static void dhcp_in(const u8 *d, u32 n) {
    if (n < 244 || d[0] != 2 || memcmp(d + 4, &xid, 4) || memcmp(d + 28, mac, 6)) return; int type = 0; u32 m = 0, g = 0, sv = 0, lease = 3600, ns[3], k = 0;
    for (u32 o = 240; o + 1 < n && d[o] != 255;) { if (!d[o]) { o++; continue; } u32 l = d[o + 1]; const u8 *v = d + o + 2; if (o + 2 + l > n) break; switch (d[o]) { case 53: if (l) type = v[0]; break; case 1: if (l >= 4) memcpy(&m, v, 4); break; case 3: if (l >= 4) memcpy(&g, v, 4); break; case 6: for (k = 0; k < 3 && k * 4 + 4 <= l; k++) memcpy(&ns[k], v + k * 4, 4); break; case 54: if (l >= 4) memcpy(&sv, v, 4); break; case 51: if (l >= 4) { memcpy(&lease, v, 4); lease = SW32(lease); } break; default: break; } o += 2 + l; }
    u32 yours; memcpy(&yours, d + 16, 4);
    if (type == 2 && dst_ == 1 && yours) { offer = yours; server = sv; dst_ = 2; dtry = 0; dnext = now_ns() + 2 * SEC; dhcp_send(3); }
    else if (type == 5 && dst_ >= 2 && yours) {
        bool first = net_ip != yours; net_ip = yours; mask = m ? m : 0xffffff; gate = g; ndns = (int)k; for (u32 i = 0; i < k; i++) dns[i] = ns[i]; dst_ = 3; dtry = 0; dnext = now_ns() + MAX((u64)lease / 2, 30ul) * SEC;
        if (first) { char t[200]; int z = 0; for (int i = 0; i < ndns; i++) { u8 *a = (u8 *)&dns[i]; z += snprintf(t + z, sizeof t - (size_t)z, "nameserver %u.%u.%u.%u\n", a[0], a[1], a[2], a[3]); } if (z && resolv) { node_resize(resolv, 0); node_write(resolv, t, (size_t)z, 0, false); } u8 *a = (u8 *)&net_ip; bool q = con_quiet; con_quiet = true; kprintf("Network: this machine is %u.%u.%u.%u, %lu ms after the start\n", a[0], a[1], a[2], a[3], now_ns() / 1000000); con_quiet = q; }
    } else if (type == 6) { net_ip = 0; dst_ = 0; dnext = now_ns() + SEC; }
}
static void dhcp_tick(u64 now) { if (now < dnext) return; if (dst_ == 3) { dhcp_send(3); dnext = now + 60 * SEC; if (++dtry > 10) { net_ip = 0; dst_ = 0; dtry = 0; } return; } if (dst_ == 2 && dtry < 3) { dtry++; dhcp_send(3); dnext = now + 2 * SEC; return; } if (dst_ != 1) { dst_ = 1; dtry = 0; } dhcp_send(1); dnext = now + (dtry < 4 ? SEC : 8 * SEC); dtry++; }

/* ================= in and out ================= */
static void eth_in(u8 *f, u32 n) {
    if (drop && rnd() % drop == 0) return; rxb += n; rxp++; if (n < 34) return; if (f[12] == 8 && f[13] == 6) { arp_in(f, n); return; } if (f[12] != 8 || f[13]) return; if (memcmp(f, mac, 6) && !(f[0] & 1)) return;
    u8 *p = f + 14; n -= 14; u32 hl = (p[0] & 15) * 4, len = (u32)p[2] << 8 | p[3]; if (p[0] >> 4 != 4 || hl < 20 || len < hl || len > n || sum(p, hl, 0) != 0xffff || (p[6] & 0x3f) | p[7]) return; u32 src, dst; memcpy(&src, p + 12, 4); memcpy(&dst, p + 16, 4); if ((u8)src == 127 || (net_ip && src == net_ip)) return;      /* nobody out there is this machine */
    u8 *d = p + hl; n = len - hl; if (p[9] == 17) { udp_in(src, dst, d, n); return; } if (!net_ip || dst != net_ip) return; if (p[9] == 6) tcp_in(src, dst, d, n);
    else if (p[9] == 1 && n >= 8) {
        if (d[0] == 8 && n <= 1480) { u8 *o = ip_new(src, 1); if (o) { memcpy(o, d, n); o[0] = 0; o[2] = o[3] = 0; u16 c = (u16)~sum(o, n, 0); memcpy(o + 2, &c, 2); ip_go(n); } }                 /* are you there? */
        else if (d[0] == 3 && d[1] == 3 && n >= 36 && d[17] == 17) { u32 to; u16 sp, dp; memcpy(&to, d + 24, 4); memcpy(&sp, d + 28, 2); memcpy(&dp, d + 30, 2); Sock *s = udp_find(to, dp, sp); if (s && s->rip) { s->err = ECONNREFUSED; wq_wake(&s->wq); } }
    }
}
static void work(void) { rx_poll(); if (!lempty(&tcbs)) tcp_acks(); flush(); }
/* A device came. It takes over when there is no card, or when the card has no address (no cable). */
bool net_usb_up(const u8 *m) { if ((have && net_ip) || on_air) return false; memcpy(mac, m, 6); un = uflying = 0; on_usb = have = true; irq = -1; tx_slot = u_slot; tx_go = u_go; tx_tell = usb_net_go; rx_poll = usb_events; irq_mine = u_mine; memset(arps, 0, sizeof arps); net_ip = mask = gate = 0; dst_ = dtry = 0; dnext = now_ns() + 200000000; net_at = dnext; timer_soon(net_at); return true; }
static void newly(void) { memset(arps, 0, sizeof arps); net_ip = mask = gate = 0; dst_ = dtry = 0; dnext = now_ns() + 100000000; net_at = dnext; timer_soon(net_at); }
static struct { u8 *(*slot)(void); void (*go)(u32), (*tell)(void), (*poll)(void); bool (*mine)(void); int irq; u8 mac[6]; bool have; } wire;      /* a cable card that was there first comes back after us */
bool net_air_up(const u8 *m); bool net_air_up(const u8 *m) { if (have && net_ip) return false; if (on_air) return true; wire.slot = tx_slot; wire.go = tx_go; wire.tell = tx_tell; wire.poll = rx_poll; wire.mine = irq_mine; wire.irq = irq; memcpy(wire.mac, mac, 6); wire.have = have && !on_usb; memcpy(mac, m, 6); a_in = a_out = 0; on_usb = false; on_air = have = true; irq = -1; tx_slot = a_slot; tx_go = a_go; tx_tell = a_tell; rx_poll = a_poll; irq_mine = u_mine; newly(); return true; }
void net_air_down(void); void net_air_down(void) { if (!on_air) return; on_air = have = false; net_ip = mask = gate = 0; dnext = 0; EACH(i, &tcbs) tcp_end(OF(i, Tcb, l), ECONNRESET); if (wire.have) { tx_slot = wire.slot; tx_go = wire.go; tx_tell = wire.tell; rx_poll = wire.poll; irq_mine = wire.mine; irq = wire.irq; memcpy(mac, wire.mac, 6); have = true; newly(); } }
void net_air_in(u8 *p, u32 n); void net_air_in(u8 *p, u32 n) { if (!on_air) return; eth_in(p, n); work(); }
void net_usb_down(void) { if (!on_usb) return; on_usb = have = false; net_ip = mask = gate = 0; dnext = 0; EACH(i, &tcbs) tcp_end(OF(i, Tcb, l), ECONNRESET); }
void net_usb_work(void) { if (on_usb) work(); }
void net_irq(int n) { if (have && n == irq && irq_mine()) work(); }
/* The next moment this file has to do something by itself; packets come by interrupt. */
u64 net_next(void) { return have ? net_at : ~0ul; }
static void when(void) {
    u64 at = dnext ? dnext : now_ns() + SEC; EACH(i, &tcbs) { Tcb *t = OF(i, Tcb, l); if (t->rto_at) at = MIN(at, t->rto_at); if (t->end_at) at = MIN(at, t->end_at); }
    for (u32 i = 0; i < NEL(arps); i++) if (arps[i].ip && !arps[i].ok && arps[i].tries) at = MIN(at, arps[i].at + SEC);
    net_at = MAX(at, now_ns() + 500000); timer_soon(net_at);
}
void net_tick(u64 now) { if (!have) return; net_at = 0; work(); if (!lempty(&tcbs)) tcp_tick(now); arp_tick(now); dhcp_tick(now); flush(); net_at = 0; when(); }

/* ---- what programs may ask ---- */
i64 net_ioctl(u32 c, u64 a) {
    struct { char name[16]; u8 u[24]; } r; if (c == 0x8912) { struct { i32 n, p; u64 b; } q; if (GET(q, a)) return -EFAULT; int k = 0; for (int i = 0; i < (net_ip ? 2 : 1); i++) { memset(&r, 0, sizeof r); memcpy(r.name, i ? "eth0" : "lo", i ? 5 : 3); r.u[0] = 2; if (i) memcpy(r.u + 4, &net_ip, 4); else { r.u[4] = 127; r.u[7] = 1; } if (q.b) { if (k + 40 > q.n) break; if (copy_out((void *)(q.b + (u64)k), &r, 40)) return -EFAULT; } k += 40; } q.n = k; return PUT(a, q); }
    if (c >> 8 != 0x89) return -ENOTTY; if (GET(r, a)) return -EFAULT; if (c == 0x8910) { i32 ix; memcpy(&ix, r.u, 4); if (ix != 1 && !(ix == 2 && have)) return -ENODEV; memset(r.name, 0, 16); memcpy(r.name, ix == 1 ? "lo" : "eth0", ix == 1 ? 3 : 5); return PUT(a, r); }
    r.name[15] = 0; bool lo = !strcmp(r.name, "lo"); if (!lo && !(have && !strcmp(r.name, "eth0"))) return -ENODEV; memset(r.u, 0, 24);
    switch (c) { case 0x8913: r.u[0] = lo ? 0x49 : net_ip ? 0x43 : 0x03; r.u[1] = lo ? 0 : 0x10; break; case 0x8915: if (!lo && !net_ip) return -EADDRNOTAVAIL; r.u[0] = 2; if (lo) { r.u[4] = 127; r.u[7] = 1; } else memcpy(r.u + 4, &net_ip, 4); break; case 0x891b: r.u[0] = 2; if (lo) r.u[4] = 255; else memcpy(r.u + 4, &mask, 4); break;
    case 0x8921: { i32 m = lo ? 65536 : 1500; memcpy(r.u, &m, 4); break; } case 0x8927: r.u[0] = lo ? 4 : 1; r.u[1] = lo ? 3 : 0; if (!lo) memcpy(r.u + 2, mac, 6); break; case 0x8933: r.u[0] = lo ? 1 : 2; break; default: return -EINVAL; } return PUT(a, r);
}
static i64 g_dev(Node *n, char *b, size_t m) { (void)n; return snprintf(b, m, "Inter-|   Receive                                                |  Transmit\n face |bytes    packets errs drop fifo frame compressed multicast|bytes    packets errs drop fifo colls carrier compressed\n    lo:       0       0    0    0    0     0          0         0        0       0    0    0    0     0       0          0\n  eth0: %lu %lu    0    0    0     0          0         0 %lu %lu    0    0    0     0       0          0\n", rxb, rxp, txb, txp); }
static i64 g_route(Node *n, char *b, size_t m) { (void)n; int k = snprintf(b, m, "Iface\tDestination\tGateway \tFlags\tRefCnt\tUse\tMetric\tMask\t\tMTU\tWindow\tIRTT\n"); if (net_ip) k += snprintf(b + k, m - (size_t)k, "eth0\t00000000\t%08X\t0003\t0\t0\t100\t00000000\t0\t0\t0\neth0\t%08X\t00000000\t0001\t0\t0\t100\t%08X\t0\t0\t0\n", gate, net_ip & mask, mask); return k; }
static i64 g_tcp(Node *n, char *b, size_t m) { (void)n; int k = snprintf(b, m, "  sl  local_address rem_address   st tx_queue rx_queue tr tm->when retrnsmt   uid  timeout inode\n"), i = 0; EACH(x, &tcbs) { Tcb *t = OF(x, Tcb, l); if ((size_t)k + 200 > m) break; k += snprintf(b + k, m - (size_t)k, "%4d: %08X:%04X %08X:%04X %02X %08X:%08X 00:00000000 %08X     0        0 0 1\n", i++, net_ip, SW16(t->lp), t->rip, SW16(t->rp), t->st == SYN_SENT ? 2 : t->st == OPEN ? 1 : 6, t->q->qlen, t->q->peer ? t->q->peer->qlen : 0, t->tries); } return k; }
static i64 g_oper(Node *n, char *b, size_t m) { (void)n; return snprintf(b, m, "%s\n", net_ip ? "up" : "down"); }
void net_init(void) {
    li(&tcbs); extern void pic_open(int); { char *o = cmdline; while (*o && strncmp(o, "netdrop=", 8)) o++; if (*o) for (o += 8; *o >= '0' && *o <= '9'; o++) drop = drop * 10 + (u32)(*o - '0'); } rxbuf = P2V(pcontig(NBUF * BUF / PG)); txbuf = P2V(pcontig(NBUF * BUF / PG)); xid = (u32)rnd(); pci_scan(0, 0); mkgen("/proc/net/dev", g_dev); mkgen("/proc/net/route", g_route); mkgen("/proc/net/tcp", g_tcp); mktext("/proc/net/if_inet6", ""); mktext("/proc/net/udp", ""); mktext("/proc/net/tcp6", ""); mktext("/proc/net/udp6", "");
    mkgen("/sys/class/net/eth0/operstate", g_oper); mkgen("/sys/class/net/eth0/carrier", g_oper); mktext("/sys/class/net/eth0/type", "1\n");
    Node *e; if (!walk(-100, "/etc", true, &e, NULL, NULL)) { Node *old = dir_find(e, "resolv.conf", 11); if (old) EACH(i, &e->kids) { Dent *x = OF(i, Dent, sib); if (!strcmp(x->name, "resolv.conf")) dir_del(x); } resolv = node_new(S_REG | 0644); dir_add(e, "resolv.conf", resolv); node_put(e); }
    if (!have || on_usb) return; if (irq > 0 && irq < 16) pic_open(irq); dnext = now_ns(); net_at = dnext;
}
