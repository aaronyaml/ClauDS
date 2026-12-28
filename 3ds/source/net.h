#pragma once
#include <stdint.h>
#include <stddef.h>
/* Encrypted, authenticated link to the bridge. See docs/PROTOCOL.md. */
enum { NET_OFF, NET_CONNECTING, NET_HANDSHAKE, NET_READY, NET_PAIR_HELLO, NET_PAIR_CODE, NET_PAIR_WAIT, NET_PAIRED };
extern int net_state;
extern char net_error[96], net_detail[48]; /* the second is for bug reports */
int  net_set_key(const char *hex);           /* 64 hex digits; returns 1 if valid */
void net_connect(const char *host, int port);
void net_close(void);
void net_tick(uint32_t now);
int  net_pending(void);                      /* bytes not yet sent */
void net_send(char type, const void *data, size_t n);
void net_sendf(char type, int nfields, ...); /* const char* fields, joined with NUL */
void net_on_frame(char type, char *data, size_t n); /* provided by app.c; data is NUL-terminated */
/* Pairing: both sides show net_pair_code, and the person checks that they match. */
extern char net_pair_code[8], net_pair_key[65];
void net_pair(const char *host, int port);
void net_pair_answer(int same);
/* Finds bridges on the same network. Returns 1 when one has announced itself. */
int  net_discover(char *host, size_t cap, int *port, char *name, size_t ncap, int *pairing);
