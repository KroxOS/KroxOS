/* between the parts of our own */
#pragma once
extern struct pci_dev card; extern struct pci_driver *the_driver;
/* host.c */
int host_open(const char *which); void host_close(void); void host_wait(u64 us); void *arena_get(size_t n); void arena_put(void *p); extern const char *fw_dir; extern bool pretend; extern int pretend_bad;
/* mac.c */
extern struct ieee80211_hw *hw0; int wifi_up(void); void wifi_down(void); int wifi_scan(void); void wifi_list(void);
