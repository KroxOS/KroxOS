/* krox-wifi: Wi-Fi as a program of its own. "krox-wifi scan" wakes the card, loads its firmware, lists the networks and gives the card back. */
#include "all.h"
#include "krox.h"
#include <signal.h>
#include <unistd.h>
static volatile sig_atomic_t stop; static void on(int s) { (void)s; if (stop++) _exit(1); }
static void down(int s) { static bool once; if (!once) { once = true; fprintf(stderr, "stopped by signal %d\n", s); host_close(); } _exit(2); }
int main(int c, char **v) {
    const char *cmd = c > 1 ? v[1] : "", *at = NULL; for (int i = 2; i < c; i++) { if (!strcmp(v[i], "-v")) verbose++; else if (!strcmp(v[i], "--pretend")) pretend = true; else if (!strcmp(v[i], "--rubbish")) pretend = true, pretend_bad = 1; else if (!strcmp(v[i], "--firmware") && i + 1 < c) fw_dir = v[++i]; else at = v[i]; }
    if (strcmp(cmd, "scan")) { puts("krox-wifi scan [-v] [--firmware DIR] [PCI address]\n  wakes the Wi-Fi card, lists the networks around, and gives the card back. Needs root."); return 1; }
    setvbuf(stdout, NULL, _IOLBF, 0); signal(SIGINT, on); signal(SIGTERM, on); signal(SIGSEGV, down); signal(SIGABRT, down); signal(SIGBUS, down); signal(SIGFPE, down);
    if (!pretend && geteuid()) { fprintf(stderr, "Run it with sudo.\n"); return 1; }
    if (host_open(at)) { host_close(); return 1; }
    struct pci_device_id id = the_driver->id_table[0]; int r = the_driver->probe(&card, &id); printf("1. card found and its data read: %s (%d)\n", r ? "FAILED" : "ok", r);
    if (!r) { r = wifi_up(); printf("2. firmware running, radio on: %s (%d)\n", r ? "FAILED" : "ok", r); if (!r) { r = wifi_scan(); printf("3. search: %s (%d)\n", r ? "FAILED" : "ok", r); wifi_list(); wifi_down(); } the_driver->remove(&card); }
    host_close(); return r ? 1 : 0;
}
