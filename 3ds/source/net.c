#include "net.h"
#include "crypto.h"
#include "plat.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <netdb.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#define MAX_FRAME (12u << 20)
int net_state; char net_error[96], net_detail[48];
static struct sockaddr_in peer; static int stage, quick_fails, odd; /* stage: 1 connecting, 2 nothing exchanged yet, 3 talking */
static uint8_t key[32]; static int fd = -1; static uint32_t t_start, t_recv, t_ping;
static Channel tx, rx; static uint8_t cn[16], esk[32], epk[32], kid[8];
int net_v2, net_pinned, net_again; char net_next_key[65]; static int try_v1; /* bridges before 0.5.0 only know the first version */
char net_pair_code[8], net_pair_key[65]; static int pairing; static uint8_t psk[32], ppk[32], pn[16], pk_master[32];
typedef struct { uint8_t *p; size_t n, cap, off; } Buf;
static Buf in, out;
static uint8_t pool[32];
void net_stir(const void *d, size_t n) { uint32_t t = plat_ms(); Sha256 s; sha256_init(&s); sha256_update(&s, pool, 32); sha256_update(&s, &t, sizeof t); sha256_update(&s, d, n); sha256_final(&s, pool); }
static int random_bytes(uint8_t *p, size_t n) { /* n is 32 at most. XOR with the pool can't make good randomness worse */
    static uint32_t count; uint8_t h[32]; int good = plat_random(p, n); count++;
    HmacKey k; hmac_key(&k, pool, 32); hmac_parts(&k, (Part[]){{"out", 3}, {&count, sizeof count}}, 2, h); for (size_t i = 0; i < n; i++) p[i] ^= h[i];
    net_stir("next", 4); return good;
}
static void wipe(void *p, size_t n) { volatile uint8_t *v = p; while (n--) *v++ = 0; }
static uint8_t *room(Buf *b, size_t n) {
    if (b->off && b->off == b->n) b->off = b->n = 0;
    if (b->n + n > b->cap && b->off) { memmove(b->p, b->p + b->off, b->n - b->off); b->n -= b->off; b->off = 0; }
    if (b->n + n > b->cap) {
        size_t c = b->cap ? b->cap : 16384; while (c < b->n + n) c *= 2;
        uint8_t *q = realloc(b->p, c); if (!q) return NULL; b->p = q; b->cap = c;
    }
    return b->p + b->n;
}
static int hexv(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
int net_set_key(const char *h) {
    for (int i = 0; i < 32; i++) { int a = hexv(h[2*i]); if (a < 0) return 0; int b = hexv(h[2*i+1]); if (b < 0) return 0; key[i] = a << 4 | b; }
    return hexv(h[64]) < 0;
}
void net_close(void) { if (fd >= 0) { shutdown(fd, SHUT_RDWR); close(fd); } fd = -1; net_state = NET_OFF; in.n = in.off = out.n = out.off = 0; }
static void fail(const char *m) {
    net_again = net_state == NET_HANDSHAKE && !net_pinned && !try_v1; try_v1 = net_again;
    int e = errno; uint32_t took = plat_ms() - t_start; if (stage && stage < 3 && took < 2000) quick_fails++;
    snprintf(net_detail, sizeof net_detail, "code %d-%d, %lu ms%s", stage, e, (unsigned long)took, quick_fails > 1 ? ", retrying another way" : ""); stage = 0;
    net_close(); snprintf(net_error, sizeof net_error, "%s", m);
}
static int pending(int e) { return e == EINPROGRESS || e == EALREADY || e == EAGAIN || e == EWOULDBLOCK || e == EINTR; }
static void dial(const char *host, int port) {
    net_close(); net_error[0] = 0; stage = 1; odd = 0; t_start = plat_ms(); errno = 0;
    memset(&peer, 0, sizeof peer); peer.sin_family = AF_INET; peer.sin_port = htons(port);
    if (!inet_aton(host, &peer.sin_addr)) {
        struct hostent *h = gethostbyname(host);
        if (!h || !h->h_addr_list[0]) { fail("Can't find that address"); return; }
        memcpy(&peer.sin_addr, h->h_addr_list[0], 4);
    }
    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) { fail("Wi-Fi isn't ready"); return; }
    /* Normally the connection is made in the background. If that keeps failing at once, wait for it instead:
       slower, but it depends on less of the console's network code. */
    int wait = quick_fails > 1, r = 0;
    if (!wait) fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    r = connect(fd, (struct sockaddr *)&peer, sizeof peer);
    if (wait) { if (r == 0) fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK); }
    if (r < 0 && (wait || !pending(errno))) { fail("No answer from the bridge"); return; }
    net_state = NET_CONNECTING;
}
/* Asks by connecting again, which says "already connected" once it is. The console's poll() can't be used for this:
   its status bits don't match the ones in the headers, so a good connection can look like an error. */
