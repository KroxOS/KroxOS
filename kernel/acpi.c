/* ACPI: the few things we need from the tables of the firmware: how to switch the machine off, how to start it anew, and which processors
   there are. The little programs inside the tables (AML) are not run; the one number needed from them is found by its name. */
#include "k.h"
void *see(u64 phys, u64 len); static u32 pm1a, pm1b, smi; static u8 en, sa, sb, rv, rk; static bool s5; static u64 ra, rsdt; static bool wide; u8 cpu_ids[64]; int ncpu_found;
typedef struct __attribute__((packed)) { char sig[4]; u32 len; u8 rev, sum; char oem[6], tab[8]; u32 orev, cid, crev; } Tab;
static u32 r4(const u8 *p) { u32 v; memcpy(&v, p, 4); return v; } static u64 r8(const u8 *p) { u64 v; memcpy(&v, p, 8); return v; }
static bool good(const u8 *p, u32 n) { u8 s = 0; while (n--) s = (u8)(s + *p++); return !s; }
static u8 *table(u64 at) { if (!at) return NULL; Tab *t = see(at, sizeof *t); if (t->len < sizeof *t || t->len > 4u << 20) return NULL; t = see(at, t->len); return good((u8 *)t, t->len) ? (u8 *)t : NULL; }
static u8 *find(const char *sig) { u8 *r = table(rsdt); if (!r) return NULL; u32 w = wide ? 8 : 4; for (u32 o = sizeof(Tab); o + w <= ((Tab *)r)->len; o += w) { u8 *t = table(wide ? r8(r + o) : r4(r + o)); if (t && !memcmp(t, sig, 4)) return t; } return NULL; }
/* The units that may stand between devices and memory. Firmware can leave them on, shutting parts of the memory to devices while it starts; who takes over opens them, as Linux does.
   Says what was found: for each unit its state and the protected range. */
