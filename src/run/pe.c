/* Reads the header of a Windows program. Trusts nothing in the file. */
#include "pe.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>
static unsigned u16(const uint8_t *p) { return p[0] | (unsigned)p[1] << 8; }
static uint32_t u32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

PeInfo pe_check(const char *path) {
    PeInfo r = { PE_NOREAD, false, false };
    FILE *f = fopen(path, "rb"); uint8_t b[64], h[24 + 240]; long size;
    if (!f) return r;
    if (fseek(f, 0, SEEK_END) || (size = ftell(f)) < 0 || fseek(f, 0, SEEK_SET)) { fclose(f); return r; }
    r.kind = PE_NOT;
    size_t n = fread(b, 1, sizeof b, f);
    if (n < 2 || b[0] != 'M' || b[1] != 'Z') goto out;
    if (n < sizeof b) { r.kind = PE_BROKEN; goto out; }
    uint32_t off = u32(b + 60);
    if (off >= (uint32_t)size) {     /* old DOS programs have rubbish there; so has a cut download */
        r.kind = u16(b + 24) >= 0x40 ? PE_BROKEN : PE_DOS; goto out;
    }
    memset(h, 0, sizeof h);
    if (fseek(f, (long)off, SEEK_SET)) { r.kind = PE_BROKEN; goto out; }
    n = fread(h, 1, sizeof h, f);
    if (n < 4 || memcmp(h, "PE\0\0", 4)) { r.kind = PE_DOS; goto out; }
    if (n < 24 + 72) { r.kind = PE_BROKEN; goto out; }
    unsigned machine = u16(h + 4), nsec = u16(h + 6), optsz = u16(h + 20), flags = u16(h + 22), magic = u16(h + 24), sub = u16(h + 24 + 68);
    if (magic != 0x10b && magic != 0x20b) { r.kind = PE_BROKEN; goto out; }
    unsigned dirs = magic == 0x20b ? 112 : 96, clr = dirs + 14 * 8;
    r.dotnet = optsz >= clr + 8 && n >= 24 + clr + 8 && u32(h + 24 + clr) != 0;
    r.console = sub == 3;
    /* every section must be inside the file, else the download was cut */
    for (unsigned i = 0; i < nsec && i < 96; i++) {
        uint8_t s[40]; long at = (long)off + 24 + (long)optsz + (long)i * 40;
        if (at >= size || fseek(f, at, SEEK_SET) || fread(s, 1, 40, f) != 40 ||
            (u32(s + 16) && (uint64_t)u32(s + 20) + u32(s + 16) > (uint64_t)size + 0x1000)) { r.kind = PE_BROKEN; goto out; }
    }
    if (sub >= 10 && sub <= 13) r.kind = PE_EFI;
    else if (sub == 1) r.kind = PE_DRIVER;
    else if (flags & 0x2000) r.kind = PE_LIBRARY;
    else if (machine == 0x8664) r.kind = PE_WIN64;
    else if (machine == 0x14c) r.kind = PE_WIN32;
    else r.kind = PE_ARM;
out:
    fclose(f); return r;
}
