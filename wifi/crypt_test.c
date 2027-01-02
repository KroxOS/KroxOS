/* The numbers printed in FIPS 180, FIPS 197, RFC 2202, 3394, 4231, 4493 and IEEE 802.11 annex J, and then OpenSSL as a second opinion on random ones. */
#include "crypt.h"
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/aes.h>
#include <openssl/rand.h>
#include <stdio.h>
#include <string.h>
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
static int bad; static void is(const char *n, const uint8_t *g, const char *hex) { char b[200]; size_t k = strlen(hex) / 2; for (size_t i = 0; i < k; i++) sprintf(b + i * 2, "%02x", g[i]); int ok = !strcmp(b, hex); if (!ok) bad++; printf("%s %s\n", ok ? "ok  " : "FAIL", n); if (!ok) printf("  got %s\n want %s\n", b, hex); }
static void un(uint8_t *o, const char *h) { for (; *h; h += 2) { unsigned v; sscanf(h, "%2x", &v); *o++ = (uint8_t)v; } }
int main(void) {
    uint8_t o[256], k[64], d[256]; sha1("abc", 3, o); is("SHA-1 abc", o, "a9993e364706816aba3e25717850c26c9cd0d89d"); sha256("abc", 3, o); is("SHA-256 abc", o, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    Bit b = { "what do ya want for nothing?", 28 }; hmac_sha1((uint8_t *)"Jefe", 4, &b, 1, o); is("HMAC-SHA1", o, "effcdf6ae5eb2fa2d27416d5f184df9c259a7c79"); hmac_sha256((uint8_t *)"Jefe", 4, &b, 1, o); is("HMAC-SHA256", o, "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
    wpa_psk("password", (uint8_t *)"IEEE", 4, o); is("password -> key (IEEE)", o, "f42c6fc52df0ebef9ebb4b90b38a5f902e83fe1b135a70e23aed762e9710a12e"); wpa_psk("ThisIsAPassword", (uint8_t *)"ThisIsASSID", 11, o); is("password -> key (2)", o, "0dc0d6eb90555ed6419756b9a15ec3e3209b63df707dd508d14581f8982721af");
    memset(k, 0x0b, 20); prf_sha1(k, 20, "prefix", (uint8_t *)"Hi There", 8, o, 64); is("PRF-512", o, "bcd4c650b30b9684951829e0d75f9d54b862175ed9f00606e17d8da35402ffee75df78c3d31e0f889f012120c0862beb67753e7439ae242edb8373698356cf5a");
    un(k, "000102030405060708090a0b0c0d0e0f"); un(d, "00112233445566778899aabbccddeeff"); aes_put(k, d, o); is("AES-128", o, "69c4e0d86a7b0430d8cdb78070b4c55a"); un(d, "1fa68b0a8112b447aef34bd8fb5a7b829d3e862371d2cfe5"); if (aes_unwrap(k, d, 24, o) != 16) { bad++; puts("FAIL unwrap"); } is("AES unwrap", o, "00112233445566778899aabbccddeeff"); d[3] ^= 1; if (aes_unwrap(k, d, 24, o) != -1) { bad++; puts("FAIL a changed key was taken"); }
    un(k, "2b7e151628aed2a6abf7158809cf4f3c"); un(d, "6bc1bee22e409f96e93d7e117393172aae2d8a571e03ac9c9eb76fac45af8e5130c81c46a35ce411"); aes_cmac(k, d, 0, o); is("CMAC 0", o, "bb1d6929e95937287fa37d129b756746"); aes_cmac(k, d, 16, o); is("CMAC 16", o, "070a16b46b4d4144f79bdd9dd04a287c"); aes_cmac(k, d, 40, o); is("CMAC 40", o, "dfa66747de9ae63030ca32611497c827");
    int n = 0; for (int t = 0; t < 3000; t++) { uint8_t m[300], x[32], y[300]; unsigned l = 0, mn, kn; RAND_bytes((uint8_t *)&mn, 4); RAND_bytes((uint8_t *)&kn, 4); mn %= 300; kn %= 64; RAND_bytes(m, 300); RAND_bytes(k, 64); Bit q[2] = { { m, mn / 3 }, { m + mn / 3, mn - mn / 3 } };
        HMAC(EVP_sha1(), k, (int)kn, m, mn, x, &l); hmac_sha1(k, kn, q, 2, o); n += memcmp(x, o, 20) != 0; HMAC(EVP_sha256(), k, (int)kn, m, mn, x, &l); hmac_sha256(k, kn, q, 2, o); n += memcmp(x, o, 32) != 0; AES_KEY a; AES_set_encrypt_key(k, 128, &a); AES_encrypt(m, x, &a); aes_put(k, m, o); n += memcmp(x, o, 16) != 0; unsigned wn = 16 + mn % 20 * 8; AES_wrap_key(&a, NULL, y, m, wn); n += aes_unwrap(k, y, wn + 8, d) != (int)wn || memcmp(d, m, wn); }
    printf("%s 12000 random ones against OpenSSL\n", n ? "FAIL" : "ok  "); bad += n; return bad != 0;
}