int dma_gates(char *b, size_t m); int dma_gates(char *b, size_t m) {
    extern void map_regs(u64, u64); int n = 0; *b = 0; u8 *d = find("DMAR"); if (!d) return snprintf(b, m, "no gates"); for (u32 o = 48, k = 0; o + 16 <= ((Tab *)d)->len && k < 8; k++) {
        u32 len = d[o + 2] | (u32)d[o + 3] << 8; if (len < 16) break; if (!d[o] && !d[o + 1]) { u64 at = r8(d + o + 8); if (at && !(at & (PG - 1))) { map_regs(at, PG); volatile u32 *r = P2V(at); u32 st = r[7], pm = r[25]; if (r[0] != ~0u) { n += snprintf(b + n, m - (size_t)n, "gate %lx state %x protects %x %x-%x; ", at, st, pm, r[26], r[27]);
            if (pm & 1u << 31) { r[25] = pm & ~(1u << 31); for (u64 e = rdtsc() + tsc_khz * 50; r[25] & 1 && rdtsc() < e;) __asm__ volatile("pause"); } if (st & 1u << 31) { r[6] = st & 0x16ffffff; for (u64 e = rdtsc() + tsc_khz * 50; r[7] >> 31 && rdtsc() < e;) __asm__ volatile("pause"); } if ((pm | st) >> 31) n += snprintf(b + n, m - (size_t)n, "now %x %x; ", r[7], r[25]); if ((size_t)n > m - 100) break; } } } o += len; }
    return n;
}
u64 pci_ecam(u32 bus); u64 pci_ecam(u32 bus) { u8 *m = find("MCFG"); if (m) for (u32 o = 44; o + 16 <= ((Tab *)m)->len; o += 16) if (!m[o + 8] && !m[o + 9] && bus >= m[o + 10] && bus <= m[o + 11]) return r8(m + o); return 0; }      /* where the long settings of PCI devices lie */
/* Where an interrupt of the old numbers comes in: which IOAPIC, its pin, and how it is told (the bits of its table). */
static struct { u32 at, base; } io[8]; static int nio; static struct { u8 n; u32 gsi; u16 fl; } ov[16]; static int nov; static u32 kb_how;
u32 ioapic_of(int n, u32 *pin, u32 *how); u32 ioapic_of(int n, u32 *pin, u32 *how) { u32 g = (u32)n, a = 0, b = 0; *how = n == 1 ? kb_how : 0; for (int i = 0; i < nov; i++) if (ov[i].n == n) { g = ov[i].gsi; *how = ((ov[i].fl & 3) == 3 ? 1u << 13 : 0) | ((ov[i].fl >> 2 & 3) == 3 ? 1u << 15 : 0); } for (int i = 0; i < nio; i++) if (io[i].base <= g && (!a || io[i].base > b)) { a = io[i].at; b = io[i].base; } *pin = g - b; return a; }
void acpi_init(const u8 *rsdp) {
    if (!rsdp || memcmp(rsdp, "RSD PTR ", 8) || !good(rsdp, 20)) return; wide = rsdp[15] >= 2 && r8(rsdp + 24); rsdt = wide ? r8(rsdp + 24) : r4(rsdp + 16);
    u8 *m = find("APIC"); if (m) { u32 n = ((Tab *)m)->len; for (u32 o = 44; o + 2 <= n && m[o + 1] >= 2 && o + m[o + 1] <= n; o += m[o + 1]) { if (m[o] == 0 && m[o + 1] >= 8 && m[o + 4] & 1 && ncpu_found < 64) cpu_ids[ncpu_found++] = m[o + 3]; if (m[o] == 9 && m[o + 1] >= 16 && m[o + 8] & 1 && r4(m + o + 4) < 255 && ncpu_found < 64) cpu_ids[ncpu_found++] = (u8)r4(m + o + 4); if (m[o] == 1 && m[o + 1] >= 12 && nio < 8) { io[nio].at = r4(m + o + 4); io[nio++].base = r4(m + o + 8); } if (m[o] == 2 && m[o + 1] >= 10 && nov < 16) { ov[nov].n = m[o + 3]; ov[nov].gsi = r4(m + o + 4); ov[nov++].fl = (u16)(m[o + 8] | m[o + 9] << 8); } } }
    u8 *f = find("FACP"); if (!f) return; u32 n = ((Tab *)f)->len; if (n < 116) return; smi = r4(f + 48); en = f[52]; pm1a = r4(f + 64); pm1b = r4(f + 68); { extern u32 pm_timer; pm_timer = r4(f + 76); if (pm_timer > 0xffff || f[91] != 4) pm_timer = 0; } if (n >= 129 && r4(f + 112) & 1u << 10) { rk = f[116]; ra = r8(f + 120); rv = f[128]; }
    u8 *d = table(n >= 148 && r8(f + 140) ? r8(f + 140) : r4(f + 40)); if (!d) return; u32 dn = ((Tab *)d)->len;
    /* the keyboard (PNP0303) says itself how its interrupt is told; some laptops have it low and lasting */
    for (u32 o = sizeof(Tab); o + 200 < dn; o++) { if (memcmp(d + o, "\x41\xd0\x03\x03", 4)) continue; for (u32 k = o + 4; k < o + 180; k++) if (d[k] == 0x89 && d[k + 1] == 6 && !d[k + 2] && d[k + 4] == 1 && r4(d + k + 5) == 1) { kb_how = (d[k + 3] & 2 ? 0 : 1u << 15) | (d[k + 3] & 4 ? 1u << 13 : 0); break; } break; }
    for (u32 o = sizeof(Tab); o + 16 < dn; o++) { if (memcmp(d + o, "_S5_", 4) || d[o + 4] != 0x12 || !(d[o - 1] == 8 || (d[o - 1] == '\\' && d[o - 2] == 8))) continue; u8 *p = d + o + 5; p += (*p >> 6) + 1; p++; u8 v[2]; for (int i = 0; i < 2; i++) { if (*p == 0x0a) p++; v[i] = *p++; } sa = v[0] & 7; sb = v[1] & 7; s5 = pm1a; break; }
}
void acpi_off(void) {
    if (!s5) return; if (smi && en && !(inw(pm1a) & 1)) { outb((u16)smi, en); for (u64 e = rdtsc() + tsc_khz * 2000; !(inw(pm1a) & 1) && rdtsc() < e;) {} }
    u16 a = (u16)((inw(pm1a) & ~0x3c00) | sa << 10), b = pm1b ? (u16)((inw(pm1b) & ~0x3c00) | sb << 10) : 0; outw((u16)pm1a, a); if (pm1b) outw((u16)pm1b, b); outw((u16)pm1a, a | 1 << 13); if (pm1b) outw((u16)pm1b, b | 1 << 13); for (u64 e = rdtsc() + tsc_khz * 2000; rdtsc() < e;) {}
}
void acpi_reset(void) { if (!ra) return; if (rk == 1) outb((u16)ra, rv); else if (rk == 0) { extern void map_regs(u64, u64); map_regs(ra, 1); *(volatile u8 *)P2V(ra) = rv; } for (u64 e = rdtsc() + tsc_khz * 200; rdtsc() < e;) {} }
