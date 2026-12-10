/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: lockdown: TLS streams over a multiplexor connection. */

/* Copyright (C) 2026 Valentin Radu */
#include <string.h>
#include <mbedtls/error.h>
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/link/lockdown/lockdown.h"
#include "plugins/carplay/link/lockdown/session.h"

static unsigned g_recv_ms = 8000;   /* how long a TLS read waits for data (short: polling) */

static int bio_send(void* ctx, const unsigned char* buf, size_t len)
{
    struct tcpc* c = (struct tcpc*)ctx;
    const unsigned n = len > 16000 ? 16000 : (unsigned)len;
    if (c->closed)
        return MBEDTLS_ERR_NET_CONN_RESET;
    return mux_tcp_send(c, TCP_ACK, buf, n) ? MBEDTLS_ERR_NET_SEND_FAILED : (int)n;
}

static int bio_recv(void* ctx, unsigned char* buf, size_t len)
{
    struct tcpc* c = (struct tcpc*)ctx;
    const long long until = ms_now() + g_recv_ms;
    unsigned n;
    while (!c->datan && !c->closed && ms_now() < until)
        if (mux_tcp_poll(200) < 0)
            return MBEDTLS_ERR_NET_RECV_FAILED;
    if (!c->datan)
        return c->closed ? MBEDTLS_ERR_NET_CONN_RESET
                         : g_recv_ms < 8000 ? MBEDTLS_ERR_SSL_WANT_READ : MBEDTLS_ERR_SSL_TIMEOUT;
    n = c->datan < len ? c->datan : (unsigned)len;
    memcpy(buf, c->data, n);
    memmove(c->data, c->data + n, c->datan - n);
    c->datan -= n;
    return (int)n;
}

void tls_error(const char* what, int r)
{
    char e[160];
    mbedtls_strerror(r, e, sizeof(e));
    say("tls: %s: -0x%04x %s", what, (unsigned)-r, e);
}

/* frees the TLS contexts of a stream. A stream that
 * never had TLS (tls_made 0, also a zeroed one) is left alone. */
void stream_free(struct stream* s)
{
    if (!s->tls_made)
        return;
    mbedtls_ssl_free(&s->ssl);
    mbedtls_ssl_config_free(&s->conf);
    s->tls = s->tls_made = 0;
}

static int stream_tls_setup(struct stream* s, mbedtls_x509_crt* cert, mbedtls_pk_context* key)
{
    int r;
    mbedtls_ssl_init(&s->ssl);
    mbedtls_ssl_config_init(&s->conf);
    s->tls_made = 1;
    r = mbedtls_ssl_config_defaults(&s->conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                                    MBEDTLS_SSL_PRESET_DEFAULT);
    if (r) {
        tls_error("config", r);
        return -1;
    }
    mbedtls_ssl_conf_authmode(&s->conf, MBEDTLS_SSL_VERIFY_NONE);
    mbedtls_ssl_conf_rng(&s->conf, cp_rng, 0);
    mbedtls_ssl_conf_max_tls_version(&s->conf, MBEDTLS_SSL_VERSION_TLS1_2);
    r = mbedtls_ssl_conf_own_cert(&s->conf, cert, key);
    if (!r)
        r = mbedtls_ssl_setup(&s->ssl, &s->conf);
    if (r) {
        tls_error("setup", r);
        return -1;
    }
    mbedtls_ssl_set_bio(&s->ssl, s->c, bio_send, bio_recv, 0);
    while ((r = mbedtls_ssl_handshake(&s->ssl)) != 0)
        if (r != MBEDTLS_ERR_SSL_WANT_READ && r != MBEDTLS_ERR_SSL_WANT_WRITE) {
            tls_error("handshake", r);
            return -1;
        }
    s->tls = 1;
    say("tls: %s, %s", mbedtls_ssl_get_version(&s->ssl), mbedtls_ssl_get_ciphersuite(&s->ssl));
    return 0;
}

int stream_tls(struct stream* s, mbedtls_x509_crt* cert, mbedtls_pk_context* key)
{
    if (!stream_tls_setup(s, cert, key))
        return 0;
    cp_fail(CP_R_TLS_FAIL);
    stream_free(s);
    return -1;
}

int stream_write(struct stream* s, const unsigned char* b, unsigned n)
{
    while (n) {
        int r;
        if (!s->tls) {
            const unsigned k = n > 16000 ? 16000 : n;
            if (mux_tcp_send(s->c, TCP_ACK, b, k))
                return -1;
            b += k;
            n -= k;
            continue;
        }
        r = mbedtls_ssl_write(&s->ssl, b, n);
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE)
            continue;
        if (r <= 0) {
            tls_error("write", r);
            return -1;
        }
        b += r;
        n -= (unsigned)r;
    }
    return 0;
}

int stream_read(struct stream* s, unsigned char* b, unsigned n, unsigned ms)
{
    if (!s->tls)
        return mux_tcp_take(s->c, b, n, ms);
    while (n) {
        const int r = mbedtls_ssl_read(&s->ssl, b, n);
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE)
            continue;
        if (r <= 0) {
            if (r != MBEDTLS_ERR_SSL_TIMEOUT)
                tls_error("read", r);
            return -1;
        }
        b += r;
        n -= (unsigned)r;
    }
    return 0;
}

int stream_read_some(struct stream* s, unsigned char* b, unsigned n, unsigned ms)
{
    int r;
    if (!s->tls) {
        if (!s->c->datan && mux_tcp_poll(ms) < 0)
            return -1;
        if (!s->c->datan)
            return s->c->closed ? -1 : 0;
        r = (int)(s->c->datan < n ? s->c->datan : n);
        mux_tcp_take(s->c, b, (unsigned)r, 0);
        return r;
    }
    g_recv_ms = ms;
    r = mbedtls_ssl_read(&s->ssl, b, n);
    g_recv_ms = 8000;
    if (r == MBEDTLS_ERR_SSL_TIMEOUT || r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE)
        return 0;
    if (r <= 0) {
        tls_error("read", r);
        return -1;
    }
    return r;
}
