/* Facts about the machine. */
static int ram_mb(void) {
    FILE *f = fopen("/proc/meminfo", "r"); char l[128]; long tot = 0, av = 0;
    if (!f) return 0;
    while (fgets(l, sizeof l, f)) { sscanf(l, "MemTotal: %ld", &tot); sscanf(l, "MemAvailable: %ld", &av); }
    fclose(f); return (int)((tot - av) / 1024);
}
static bool read_line(const char *p, char *b, size_t n) {
    FILE *f = fopen(p, "r"); if (!f) return false;
    bool ok = fgets(b, (int)n, f) != NULL; fclose(f); if (ok) b[strcspn(b, "\n")] = 0; return ok;
}
static int battery(void) {
    DIR *q = opendir("/sys/class/power_supply"); struct dirent *e; char p[400], b[32]; int r = -1;
    while (q && (e = readdir(q))) if (!strncmp(e->d_name, "BAT", 3)) {
        snprintf(p, sizeof p, "/sys/class/power_supply/%s/capacity", e->d_name); if (read_line(p, b, sizeof b)) r = atoi(b);
    }
    if (q) closedir(q);
    return r;
}
static int net_state(void) { /* 0 off, 1 cable, 2 wifi */
    DIR *q = opendir("/sys/class/net"); struct dirent *e; char p[400], b[32]; int r = 0;
    while (q && (e = readdir(q))) {
        if (e->d_name[0] == '.' || !strcmp(e->d_name, "lo")) continue;
        snprintf(p, sizeof p, "/sys/class/net/%s/operstate", e->d_name);
        if (!read_line(p, b, sizeof b) || strcmp(b, "up")) continue;
        snprintf(p, sizeof p, "/sys/class/net/%s/wireless", e->d_name); r = access(p, F_OK) ? 1 : r ? r : 2;
    }
    if (q) closedir(q);
    return r;
}
/* The volume is read without waiting, so a stuck sound server cannot stop the bar. */
static void vol_ask(void) {
    int p[2]; if (volfd >= 0 || pipe2(p, O_CLOEXEC | O_NONBLOCK)) return;
    volpid = fork();
    if (volpid == 0) { dup2(p[1], 1); setpriority(PRIO_PROCESS, 0, 0); alarm(3); execlp("wpctl", "wpctl", "get-volume", "@DEFAULT_AUDIO_SINK@", (char *)NULL); _exit(127); }
    close(p[1]); volfd = p[0]; vollen = 0;
}
static bool vol_read(void) {
    ssize_t n;
    while ((n = read(volfd, volbuf + vollen, sizeof volbuf - 1 - vollen)) > 0) vollen += (size_t)n;
    if (n < 0) return false;
    close(volfd); volfd = -1; volbuf[vollen] = 0;
    char *v = strstr(volbuf, "Volume: "); int nv = -1; bool nm = strstr(volbuf, "MUTED") != NULL;
    if (v) { char *q = v + 8; int whole = 0, frac = 0; if (sscanf(q, "%d.%2d", &whole, &frac) >= 1) nv = whole * 100 + frac; }
    bool ch = nv != volume || nm != muted; volume = nv; muted = nm; return ch;
}

