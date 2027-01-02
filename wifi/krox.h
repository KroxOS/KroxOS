/* between the parts of our own */
#pragma once
extern struct pci_dev card; extern struct pci_driver *the_driver;
/* host.c */
int host_open(const char *which); void host_close(void); void host_wait(u64 us); void *arena_get(size_t n); void arena_put(void *p); extern const char *fw_dir; extern bool pretend; extern int pretend_bad;
/* mac.c */
extern struct ieee80211_hw *hw0; int wifi_up(void); void wifi_down(void); int wifi_scan(void); void wifi_list(void);
/* net80211.c and join.c */
typedef struct { u8 bssid[6], ssid[33], n, ch; u16 freq, cap, bint, ielen; s8 sig; const char *sec; bool wps, used; u8 ie[1024]; } Net; extern Net nets[128]; extern int nnet; extern const struct ieee80211_ops *ops; extern struct ieee80211_vif *vif; void wifi_channel(struct ieee80211_channel *c); struct sk_buff *wifi_frame(unsigned room, u16 fc, const u8 *to, const u8 *from, const u8 *bss, unsigned tail);
int wifi_join(const char *ssid, const char *pass); void wifi_leave(const char *why); void wifi_step(void); bool wifi_on(void); extern char wifi_why[160]; extern s8 wifi_sig; void join_rx(struct sk_buff *k, unsigned len); void join_beacon(const Net *x); struct ieee80211_sta *join_sta(const u8 *a);
bool net_send(const u8 *eth, unsigned n); extern void (*net_got)(u8 *eth, unsigned n); extern const char *wifi_ssid; extern u64 net_tx, net_rx, net_lost; extern u8 last_tk[16];
int self_test(int secs);      /* an address, the gateway, an answer from outside */
int host_net(bool up, const u8 *mac); void host_in(u8 *p, unsigned n); int host_out(u8 *p, unsigned n); extern int host_ear; extern u64 host_rest; int serve(void); int ask(int c, char **v);
extern char join_psk[65];      /* what the password became, to be kept instead of it */
