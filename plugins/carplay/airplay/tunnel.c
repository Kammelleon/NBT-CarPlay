/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the AirPlay receiver, the iAP2 tunnel over the data stream. */

/* Copyright (C) 2026 Valentin Radu */
#include <stdio.h>
#include <string.h>
#include "plugins/carplay/util/util.h"
#include "plugins/carplay/airplay/session.h"

static struct {
    pthread_mutex_t m;
    pthread_cond_t c;
    int listen_s, s, on, ended;
    struct cipher k;
    unsigned char raw[1 << 16], plain[1 << 17], q[1 << 17];
    unsigned rawn, plainn, qn;
    pthread_t t;
    int c_made;   /* c is made (on CLOCK_MONOTONIC) by the first tunnel_open, before anything waits on it */
} g_tun = {.m = PTHREAD_MUTEX_INITIALIZER, .listen_s = -1, .s = -1};

static int tunnel_write(void* ctx, const unsigned char* b, unsigned n)
{
    struct bp *c = bp_dict(), *p;
    (void)ctx;
    bp_set(c, "type", bp_str("iAPSendMessage"));
    p = bp_set(c, "params", bp_dict());
    bp_set(p, "data", bp_data(b, n));
    return event_send(c) ? -1 : 0;
}

static int tunnel_read(void* ctx, unsigned char* b, unsigned n, unsigned ms)
{
    struct timespec t;
    int r;
    (void)ctx;
    deadline_mono(&t, ms);   /* g_tun.c waits on CLOCK_MONOTONIC (tunnel_open) */
    pthread_mutex_lock(&g_tun.m);
    while (!g_tun.qn && !g_tun.ended && !g_stop)
        if (pthread_cond_timedwait(&g_tun.c, &g_tun.m, &t))
            break;
    if (g_tun.qn) {
        r = (int)(g_tun.qn < n ? g_tun.qn : n);
        memcpy(b, g_tun.q, (unsigned)r);
        memmove(g_tun.q, g_tun.q + r, g_tun.qn - (unsigned)r);
        g_tun.qn -= (unsigned)r;
    } else
        r = g_tun.ended ? -1 : 0;
    pthread_mutex_unlock(&g_tun.m);
    return r;
}

static const struct iap2_io TUNNEL_IO = {tunnel_write, tunnel_read, 0};

static void* tunnel_link(void* arg)
{
    (void)arg;
    say("airplay: iAP2 over the tunnel starts");
    iap2_run(&TUNNEL_IO, g_wireless, IAP2_TUNNEL);
    return 0;
}

/* the packages' "comm" bodies into the queue for tunnel_read; -1 = broken */
static int tunnel_packages(void)
{
    unsigned at = 0;
    while (g_tun.plainn - at >= 32) {
        const unsigned size = get32(g_tun.plain + at);
        if (size < 32 || size > sizeof(g_tun.plain))
            return -1;
        if (g_tun.plainn - at < size)
            break;
        if (get32(g_tun.plain + at + 16) == 0x636f6d6du) {   /* "comm" */
            pthread_mutex_lock(&g_tun.m);
            if (g_tun.qn + size - 32 <= sizeof(g_tun.q)) {
                memcpy(g_tun.q + g_tun.qn, g_tun.plain + at + 32, size - 32);
                g_tun.qn += size - 32;
            } else
                say("airplay: iAP2 tunnel: queue full, %u bytes dropped", size - 32);
            pthread_cond_signal(&g_tun.c);
            pthread_mutex_unlock(&g_tun.m);
        }
        at += size;
    }
    memmove(g_tun.plain, g_tun.plain + at, g_tun.plainn - at);
    g_tun.plainn -= at;
    return 0;
}

static void* tunnel_thread(void* arg)
{
    struct net_addr peer;
    pthread_t link;
    int c = -1, link_on = 0;
    long long until = ms_now() + 30000;
    (void)arg;
    while (!g_tun.ended && !g_stop && ms_now() < until) {
        c = net_accept(g_tun.listen_s, &peer, 1000);
        if (c >= 0 || c == -1)
            break;
    }
    if (c < 0) {
        say("airplay: the iPhone did not connect to the iAP2 tunnel");
        goto out;
    }
    g_tun.s = c;
    say("airplay: iAP2 tunnel connected");
    link_on = !pthread_create(&link, 0, tunnel_link, 0);
    while (!g_tun.ended && !g_stop) {
        const int r = net_recv(c, g_tun.raw + g_tun.rawn, (int)(sizeof(g_tun.raw) - g_tun.rawn), 1000);
        if (r == -2)
            continue;
        if (r <= 0) {
            say("airplay: the iPhone closed the iAP2 tunnel");
            break;
        }
        g_tun.rawn += (unsigned)r;
        if (open_frames(&g_tun.k, g_tun.raw, &g_tun.rawn, g_tun.plain, &g_tun.plainn, sizeof(g_tun.plain)) ||
            tunnel_packages()) {
            say("airplay: iAP2 tunnel: unreadable data");
            break;
        }
    }
out:
    pthread_mutex_lock(&g_tun.m);
    g_tun.ended = 1;
    pthread_cond_broadcast(&g_tun.c);
    pthread_mutex_unlock(&g_tun.m);
    if (link_on)
        pthread_join(link, 0);
    return 0;
}

void tunnel_close(void)
{
    if (!g_tun.on)
        return;
    pthread_mutex_lock(&g_tun.m);
    g_tun.ended = 1;
    pthread_cond_broadcast(&g_tun.c);
    pthread_mutex_unlock(&g_tun.m);
    pthread_join(g_tun.t, 0);
    net_close(g_tun.s);
    net_close(g_tun.listen_s);
    g_tun.s = g_tun.listen_s = -1;
    g_tun.on = 0;
}

/* SETUP of stream 130: a port for the iPhone and the thread that reads it; 0 = the port in *port */
int tunnel_open(const struct session* s, unsigned long long seed, unsigned short* port)
{
    char salt[64];
    tunnel_close();
    if (!g_tun.c_made) {
        cond_init_mono(&g_tun.c);
        g_tun.c_made = 1;
    }
    g_tun.listen_s = net_tcp_listen(0, port);
    if (g_tun.listen_s < 0)
        return -1;
    memset(&g_tun.k, 0, sizeof(g_tun.k));
    snprintf(salt, sizeof(salt), "DataStream-Salt%llu", seed);
    hkdf512(s->shared, 32, salt, "DataStream-Output-Encryption-Key", g_tun.k.key_read, 32);
    g_tun.rawn = g_tun.plainn = g_tun.qn = 0;
    g_tun.ended = 0;
    g_tun.s = -1;
    if (pthread_create(&g_tun.t, 0, tunnel_thread, 0)) {
        net_close(g_tun.listen_s);
        g_tun.listen_s = -1;
        return -1;
    }
    g_tun.on = 1;
    return 0;
}
