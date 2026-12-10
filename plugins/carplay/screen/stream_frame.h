/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: one screen frame of the stream: decrypted, converted and written to the decoder FIFO. */

/* Copyright (C) 2026 Valentin Radu */
#ifndef NBT_CARPLAY_SCREEN_STREAM_FRAME_H
#define NBT_CARPLAY_SCREEN_STREAM_FRAME_H

struct frame_buffers {
    unsigned char *body, *plain, *out;   /* out has cap * 2 bytes */
    unsigned cap;
};

struct stream_stats {
    unsigned long long counter, bytes, last_frames;
    long long last, first, last_frame, asked;
    int heartbeats;
};

enum frame_step { FRAME_ON, FRAME_SKIP, FRAME_STOP };

enum frame_step stream_frame(const unsigned char* head, unsigned head_n, unsigned size,
                             const struct frame_buffers* fb, struct stream_stats* st);
void stream_rate(struct stream_stats* st);

#endif
