/* SPDX-License-Identifier: GPL-3.0-only
 * libnbt_a2i_shim.so: the A2I client functions natp calls, and the feeder thread */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/calls/a2i/shim.h"

int A2I_Client_GetBuffer(void* h, void** b, size_t* n)
{
    struct out* o;
    int r;
    pthread_mutex_lock(&g_m);
    if ((o = find(h))) {
        flush_pending(o);
        note("GetBuffer", ++o->buffers);
        o->natp_ms = now_ms();
    }
    pthread_mutex_unlock(&g_m);
    r = r_buffer ? r_buffer(h, b, n) : -1;
    if (h && h == g_mic_h && !r && b && *b && n && *n) {
        pthread_mutex_lock(&g_m);
        mic_copy(*b, *n);   /* as captured */
        ref_put(*b, *n);
        pthread_mutex_unlock(&g_m);
    }
    if (o && !r && b && *b && n && *n) {
        pthread_mutex_lock(&g_m);
        if (o->h == h) {
            o->pending = *b;
            o->pending_size = *n;
        }
        pthread_mutex_unlock(&g_m);
    }
    return r;
}

int A2I_Client_GetNotification(void* h)
{
    struct out* o;
    pthread_mutex_lock(&g_m);
    if ((o = find(h))) {
        flush_pending(o);
        note("GetNotification", ++o->notifications);
        o->natp_ms = now_ms();
    }
    pthread_mutex_unlock(&g_m);
    return r_notification ? r_notification(h) : -1;
}

int A2I_Client_Start(void* h)
{
    struct out* o;
    pthread_mutex_lock(&g_m);
    if ((o = find(h))) {
        flush_pending(o);
        note("Start", ++o->starts);
        o->natp_ms = now_ms();
    }
    pthread_mutex_unlock(&g_m);
    return r_start ? r_start(h) : -1;
}

int A2I_Client_Stop(void* h)
{
    struct out* o;
    pthread_mutex_lock(&g_m);
    if ((o = find(h))) {
        o->pending = 0;
        note("Stop", ++o->stops);
        o->natp_ms = now_ms();
    }
    pthread_mutex_unlock(&g_m);
    return r_stop ? r_stop(h) : -1;
}

/* natp writes again (or the call's sound is not fresh): our feeding ends, with a Stop if we started it */
static void feed_stop(struct out* o, void* h)
{
    int r;
    o->feeding = 0;
    lg("%s: feeding off (%llu buffers fed)", g_target, o->fed);
    if (o->we_started && r_stop && !o->closing) {
        o->busy = 1;
        pthread_mutex_unlock(&g_m);
        r = r_stop(h);
        pthread_mutex_lock(&g_m);
        o->busy = 0;
        pthread_cond_broadcast(&g_c);
        lg("%s: Stop -> %d", g_target, r);
    }
    o->we_started = 0;
}

/* the buffer r_buffer gave (r its result): filled, written, Start after the second; g_m held on entry and on return */
static int feed_buffer(struct out* o, void* h, int r, void* b, size_t n)
{
    int wrote = 0;
    if (!r && b && n) {
        inject(o, b, n, 0);
        pthread_mutex_unlock(&g_m);
        r = r_write(h, b, n, 0);
        pthread_mutex_lock(&g_m);
        if (r) {
            lg("%s: Out_Write -> %d", g_target, r);
        } else {
            wrote = 1;
            ++o->fed;
            if (++o->primed == 2 && !o->we_started) {
                pthread_mutex_unlock(&g_m);
                r = r_start(h);
                pthread_mutex_lock(&g_m);
                o->we_started = 1;
                lg("%s: Start -> %d", g_target, r);
            }
        }
    } else if (r && r != 0x14 && o->fed < 3) {
        lg("%s: GetBuffer -> %d", g_target, r);
    }
    return wrote;
}

