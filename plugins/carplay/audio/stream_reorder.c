/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: puts wireless media packets back in order before they are decoded */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/audio/reorder.h"

static int seq_diff(unsigned a, unsigned b)
{
    return (int)(int16_t)((a - b) & 0xffffu);
}

static long long ro_earliest(const struct reorder_slot* ro)
{
    int i;
    long long best = 0;
    for (i = 0; i < REORDER_N; ++i)
        if (ro[i].have && (!best || ro[i].rx_ms < best))
            best = ro[i].rx_ms;
    return best;
}

static void ro_play(struct stream* s, short* dec, struct reorder* r, struct reorder_slot* sl)
{
    process_audio_packet(s, dec, sl->data, sl->len, sl->ts, sl->seq, sl->marker, r->last_pt);
    sl->have = 0;
    --r->count;
}

/* the packets in order from the next one on, up to the first gap */
static void ro_play_run(struct stream* s, short* dec, struct reorder* r)
{
    while (r->ro[r->next & (REORDER_N - 1)].have) {
        ro_play(s, dec, r, &r->ro[r->next & (REORDER_N - 1)]);
        r->next = (r->next + 1) & 0xffffu;
    }
}

/* stream sequence reset: drain buffered slots then re-sync */
static void ro_resync(struct stream* s, short* dec, struct reorder* r, unsigned seq)
{
    unsigned k;
    for (k = 0; k < REORDER_N && r->count; ++k) {
        struct reorder_slot* sl = &r->ro[(r->next + k) & (REORDER_N - 1)];
        if (sl->have)
            ro_play(s, dec, r, sl);
    }
    r->next = seq;
    r->gap_since = 0;
}

/* a packet too far ahead: what it pushes out of the window is played (or skipped) first */
static void ro_make_room(struct stream* s, short* dec, struct reorder* r, unsigned seq)
{
    const unsigned target = (seq - (REORDER_N - 1)) & 0xffffu;
    while (seq_diff(r->next, target) < 0) {
        struct reorder_slot* old = &r->ro[r->next & (REORDER_N - 1)];
        if (old->have)
            ro_play(s, dec, r, old);
        r->next = (r->next + 1) & 0xffffu;
    }
    r->gap_since = r->count ? ro_earliest(r->ro) : 0;
}

static void ro_store(struct reorder* r, const unsigned char* pcm, unsigned m, unsigned ts, unsigned seq, int marker,
                     long long now)
{
    struct reorder_slot* sl = &r->ro[seq & (REORDER_N - 1)];
    if (!sl->have) {
        sl->have = 1;
        sl->seq = (unsigned short)seq;
        sl->ts = ts;
        sl->marker = marker;
        sl->len = m;
        sl->rx_ms = now;
        memcpy(sl->data, pcm, m);
        ++r->count;
        if (seq == r->next && r->count > 1)
            ++r->reordered;
    }
    if (r->count && !r->ro[r->next & (REORDER_N - 1)].have && !r->gap_since)
        r->gap_since = now;
}

void ro_insert(struct stream* s, short* dec, struct reorder* r, const unsigned char* pcm, unsigned m,
               unsigned ts, unsigned seq, int marker, long long now)
{
    int diff;
    if (!r->have) {
        r->next = seq;
        r->have = 1;
    }
    diff = seq_diff(seq, r->next);
    if (diff < -500 || diff > 500) {
        ro_resync(s, dec, r, seq);
        diff = 0;
    }
    if (diff < 0) {
        ++r->late;   /* late duplicate / already played: never feed backwards into FAAD2 */
        return;
    }
    if (diff >= REORDER_N)
        ro_make_room(s, dec, r, seq);
    ro_store(r, pcm, m, ts, seq, marker, now);
}

/* what is in order goes out; a gap is skipped after REORDER_WAIT_MS, or after 40 ms while the queue runs low */
void ro_drain(struct stream* s, short* dec, struct reorder* r, long long now)
{
    unsigned q_cnt;
    int q_wait;
    ro_play_run(s, dec, r);
    if (!r->count) {
        r->gap_since = 0;
        return;
    }
    pthread_mutex_lock(&g_m);
    q_cnt = g_q[Q_MEDIA].count;
    q_wait = g_q[Q_MEDIA].waiting;
    pthread_mutex_unlock(&g_m);
    if (!r->gap_since)
        r->gap_since = ro_earliest(r->ro);
    if (now - r->gap_since >= REORDER_WAIT_MS ||
        (!q_wait && q_cnt < (unsigned)RATE / 8 && now - r->gap_since >= 40)) {
        while (r->count && !r->ro[r->next & (REORDER_N - 1)].have)
            r->next = (r->next + 1) & 0xffffu;
        ro_play_run(s, dec, r);
        r->gap_since = r->count ? ro_earliest(r->ro) : 0;
    }
}

