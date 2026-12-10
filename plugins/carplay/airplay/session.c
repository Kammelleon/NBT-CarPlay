/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the AirPlay receiver, the control connection's session and the listener. */

/* Copyright (C) 2026 Valentin Radu */
#include <stdlib.h>
#include <mbedtls/platform_util.h>
#include <string.h>
#include "plugins/carplay/airplay/session.h"
#include "core/contract/ram3_audio.h"

static void session_end(struct session* s)
{
    int current;
    s->closing = 1;
    pthread_mutex_lock(&airplay_mutex);
    if (g_open > 0)
        --g_open;
    current = g_cur == s;
    if (current)
        g_cur = 0;
    pthread_mutex_unlock(&airplay_mutex);
    if (current) {   /* only the session they belong to ends them (see g_cur) */
        mic_stop();
        screen_close();
        audio_stream_close(-1);
    }
    if (s->tunnel)
        tunnel_close();
    if (s->ev_thread_on)
        pthread_join(s->ev_thread, 0);
    net_close(s->ev_listen);
    if (s->ntp_on) {
        pthread_join(s->ntp_rx, 0);
        if (s->ntp_on == 2)
            pthread_join(s->ntp_tx, 0);
    }
    net_close(s->ntp_s);
    net_close(s->keepalive_s);
    net_close(s->s);
    flag_clear(RAM3_VOICE);
}

/* answers and removes the whole requests in plain; 0: no whole one left, negative: an unreadable one,
 * positive: an answer not sent, its request still in plain */
static int serve_requests(struct session* s, unsigned char* plain, unsigned* pn)
{
    struct request q;
    int used;
    while ((used = parse_request(plain, *pn, &q)) > 0) {
        struct response a;
        memset(&a, 0, sizeof(a));
        if (!strstr(q.path, "/feedback"))
            say("airplay: <- %s %s (%u bytes)", q.method, q.path, q.body_n);
        handle(s, &q, &a);
        if (send_answer(s, &q, &a))
            break;
        if (s->mic_pending) {   /* after the SETUP answer, as xcertplay */
            s->mic_pending = 0;
            mic_start(&s->mic_to, s->mic_key, s->mic_codec, s->mic_rate, s->mic_channels, MIC_PAYLOAD_TYPE,
                      s->mic_frames, s->mic_call);
        }
        memmove(plain, plain + used, *pn - (unsigned)used);
        *pn -= (unsigned)used;
    }
    return used;
}

static void* session_thread(void* arg)
{
    struct session* s = (struct session*)arg;
    unsigned char* raw = s->raw;
    unsigned char* plain = s->plain;
    unsigned rn = 0, pn = 0;
    char peer[80];
    say("airplay: connection from %s", net_text(&s->peer, peer, sizeof(peer)));
    cp_phase(PH_AIRPLAY);
    pthread_mutex_lock(&airplay_mutex);
    ++g_sessions;   /* g_cur: at pair-verify */
    ++g_open;
    pthread_mutex_unlock(&airplay_mutex);
    while (!g_stop) {
        const int r = net_recv(s->s, s->encrypted ? raw + rn : plain + pn,
                               (int)(s->encrypted ? sizeof(s->raw) - rn : sizeof(s->plain) - pn), 1000);
        if (r == -2)
            continue;
        if (r <= 0) {
            say("airplay: the iPhone closed the connection");
            break;
        }
        if (s->encrypted) {
            rn += (unsigned)r;
            if (open_frames(&s->c, raw, &rn, plain, &pn, sizeof(s->plain))) {
                say("airplay: control frame not authentic");
                break;
            }
        } else
            pn += (unsigned)r;
        if (serve_requests(s, plain, &pn) < 0) {
            say("airplay: unreadable request");
            break;
        }
    }
    session_end(s);
    /* the secrets (SRP, K, the shared secret, the control / event / microphone keys) are wiped before the memory goes
     * back; the buffers after them are not */
    mbedtls_platform_zeroize(s, offsetof(struct session, raw));
    free(s);
    say("airplay: session over");
    return 0;
}

static int g_listen = -1;

static void* listen_thread(void* arg)
{
    (void)arg;
    while (!g_stop) {
        struct net_addr peer;
        const int c = net_accept(g_listen, &peer, 1000);
        struct session* s;
        pthread_t t;
        if (c == -2)
            continue;
        if (c < 0) {
            sleep_ms(200);
            continue;
        }
        cp_reached(STOP_NET);   /* the network works: the iPhone reached us */
        if (g_opt.wireless)   /* wired: 0.1 s before the next stage (carplay.h) */
            cp_step(STEP_NETWORK, "CarPlay: iPhone connected");
        s = (struct session*)calloc(1, sizeof(*s));
        if (!s) {
            net_close(c);
            continue;
        }
        s->s = c;
        s->peer = peer;
        s->ev_listen = s->ev_s = s->ntp_s = s->keepalive_s = -1;
        if (pthread_create(&t, 0, session_thread, s)) {
            net_close(c);
            free(s);
            continue;
        }
        pthread_detach(t);
    }
    return 0;
}

int airplay_start(unsigned short port)
{
    pthread_t t;
    unsigned short bound = 0;
    g_listen = net_tcp_listen(port, &bound);
    if (g_listen < 0) {
        say("airplay: port %u not available", port);
        return -1;
    }
    if (pthread_create(&t, 0, listen_thread, 0))
        return -1;
    pthread_detach(t);
    say("airplay: listening on port %u", bound);
    return 0;
}