static int connected(void) {
    if (connect(fd, (struct sockaddr *)&peer, sizeof peer) == 0 || errno == EISCONN) return 1;
    if (pending(errno)) return 0;
    struct sockaddr_in a; socklen_t l = sizeof a; int e = errno; if (getpeername(fd, (struct sockaddr *)&a, &l) == 0 && a.sin_port) return 1;
    errno = e; return ++odd > 20 ? -1 : 0; /* some stacks give a stray answer first */
}
void net_connect(const char *host, int port) { pairing = 0; dial(host, port); }
void net_pair(const char *host, int port) { pairing = 1; dial(host, port); }
static void raw(const void *d, size_t n) { uint8_t *p = room(&out, n); if (p) { memcpy(p, d, n); out.n += n; } }
void net_send(char type, const void *data, size_t n) {
    if (net_state != NET_READY || n + 1 > MAX_FRAME) return;
    uint32_t len = n + 1; uint8_t *p = room(&out, len + 20);
    if (!p) return;
    p[0] = len >> 24; p[1] = len >> 16; p[2] = len >> 8; p[3] = len; p[4] = type;
    if (n) memcpy(p + 5, data, n);
    channel_xor(&tx, p + 4, len); channel_tag(&tx, p + 4, len, p + 4 + len); tx.seq++;
    out.n += len + 20;
}
void net_sendf(char type, int nf, ...) {
    va_list v; size_t n = 0; va_start(v, nf); for (int i = 0; i < nf; i++) n += strlen(va_arg(v, const char *)) + 1; va_end(v);
    char *b = malloc(n + 1), *p = b; if (!b) return;
    va_start(v, nf); for (int i = 0; i < nf; i++) { const char *s = va_arg(v, const char *); size_t l = strlen(s) + 1; memcpy(p, s, l); p += l; } va_end(v);
    net_send(type, b, n ? n - 1 : 0); free(b);
}
int net_pending(void) { return out.n - out.off; }
static void handshake(void) {
    size_t need = net_v2 ? 80 : 48; if (in.n - in.off < need) return;
    const uint8_t *sn = in.p + in.off, *proof = sn + need - 32; uint8_t t[32]; HmacKey k; hmac_key(&k, key, 32);
    if (net_v2) { /* mix the pairing key with one-time keys, so recordings stay unreadable even if the pairing key gets out later */
        uint8_t sh[32], zero[32] = {0}, s[32]; const uint8_t *spk = sn + 16; x25519(sh, esk, spk); wipe(esk, 32);
        if (ct_equal(sh, zero, 32)) { fail("Key doesn't match the bridge"); return; }
        hmac_parts(&k, (Part[]){{"v2", 2}, {sh, 32}, {cn, 16}, {epk, 32}, {kid, 8}, {sn, 16}, {spk, 32}}, 7, s); hmac_key(&k, s, 32); wipe(sh, 32); wipe(s, 32);
    }
    hmac_parts(&k, (Part[]){{"srv", 3}, {cn, 16}, {sn, 16}}, 3, t);
    if (!ct_equal(t, proof, 32)) { fail("Key doesn't match the bridge"); return; }
    hmac_parts(&k, (Part[]){{"cli", 3}, {cn, 16}, {sn, 16}}, 3, t); raw(t, 32);
    hmac_parts(&k, (Part[]){{"c2s", 3}, {cn, 16}, {sn, 16}}, 3, t); channel_init(&tx, t);
    hmac_parts(&k, (Part[]){{"s2c", 3}, {cn, 16}, {sn, 16}}, 3, t); channel_init(&rx, t);
    if (net_v2) { hmac_parts(&k, (Part[]){{"next key", 8}}, 1, t); for (int i = 0; i < 32; i++) sprintf(net_next_key + 2 * i, "%02x", t[i]); }
    wipe(t, 32); wipe(&k, sizeof k); try_v1 = 0;
    in.off += need; net_state = NET_READY; quick_fails = 0; net_on_frame(1, "", 0); /* type 1: link is up */
}
static void pair_tick(uint32_t now) {
    const uint8_t *p = in.p + in.off;
    if (net_state == NET_PAIR_HELLO && in.n - in.off >= 48) {
        uint8_t sh[32], zero[32] = {0}, h[32]; Part tr[] = {{"pair", 4}, {ppk, 32}, {pn, 16}, {p, 32}, {p + 32, 16}};
        x25519(sh, psk, p); if (ct_equal(sh, zero, 32)) { fail("Pairing failed"); return; }
        HmacKey k; hmac_key(&k, sh, 32); hmac_parts(&k, tr, 5, pk_master);
        /* the code covers the public values only, so showing it reveals nothing */
        Sha256 s; sha256_init(&s); tr[0].d = "code"; for (int i = 0; i < 5; i++) sha256_update(&s, tr[i].d, tr[i].n);
        sha256_final(&s, h);
        snprintf(net_pair_code, sizeof net_pair_code, "%06lu", (unsigned long)(((uint32_t)h[0] << 24 | h[1] << 16 | h[2] << 8 | h[3]) % 1000000));
        raw(ppk, 32); raw(pn, 16); in.off += 48; net_state = NET_PAIR_CODE; t_start = now; memset(psk, 0, 32); app_dirty = 1;
    } else if (net_state == NET_PAIR_WAIT && in.n - in.off >= 32) {
        uint8_t t[32]; HmacKey k; hmac_key(&k, pk_master, 32); hmac_parts(&k, (Part[]){{"bridge ok", 9}}, 1, t);
        if (!ct_equal(t, p, 32)) { fail("Pairing failed"); return; }
        hmac_parts(&k, (Part[]){{"device key", 10}}, 1, t); for (int i = 0; i < 32; i++) sprintf(net_pair_key + 2 * i, "%02x", t[i]);
        net_close(); net_state = NET_PAIRED; memset(pk_master, 0, 32); app_dirty = 1; return;
    }
    if (now - t_start > 120000) fail("Pairing took too long, try again");
}
void net_pair_answer(int same) {
    if (net_state != NET_PAIR_CODE) return;
    if (!same) { fail("Pairing cancelled"); return; }
    uint8_t t[32]; HmacKey k; hmac_key(&k, pk_master, 32); hmac_parts(&k, (Part[]){{"console ok", 10}}, 1, t); raw(t, 32); net_state = NET_PAIR_WAIT;
}
int net_discover(char *host, size_t cap, int *port, char *name, size_t ncap, int *pair) {
    static int u = -1; static uint32_t retry;
    if (u < 0) {
        if (plat_ms() < retry) return 0;
        retry = plat_ms() + 3000; if ((u = socket(AF_INET, SOCK_DGRAM, 0)) < 0) return 0;
        struct sockaddr_in a; memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons(4748); int one = 1; setsockopt(u, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
        if (bind(u, (struct sockaddr *)&a, sizeof a) < 0) { close(u); u = -1; return 0; }
        fcntl(u, F_SETFL, fcntl(u, F_GETFL, 0) | O_NONBLOCK);
    }
    struct sockaddr_in f; socklen_t l = sizeof f; char b[80]; int n = recvfrom(u, b, sizeof b - 1, 0, (struct sockaddr *)&f, &l);
    if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK) { close(u); u = -1; return 0; }
    if (n < 8 || memcmp(b, "CDSB", 4)) return 0;
    b[n] = 0; for (char *c = b + 7; *c; c++) if ((unsigned char)*c < 32 || (unsigned char)*c > 126) *c = '?';
    *port = (uint8_t)b[4] << 8 | (uint8_t)b[5]; *pair = b[6] == 1; snprintf(host, cap, "%s", inet_ntoa(f.sin_addr)); snprintf(name, ncap, "%s", b + 7); return 1;
}
void net_tick(uint32_t now) {
    if (net_state == NET_OFF || net_state == NET_PAIRED) return;
    if (net_state == NET_CONNECTING) {
        int c = connected();
        if (c > 0) {
            stage = 2; t_recv = t_ping = t_start = now;
            if (pairing) { /* commit to our public key first, so nobody in the middle can hunt for a matching code */
                uint8_t c[32]; Sha256 s; if (!random_bytes(psk, 32)) { fail("Can't make a safe key. Scan the code instead"); return; }
                random_bytes(pn, 16); x25519(ppk, psk, X25519_BASE);
                sha256_init(&s); sha256_update(&s, "commit", 6); sha256_update(&s, ppk, 32); sha256_update(&s, pn, 16); sha256_final(&s, c);
                raw("CDP1", 4); raw(c, 32); net_state = NET_PAIR_HELLO;
            } else {
                uint8_t id[32]; Sha256 s; sha256_init(&s); sha256_update(&s, "id", 2); sha256_update(&s, key, 32); sha256_final(&s, id);
                random_bytes(cn, 16); memcpy(kid, id, 8); net_v2 = net_pinned || !try_v1; net_next_key[0] = 0;
                if (net_v2) { random_bytes(esk, 32); x25519(epk, esk, X25519_BASE); }
                raw(net_v2 ? "CDS2" : "CDS1", 4); raw(cn, 16); if (net_v2) raw(epk, 32); raw(id, 8); net_state = NET_HANDSHAKE;
            }
        } else { if (c < 0 || now - t_start > 8000) fail("No answer from the bridge"); return; }
    }
    while (out.off < out.n) {
        size_t n = out.n - out.off; if (n > 16384) n = 16384;
        int r = send(fd, out.p + out.off, n, 0);
        if (r > 0) { out.off += r; t_recv = now; } else if (r < 0 && (pending(errno) || (errno == ENOTCONN && stage == 2 && now - t_start < 8000))) break;
        else { fail("Connection dropped"); return; }
    }
    int ended = 0;
    for (int i = 0; i < 16; i++) {
        uint8_t *p = room(&in, 16384); if (!p) { fail("Out of memory"); return; }
        int r = recv(fd, p, 16384, 0);
        if (r > 0) { in.n += r; t_recv = now; stage = 3; } else if (r < 0 && (pending(errno) || (errno == ENOTCONN && stage == 2 && now - t_start < 8000))) break;
        else { ended = 1; break; } /* read what already arrived before acting on the hang-up */
    }
    if (net_state >= NET_PAIR_HELLO) { pair_tick(now); if (ended && net_state != NET_OFF && net_state != NET_PAIRED) fail(net_state == NET_READY ? "Connection dropped" : net_state >= NET_PAIR_HELLO ? "The bridge ended the pairing" : "The bridge doesn't know this console"); return; }
    if (net_state == NET_HANDSHAKE) { handshake(); if (net_state == NET_HANDSHAKE && now - t_start > 15000) fail("No answer from the bridge"); }
    while (net_state == NET_READY && in.n - in.off >= 4) {
        uint8_t *p = in.p + in.off, tag[16]; uint32_t len = (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
        if (!len || len > MAX_FRAME) { fail("Bad data from the bridge"); return; }
        if (in.n - in.off < len + 20) break;
        channel_tag(&rx, p + 4, len, tag);
        if (!ct_equal(tag, p + 4 + len, 16)) { fail("Bad data from the bridge"); return; }
        channel_xor(&rx, p + 4, len); rx.seq++; p[4 + len] = 0; in.off += len + 20;
        net_on_frame(p[4], (char *)p + 5, len - 1);
    }
    if (ended) { if (net_state != NET_OFF) fail(net_state == NET_READY ? "Connection dropped" : net_state >= NET_PAIR_HELLO ? "The bridge ended the pairing" : "The bridge doesn't know this console"); return; }
    if (net_state == NET_READY) {
        if (now - t_ping > 10000) { t_ping = now; net_send('K', "", 0); }
        if (now - t_recv > 30000) fail("Connection dropped");
    }
}
