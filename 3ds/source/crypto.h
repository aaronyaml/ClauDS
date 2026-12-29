#pragma once
#include <stdint.h>
#include <stddef.h>
typedef struct { uint32_t h[8]; uint64_t len; uint8_t buf[64]; } Sha256;
void sha256_init(Sha256 *s);
void sha256_update(Sha256 *s, const void *d, size_t n);
void sha256_final(Sha256 *s, uint8_t out[32]);
typedef struct { Sha256 in, out; } HmacKey; /* key schedule, reusable */
void hmac_key(HmacKey *k, const uint8_t *key, size_t n);
typedef struct { const void *d; size_t n; } Part;
void hmac_parts(const HmacKey *k, const Part *p, int np, uint8_t out[32]);
int  ct_equal(const uint8_t *a, const uint8_t *b, size_t n);
/* One direction of a connection: HMAC-SHA256 in counter mode, then a 128-bit HMAC tag. */
typedef struct { HmacKey enc, mac; uint64_t seq; } Channel;
void channel_init(Channel *c, const uint8_t key[32]);
void channel_xor(Channel *c, uint8_t *d, size_t n);
void channel_tag(Channel *c, const uint8_t *d, size_t n, uint8_t tag[16]);
/* X25519 (RFC 7748). Used for pairing and for each connection's one-time keys. */
void x25519(uint8_t out[32], const uint8_t scalar[32], const uint8_t point[32]);
extern const uint8_t X25519_BASE[32];
