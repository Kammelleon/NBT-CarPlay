/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the sample queues between the audio streams and the outputs */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/audio/engine.h"

struct queue g_q[Q_N];

pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;

int g_media_cut;

double g_m_fade, g_m_last_l, g_m_last_r, g_m_tail_l, g_m_tail_r;

void q_init(struct queue* q, const char* name, unsigned cap, unsigned reserve)
{
    q->name = name;
    q->buf = (short*)calloc(cap * 2, sizeof(short));
    q->cap = q->buf ? cap : 0;
    q->reserve = reserve;
    q->start_reserve = 0;
    q->max_q = 0;
    q->cut_to = 0;
    q->waiting = 1;
}

void q_push(struct queue* q, int l, int r)
{
    if (!q->cap)
        return;
    if (q->count == q->cap) {   /* full: the oldest goes */
        q->rd = (q->rd + 1) % q->cap;
        --q->count;
        ++q->dropped;
    }
    {
        const unsigned w = (q->rd + q->count) % q->cap;
        q->buf[2 * w] = (short)l;
        q->buf[2 * w + 1] = (short)r;
    }
    ++q->count;
    ++q->in;
}

void q_trim(struct queue* q)
{
    if (q->max_q && q->count > q->max_q) {
        const unsigned drop = q->count - q->cut_to;
        q->rd = (q->rd + drop) % q->cap;
        q->count -= drop;
        q->dropped += drop;
        g_media_cut = 1;
    }
}

int q_take(struct queue* q, int* l, int* r)
{
    if (q->waiting) {
        const unsigned need = q->start_reserve ? q->start_reserve : q->reserve;
        if (q->count < need)
            return 0;
        q->waiting = 0;
        q->start_reserve = 0;
    }
    if (!q->count) {
        q->waiting = 1;
        ++q->dry;
        return 0;
    }
    *l = q->buf[2 * q->rd];
    *r = q->buf[2 * q->rd + 1];
    q->rd = (q->rd + 1) % q->cap;
    --q->count;
    ++q->out;
    return 1;
}