static int feed(struct out* o)
{
    const long long now = now_ms();
    void* h = o->h;
    int wrote = 0;
    const int want = !o->closing && fresh(o, now) && now - o->natp_ms > 500;
    if (!want) {
        if (o->feeding)
            feed_stop(o, h);
        return 0;
    }
    if (!o->feeding) {
        o->feeding = 1;
        o->primed = 0;
        lg("%s: natp writes nothing: feeding the CarPlay call's sound with its handle", g_target);
    }
    o->busy = 1;
    pthread_mutex_unlock(&g_m);
    if (o->primed >= 2 && r_notification(h) != 0) {
        pthread_mutex_lock(&g_m);
    } else {
        void* b = 0;
        size_t n = 0;
        const int r = r_buffer(h, &b, &n);
        pthread_mutex_lock(&g_m);
        wrote = feed_buffer(o, h, r, b, n);
    }
    o->busy = 0;
    pthread_cond_broadcast(&g_c);
    return wrote;
}

static void* feeder(void* arg)
{
    (void)arg;
    for (;;) {
        int i, wrote = 0;
        pthread_mutex_lock(&g_m);
        for (i = 0; i < 8; ++i)
            if (g_out[i].h && r_buffer && r_write && r_notification && r_start)
                wrote |= feed(&g_out[i]);
        pthread_mutex_unlock(&g_m);
        if (!wrote)
            usleep(1000);
    }
    return 0;
}

int A2I_Client_Open(void** h, const struct a2i_config* c)
{
    int r;
    if (!r_open)
        return -1;
    r = r_open(h, c);
    if (!c)
        return r;
    lg("open %s: direction %u, %u Hz, %u channel(s), %u bytes per sample, %u x %u bytes, cookie 0x%08x -> %d (%p)",
       c->endpoint ? c->endpoint : "(none)", c->direction, c->rate, c->channels, c->bytes_per_sample, c->buffers,
       c->buffer_bytes, c->cookie, r, h ? *h : 0);
    if (!r && h && *h && c->endpoint && c->direction == 1 && strstr(c->endpoint, "output_multich_0")) {
        pthread_mutex_lock(&g_m);
        g_mic_h = *h;
        g_mic_ch = c->channels;
        g_mic_rate = c->rate;
        g_mic_bps = c->bytes_per_sample;
        g_mic_buffers = 0;
        g_ref.writable = -1;
        g_ref.on = 0;
        pthread_mutex_unlock(&g_m);
    }
    if (!r && h && *h && c->endpoint && strstr(c->endpoint, g_target)) {
        int i;
        pthread_mutex_lock(&g_m);
        for (i = 0; i < 8; ++i)
            if (!g_out[i].h) {
                memset(&g_out[i], 0, sizeof(g_out[i]));
                g_out[i].h = *h;
                g_out[i].rate = c->rate;
                g_out[i].channels = c->channels;
                g_out[i].bps = c->bytes_per_sample;
                g_out[i].natp_ms = now_ms();
                break;
            }
        if (!g_feeder) {
            pthread_t t;
            g_feeder = !pthread_create(&t, 0, feeder, 0);
            if (g_feeder)
                pthread_detach(t);
            lg("feeder thread %s", g_feeder ? "started" : "NOT started");
        }
        pthread_mutex_unlock(&g_m);
    }
    return r;
}

int A2I_Client_Close(void** h)
{
    if (h && *h) {
        int i;
        pthread_mutex_lock(&g_m);
        if (*h == g_mic_h) {
            lg("microphone: natp closed it after %llu buffers", g_mic_buffers);
            g_mic_h = 0;
        }
        for (i = 0; i < 8; ++i)
            if (g_out[i].h == *h) {
                g_out[i].closing = 1;
                while (g_out[i].busy)   /* the feeder is inside a call with this handle */
                    pthread_cond_wait(&g_c, &g_m);
                lg("close %s: %llu buffers handed over, %llu frames injected, %llu fed by us", g_target,
                   g_out[i].writes, g_out[i].injected, g_out[i].fed);
                g_out[i].pending = 0;
                g_out[i].h = 0;
                g_out[i].closing = 0;
            }
        pthread_mutex_unlock(&g_m);
    }
    return r_close ? r_close(h) : -1;
}

int A2I_Client_Out_Write(void* h, const void* b, size_t n, uint32_t flags)
{
    struct out* o;
    if (h && b && n) {
        pthread_mutex_lock(&g_m);
        if ((o = find(h))) {
            o->natp_ms = now_ms();
            if (o->pending == b)
                o->pending = 0;
            inject(o, (void*)b, n, 1);
        }
        pthread_mutex_unlock(&g_m);
    }
    return r_write ? r_write(h, b, n, flags) : -1;
}
