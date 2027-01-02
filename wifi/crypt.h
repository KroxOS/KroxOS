#pragma once
#include <stddef.h>
#include <stdint.h>
void sha1(const void *d, size_t n, uint8_t o[20]); void sha256(const void *d, size_t n, uint8_t o[32]);
typedef struct { const void *p; size_t n; } Bit;      /* a message in several pieces */
void hmac_sha1(const uint8_t *k, size_t kn, const Bit *b, int c, uint8_t o[20]); void hmac_sha256(const uint8_t *k, size_t kn, const Bit *b, int c, uint8_t o[32]);
void wpa_psk(const char *pass, const uint8_t *ssid, size_t sn, uint8_t o[32]);                       /* password and name -> key */
void prf_sha1(const uint8_t *k, size_t kn, const char *label, const uint8_t *d, size_t dn, uint8_t *o, size_t on); void kdf_sha256(const uint8_t *k, size_t kn, const char *label, const uint8_t *d, size_t dn, uint8_t *o, size_t on);
void aes_put(const uint8_t k[16], const uint8_t in[16], uint8_t o[16]); void aes_cmac(const uint8_t k[16], const uint8_t *d, size_t n, uint8_t o[16]);
int aes_unwrap(const uint8_t k[16], const uint8_t *in, size_t n, uint8_t *o);                        /* n-8 bytes come out; -1: it was not wrapped with this key */
int same(const void *a, const void *b, size_t n);                                                      /* takes as long whether they differ early or late */
