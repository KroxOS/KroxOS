/* krox-power off|restart : for the Krox kernel, where no systemd is there to be asked. */
#define _GNU_SOURCE
#include <string.h>
#include <sys/reboot.h>
#include <unistd.h>
int main(int c, char **v) { sync(); return c > 1 && reboot(!strcmp(v[1], "off") || !strcmp(v[1], "poweroff") ? RB_POWER_OFF : RB_AUTOBOOT); }
