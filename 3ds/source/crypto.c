#include "crypto.h"
#include <string.h>
static const uint32_t K[64] = {
0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
#define R(x,n) ((x) >> (n) | (x) << (32 - (n)))
static void block(uint32_t *h, const uint8_t *p) {
    uint32_t w[64], a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],k=h[7];
    for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[4*i] << 24 | p[4*i+1] << 16 | p[4*i+2] << 8 | p[4*i+3];
    for (int i = 16; i < 64; i++) w[i] = w[i-16] + w[i-7] + (R(w[i-15],7)^R(w[i-15],18)^w[i-15]>>3) + (R(w[i-2],17)^R(w[i-2],19)^w[i-2]>>10);
    for (int i = 0; i < 64; i++) {
        uint32_t t = k + (R(e,6)^R(e,11)^R(e,25)) + ((e&f)^(~e&g)) + K[i] + w[i], u = (R(a,2)^R(a,13)^R(a,22)) + ((a&b)^(a&c)^(b&c));
        k=g; g=f; f=e; e=d+t; d=c; c=b; b=a; a=t+u;
    }
    h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=k;
}
void sha256_init(Sha256 *s) {
    static const uint32_t iv[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    memcpy(s->h, iv, 32); s->len = 0;
}
void sha256_update(Sha256 *s, const void *d, size_t n) {
    const uint8_t *p = d; size_t have = s->len & 63; s->len += n;
    if (have) { size_t t = 64 - have; if (t > n) t = n; memcpy(s->buf + have, p, t); p += t; n -= t; if (have + t < 64) return; block(s->h, s->buf); }
    for (; n >= 64; p += 64, n -= 64) block(s->h, p);
    if (n) memcpy(s->buf, p, n);
}
void sha256_final(Sha256 *s, uint8_t out[32]) {
    uint64_t bits = s->len * 8; uint8_t pad[72] = {0x80}; size_t n = ((s->len & 63) < 56 ? 56 : 120) - (s->len & 63);
    for (int i = 0; i < 8; i++) pad[n + i] = bits >> (56 - 8 * i);
    sha256_update(s, pad, n + 8);
    for (int i = 0; i < 32; i++) out[i] = s->h[i >> 2] >> (24 - 8 * (i & 3));
}
void hmac_key(HmacKey *k, const uint8_t *key, size_t n) {
    uint8_t b[64] = {0};
    if (n > 64) { Sha256 s; sha256_init(&s); sha256_update(&s, key, n); sha256_final(&s, b); } else memcpy(b, key, n);
    for (int i = 0; i < 64; i++) b[i] ^= 0x36;
    sha256_init(&k->in); sha256_update(&k->in, b, 64);
    for (int i = 0; i < 64; i++) b[i] ^= 0x36 ^ 0x5c;
    sha256_init(&k->out); sha256_update(&k->out, b, 64);
}
void hmac_parts(const HmacKey *k, const Part *p, int np, uint8_t out[32]) {
    Sha256 s = k->in; uint8_t t[32];
    for (int i = 0; i < np; i++) sha256_update(&s, p[i].d, p[i].n);
    sha256_final(&s, t); s = k->out; sha256_update(&s, t, 32); sha256_final(&s, out);
}
int ct_equal(const uint8_t *a, const uint8_t *b, size_t n) { uint8_t d = 0; while (n--) d |= *a++ ^ *b++; return d == 0; }
static void be64(uint8_t *o, uint64_t v) { for (int i = 0; i < 8; i++) o[i] = v >> (56 - 8 * i); }
void channel_init(Channel *c, const uint8_t key[32]) {
    HmacKey k; uint8_t t[32]; hmac_key(&k, key, 32);
    hmac_parts(&k, (Part[]){{"enc", 3}}, 1, t); hmac_key(&c->enc, t, 32);
    hmac_parts(&k, (Part[]){{"mac", 3}}, 1, t); hmac_key(&c->mac, t, 32);
    c->seq = 0;
}
void channel_xor(Channel *c, uint8_t *d, size_t n) {
    uint8_t ctr[12], ks[32]; be64(ctr, c->seq);
    for (uint32_t i = 0; n; i++) {
        ctr[8] = i >> 24; ctr[9] = i >> 16; ctr[10] = i >> 8; ctr[11] = i;
        hmac_parts(&c->enc, (Part[]){{ctr, 12}}, 1, ks);
        size_t t = n < 32 ? n : 32; for (size_t j = 0; j < t; j++) d[j] ^= ks[j];
        d += t; n -= t;
    }
}
void channel_tag(Channel *c, const uint8_t *d, size_t n, uint8_t tag[16]) {
    uint8_t hd[12], t[32]; be64(hd, c->seq); hd[8] = n >> 24; hd[9] = n >> 16; hd[10] = n >> 8; hd[11] = n;
    hmac_parts(&c->mac, (Part[]){{hd, 12}, {d, n}}, 2, t); memcpy(tag, t, 16);
}

/* Field arithmetic modulo 2^255-19 in sixteen 16-bit limbs, following the public-domain TweetNaCl layout. */
typedef int64_t fe[16];
const uint8_t X25519_BASE[32] = {9};
static void carry(fe o) { for (int i = 0; i < 16; i++) { o[i] += 1LL << 16; int64_t c = o[i] >> 16; o[(i + 1) * (i < 15)] += c - 1 + 37 * (c - 1) * (i == 15); o[i] -= c * 65536; } }
static void cswap(fe p, fe q, int b) { int64_t c = ~(int64_t)(b - 1); for (int i = 0; i < 16; i++) { int64_t t = c & (p[i] ^ q[i]); p[i] ^= t; q[i] ^= t; } }
static void add(fe o, const fe a, const fe b) { for (int i = 0; i < 16; i++) o[i] = a[i] + b[i]; }
static void sub(fe o, const fe a, const fe b) { for (int i = 0; i < 16; i++) o[i] = a[i] - b[i]; }
static void mul(fe o, const fe a, const fe b) {
    int64_t t[31] = {0};
    for (int i = 0; i < 16; i++) for (int j = 0; j < 16; j++) t[i + j] += a[i] * b[j];
    for (int i = 0; i < 15; i++) t[i] += 38 * t[i + 16];
    memcpy(o, t, sizeof(fe)); carry(o); carry(o);
}
void x25519(uint8_t out[32], const uint8_t scalar[32], const uint8_t point[32]) {
    static const fe k121665 = {0xDB41, 1}; uint8_t z[32]; fe x, a = {1}, b, c = {0}, d = {1}, e, f, m, t;
    memcpy(z, scalar, 32); z[31] = (z[31] & 127) | 64; z[0] &= 248;
    for (int i = 0; i < 16; i++) x[i] = point[2*i] + ((int64_t)point[2*i+1] << 8);
    x[15] &= 0x7fff; memcpy(b, x, sizeof b);
    for (int i = 254; i >= 0; i--) {
        int r = (z[i >> 3] >> (i & 7)) & 1; cswap(a, b, r); cswap(c, d, r);
        add(e, a, c); sub(a, a, c); add(c, b, d); sub(b, b, d); mul(d, e, e); mul(f, a, a); mul(a, c, a); mul(c, b, e);
        add(e, a, c); sub(a, a, c); mul(b, a, a); sub(c, d, f); mul(a, c, k121665); add(a, a, d); mul(c, c, a); mul(a, d, f); mul(d, b, x); mul(b, e, e);
        cswap(a, b, r); cswap(c, d, r);
    }
    memcpy(m, c, sizeof m); for (int i = 253; i >= 0; i--) { mul(m, m, m); if (i != 2 && i != 4) mul(m, m, c); }
    mul(t, a, m); carry(t); carry(t); carry(t);
    for (int j = 0; j < 2; j++) {
        m[0] = t[0] - 0xffed; for (int i = 1; i < 15; i++) { m[i] = t[i] - 0xffff - ((m[i-1] >> 16) & 1); m[i-1] &= 0xffff; }
        m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1); int b2 = (m[15] >> 16) & 1; m[14] &= 0xffff; cswap(t, m, 1 - b2);
    }
    for (int i = 0; i < 16; i++) { out[2*i] = t[i]; out[2*i+1] = t[i] >> 8; }
}
