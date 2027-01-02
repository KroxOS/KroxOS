/* krox-wifi: Wi-Fi as a program of its own. It wakes the card, loads its firmware, and gives the card back at the end.
     scan                    lists the networks around
     run                     stays, for our own kernel: joins the networks it knows, and does what "ask" wants
     ask list|scan|join NAME|leave|forget NAME|state    talks to the one that runs; join reads the password from standard input
     test NAME [SECONDS]     joins, asks for an address, pings; the password is read from standard input, never from the command line */
#include "all.h"
#include "krox.h"
#include <signal.h>
#include <termios.h>
#include <unistd.h>
volatile sig_atomic_t stop; static void on(int s) { (void)s; if (stop++) _exit(1); }
static void down(int s) { static bool once; if (!once) { once = true; fprintf(stderr, "stopped by signal %d\n", s); host_close(); } _exit(2); }
static void password(char *b, int n) { struct termios t, o; bool tty = !tcgetattr(0, &t); if (tty) { o = t; t.c_lflag &= ~(tcflag_t)ECHO; tcsetattr(0, TCSAFLUSH, &t); fputs("Password of the network (not shown): ", stderr); } if (!fgets(b, n, stdin)) *b = 0; b[strcspn(b, "\r\n")] = 0; if (tty) { tcsetattr(0, TCSAFLUSH, &o); fputc('\n', stderr); } }
int main(int c, char **v) {
    const char *cmd = c > 1 ? v[1] : "", *at = NULL, *name = NULL; int secs = 0; for (int i = 2; i < c; i++) { if (!strcmp(v[i], "-v")) verbose++; else if (!strcmp(v[i], "--pretend")) pretend = true; else if (!strcmp(v[i], "--rubbish")) pretend = true, pretend_bad = 1; else if (!strcmp(v[i], "--firmware") && i + 1 < c) fw_dir = v[++i]; else if (!strcmp(v[i], "--card") && i + 1 < c) at = v[++i]; else if (!name) name = v[i]; else secs = atoi(v[i]); }
    if (!strcmp(cmd, "ask")) return ask(c - 2, v + 2); bool run = !strcmp(cmd, "run"), test = !strcmp(cmd, "test"); if (run) cmd = "scan"; if ((strcmp(cmd, "scan") && !test) || (test && !name)) { puts("krox-wifi scan | run | ask ... | test NAME [SECONDS]   [-v] [--firmware DIR] [--card PCI-ADDRESS]\n  wakes the Wi-Fi card, lists the networks around or joins one, and gives the card back. Needs root."); return 1; }
    setvbuf(stdout, NULL, _IOLBF, 0); signal(SIGINT, on); signal(SIGTERM, on); signal(SIGSEGV, down); signal(SIGABRT, down); signal(SIGBUS, down); signal(SIGFPE, down);
    if (!pretend && geteuid()) { fprintf(stderr, "Run it with sudo.\n"); return 1; } char pw[80] = ""; if (test) password(pw, sizeof pw);
    if (host_open(at)) { host_close(); return run ? 9 : 1; }      /* 9: no card, no use in trying again */
    struct pci_device_id id = the_driver->id_table[0]; int r = the_driver->probe(&card, &id); printf("1. card found and its data read: %s (%d)\n", r ? "FAILED" : "ok", r); if (r) { void host_why(void); host_why(); }
    if (!r) { r = wifi_up(); printf("2. firmware running, radio on: %s (%d)\n", r ? "FAILED" : "ok", r); if (!r && run) { r = serve(); wifi_down(); } else if (!r) { r = wifi_scan(); printf("3. search: %s (%d)\n", r ? "FAILED" : "ok", r); if (!test) wifi_list(); else if (!r) { r = wifi_join(name, pw); printf("4. joined: %s\n", r ? "NO" : "ok"); if (!r) { r = self_test(secs); wifi_leave("leaving"); } } memset(pw, 0, sizeof pw); wifi_down(); } the_driver->remove(&card); }
    host_close(); printf("result: %s\n", r ? "FAILED" : "everything works"); return r ? 1 : 0;
}
