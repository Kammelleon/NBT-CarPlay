/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: lockdown and the carkit service over the USB multiplexor. */

/* Copyright (C) 2026 Valentin Radu */
#include <stdlib.h>
#include <string.h>
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/link/lockdown/lockdown.h"
#include "plugins/carplay/link/lockdown/session.h"

static struct stream g_session, g_carkit;
static mbedtls_x509_crt g_cert;
static mbedtls_pk_context g_key;

static int start_session(void)
{
    char body[512], value[256];
    stream_free(&g_session);   /* a session of an earlier attempt */
    if (lockdown_connect(&g_session))
        return -1;
    snprintf(body, sizeof(body),
             "<key>Request</key>\n<string>StartSession</string>\n<key>HostID</key>\n<string>%s</string>\n"
             "<key>SystemBUID</key>\n<string>%s</string>\n",
             g_pair.host_id, g_pair.buid);
    if (lockdown_request(&g_session, body))
        return -1;
    if (lockdown_error(value, sizeof(value))) {
        mux_tcp_close(g_session.c);
        if (strcmp(value, "InvalidHostID"))
            cp_fail(CP_R_LOCKDOWN_ERROR);
        return !strcmp(value, "InvalidHostID") ? -2 : -1;   /* -2: the iPhone forgot us */
    }
    if (plist_value(g_answer, "EnableSessionSSL", value, sizeof(value)) && !strcmp(value, "true")) {
        mbedtls_x509_crt_free(&g_cert);
        mbedtls_pk_free(&g_key);
        mbedtls_x509_crt_init(&g_cert);
        mbedtls_pk_init(&g_key);
        if (pair_identity(&g_cert, &g_key) || stream_tls(&g_session, &g_cert, &g_key))
            return -1;
    } else
        say("lockdown: session without TLS");
    return 0;
}

/* the multiplexor's version exchange (version 2): 0 = done, -1 = not */
static int mux_version(void)
{
    unsigned char v[20];
    static unsigned char f[70000];
    unsigned n;
    int r;
    memset(v, 0, sizeof(v));
    put32(v + 4, 20);
    put32(v + 8, 2);
    if (mux_send_raw(v, 20)) {
        cp_fail(CP_R_MUX_WRITE_ERROR);
        return -1;
    }
    for (;;) {
        r = mux_frame(f, &n, 5000);
        if (r <= 0) {
            say("mux: no version answer (%s)", r ? "the multiplexor failed" : "nothing within 5 s");
            cp_fail(CP_R_MUX_NO_VERSION);
            return -1;
        }
        if (get32(f) == 0 && n == 20)
            break;
    }
    say("mux: version %u", get32(f + 8));
    cp_phase(PH_MUX);
    v[0] = 7;
    if (mux_send(2, v, 1)) {
        cp_fail(CP_R_MUX_WRITE_ERROR);
        return -1;
    }
    return 0;
}

/* the pair record (kept or made now) and a lockdown session with it; paired again once when the iPhone forgot us */
static int paired_session(void)
{
    int r;
    if (pair_load() == 0) {
        say("pair: record from the state directory (HostID %s)", g_pair.host_id);
        cp_phase(PH_PAIR_RECORD);
    } else if (pair_timed())
        return -1;
    r = start_session();
    if (r == -2) {
        say("pair: the iPhone does not know this record any more: pairing again");
        memset(&g_pair, 0, sizeof(g_pair));
        if (pair_timed() || start_session()) {
            cp_fail(CP_R_LOCKDOWN_ERROR);   /* when neither noted its own reason: InvalidHostID once more */
            return -1;
        }
    } else if (r)
        return -1;
    return 0;
}

/* StartService for the carkit service: its port and whether it wants TLS */
static int start_carkit_service(unsigned* port, int* ssl)
{
    char value[256];
    if (lockdown_request(&g_session, "<key>Request</key>\n<string>StartService</string>\n<key>Service</key>\n"
                                     "<string>com.apple.carkit.service</string>\n") ||
        lockdown_error(value, sizeof(value)) || !plist_value(g_answer, "Port", value, sizeof(value))) {
        say("carkit: the service was not started (the reason above, or no Port in lockdown's answer)");
        cp_fail(CP_R_CARKIT_NO_SERVICE);
        return -1;
    }
    *port = (unsigned)atoi(value);
    *ssl = plist_value(g_answer, "EnableServiceSSL", value, sizeof(value)) && !strcmp(value, "true");
    say("carkit: port %u%s", *port, *ssl ? ", TLS" : "");
    return 0;
}

static int open_carkit(unsigned port, int ssl)
{
    if (ssl && !g_cert.raw.p) {   /* a session without TLS: the identity is still needed here */
        mbedtls_x509_crt_init(&g_cert);
        mbedtls_pk_init(&g_key);
        if (pair_identity(&g_cert, &g_key))
            return -1;
    }
    stream_free(&g_carkit);
    memset(&g_carkit, 0, sizeof(g_carkit));
    g_carkit.c = mux_tcp_open(1, port);
    if (!g_carkit.c || (ssl && stream_tls(&g_carkit, &g_cert, &g_key)))
        return -1;
    return 0;
}

int carkit_connect(struct usb* u, struct stream** out)
{
    unsigned port;
    int ssl;
    memset(&g_mux, 0, sizeof(g_mux));
    memset(g_tc, 0, sizeof(g_tc));
    g_mux.u = u;
    if (mux_version())
        return -1;
    g_mux.next_port = 1 + (unsigned)(time(0) % 1000) * 16;
    if (paired_session())
        return -1;
    cp_phase(PH_LOCKDOWN);
    if (start_carkit_service(&port, &ssl) || open_carkit(port, ssl))
        return -1;
    say("carkit: connected");
    cp_phase(PH_CARKIT);
    *out = &g_carkit;
    return 0;
}

void carkit_close(void)
{
    unsigned i;
    for (i = 0; i < 3; ++i)
        mux_tcp_close(&g_tc[i]);
    stream_free(&g_carkit);
    stream_free(&g_session);
    mbedtls_x509_crt_free(&g_cert);
    mbedtls_pk_free(&g_key);
    mbedtls_x509_crt_init(&g_cert);   /* empty again (raw.p 0): carkit_connect may run once more */
    mbedtls_pk_init(&g_key);
}
