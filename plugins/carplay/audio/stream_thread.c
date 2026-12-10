/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the stream thread, receives and opens the audio packets of a stream */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/audio/reorder.h"

/* one received datagram of n bytes in p: opened into pcm, then played or put in order */
static void stream_receive(struct stream* s, short* dec, struct reorder* r, const unsigned char* p, int n,
                           unsigned char* pcm, unsigned char* nonce, long long now)
{
    unsigned m = (unsigned)n - 12 - 8;
    unsigned ts, seq, pt;
    int marker;
    memset(nonce, 0, 4);
    memcpy(nonce + 4, p + n - 8, 8);
    if (aead_open(s->key, nonce, p + 4, 8, p + 12, m, pcm)) {
        if (!s->bad++)
            say("audio %d: packet not authentic", s->type);
        return;
    }
    ts = get32(p + 4);
    seq = get16(p + 2);
    marker = p[1] & 0x80;
    pt = p[1] & 0x7fu;
    m -= 16;
    ++s->packets;
    r->last_pt = pt;
    if (!r->ro || m > REORDER_MAX_PKT)
        process_audio_packet(s, dec, pcm, m, ts, seq, marker, pt);
    else
        ro_insert(s, dec, r, pcm, m, ts, seq, marker, now);
}

void* stream_thread(void* arg)
{
    struct stream* s = (struct stream*)arg;
    unsigned char p[4096], pcm[4096], nonce[12];
    static short decoded[3][5760 * 2];   /* per stream type: up to 120 ms at 48 kHz, stereo */
    short* dec = decoded[s->type - 100];
    struct net_addr from;
    long long last_log = ms_now();
    struct reorder r;
    r.ro = 0;
    r.have = 0;
    r.next = r.count = r.reordered = r.late = r.last_pt = 0;
    r.gap_since = 0;
    if (g_opt.wireless && s->queue == Q_MEDIA)
        r.ro = (struct reorder_slot*)calloc(REORDER_N, sizeof(*r.ro));
    raise_priority_to(18);   /* above normal apps / video bursts, below the 21 SCHED_RR A2I writers */
    while (!s->closing && !g_stop) {
        const int n = net_recvfrom(s->data, p, sizeof(p), r.ro && r.count ? 20 : 500, &from);
        const long long now = ms_now();
        if (n >= 12 + 16 + 8)
            stream_receive(s, dec, &r, p, n, pcm, nonce, now);
        else if (n < 0 && n != -2)
            break;
        if (r.ro && r.count)
            ro_drain(s, dec, &r, now);
        if (now - last_log > 30000) {
            last_log = now;
            if (r.ro)
                say("audio %d: %llu packets, %llu not authentic, %u reordered, %u late", s->type, s->packets, s->bad,
                    r.reordered, r.late);
            else
                say("audio %d: %llu packets, %llu not authentic", s->type, s->packets, s->bad);
        }
    }
    free(r.ro);
    return 0;
}
