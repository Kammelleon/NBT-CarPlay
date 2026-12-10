/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the packet step of the stream thread and the reorder buffer for wireless media */

/* Copyright (C) 2026 Valentin Radu */
#ifndef PLUGINS_CARPLAY_AUDIO_REORDER_H
#define PLUGINS_CARPLAY_AUDIO_REORDER_H

#include "plugins/carplay/audio/engine.h"

#define REORDER_N 64

#define REORDER_MAX_PKT 2048

#define REORDER_WAIT_MS 200

struct reorder_slot {
    int have;
    unsigned short seq;
    unsigned ts;
    int marker;
    unsigned len;
    long long rx_ms;
    unsigned char data[REORDER_MAX_PKT];
};

/* the reorder buffer of one stream thread (ro is 0 when the stream is not reordered) */
struct reorder {
    struct reorder_slot* ro;
    int have;
    unsigned next, count, reordered, late, last_pt;
    long long gap_since;
};

void process_audio_packet(struct stream* s, short* dec, unsigned char* pcm, unsigned m, unsigned ts, unsigned seq,
                          int marker, unsigned payload_type);
void ro_insert(struct stream* s, short* dec, struct reorder* r, const unsigned char* pcm, unsigned m,
               unsigned ts, unsigned seq, int marker, long long now);
void ro_drain(struct stream* s, short* dec, struct reorder* r, long long now);

#endif
