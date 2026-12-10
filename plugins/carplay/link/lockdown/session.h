/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: lockdown: the multiplexor, TLS streams and pairing the parts of the lockdown code share. */

/* Copyright (C) 2026 Valentin Radu */
#ifndef NBT_CARPLAY_LOCKDOWN_SESSION_H
#define NBT_CARPLAY_LOCKDOWN_SESSION_H

#include <mbedtls/net_sockets.h>
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/link/lockdown/lockdown.h"

enum { MUX_TCP = 6, TCP_FIN = 0x01, TCP_SYN = 0x02, TCP_RST = 0x04, TCP_ACK = 0x10, LOCKDOWN_PORT = 62078 };

struct mux_state {
    struct usb* u;
    unsigned char rx[70000];
    unsigned rxn;
    unsigned seq, ack, next_port;
    unsigned err_said;   /* the error status of a read the last "read ended with status" line was for (diagnostic) */
};

struct tcpc {
    unsigned sport, dport, tseq, tack, connected, closed;
    unsigned char data[131072];
    unsigned datan;
};

struct stream {
    struct tcpc* c;
    int tls;        /* the handshake is done: reads and writes go through TLS */
    int tls_made;   /* ssl and conf are initialised: stream_free() frees them */
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config conf;
};

struct pair_state {
    char host_id[40], buid[40];
    char root_key[4096], root_cert[4096], host_key[4096], host_cert[4096], device_cert[4096];
};

extern struct mux_state g_mux;
extern struct tcpc g_tc[3];
int mux_send_raw(const unsigned char* data, unsigned n);
int mux_send(unsigned protocol, const unsigned char* payload, unsigned n);
int mux_frame(unsigned char* f, unsigned* n, unsigned ms);
int mux_tcp_send(struct tcpc* c, unsigned flags, const unsigned char* payload, unsigned n);
int mux_tcp_poll(unsigned ms);
struct tcpc* mux_tcp_open(unsigned slot, unsigned port);
void mux_tcp_close(struct tcpc* c);
int mux_tcp_take(struct tcpc* c, unsigned char* out, unsigned n, unsigned ms);
void tls_error(const char* what, int r);
void stream_free(struct stream* s);
int stream_tls(struct stream* s, mbedtls_x509_crt* cert, mbedtls_pk_context* key);
int stream_read(struct stream* s, unsigned char* b, unsigned n, unsigned ms);
extern char g_answer[65536];
int plist_value(const char* xml, const char* key, char* out, unsigned size);
int lockdown_request(struct stream* s, const char* body);
int lockdown_error(char* e, unsigned size);
extern struct pair_state g_pair;
int pair_load(void);
int lockdown_connect(struct stream* s);
int pair_timed(void);
int pair_identity(mbedtls_x509_crt* cert, mbedtls_pk_context* key);

#endif
