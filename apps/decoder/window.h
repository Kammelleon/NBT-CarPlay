/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */

/* the window policy and the statistics */
#ifndef DECODER_WINDOW_H
#define DECODER_WINDOW_H

#include "core/contract/ram3_screen.h"

#define STATE_FILE RAM3_STATE

struct window_state {
    volatile int shown;   /* -1 not set yet */
    long long refresh_at, hide_from, last_picture, state_read, stopped_since;
    int running, stale_said;
};

/* statistics per interval, logged every 5 s, the display thread's part under g_box.lock: received, decoded, shown,
 * repeated and replaced pictures (see README.md, Statistics) */
struct decoder_stats {
    long long since;
    unsigned long received, decoded, errors, replaced, shown, hidden, repeated, present_errors;
    long long decode_us, decode_max, upload_us, upload_max;
    unsigned long total;
};

extern struct window_state g_win;
extern struct decoder_stats g_stat;
int camera_coming(long long now);
void window_policy(void);

#endif
