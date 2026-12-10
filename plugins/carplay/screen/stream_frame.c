/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: one screen frame of the stream: decrypted, converted and written to the decoder FIFO. */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/screen/annexb.h"
#include "plugins/carplay/airplay/crypto/crypto.h"
#include "plugins/carplay/screen/stream_state.h"
#include "plugins/carplay/screen/stream_frame.h"

static void first_frame(struct stream_state* st, unsigned on, int key)
{
    st->first = ms_now();
    say("screen: first frame (%u bytes, %s)", on, key ? "key frame" : "not a key frame");
    cp_phase(PH_VIDEO);
    cp_step(STEP_READY, "ready");
}

static void stream_rate(struct stream_state* st)
{
    if (ms_now() - st->last >= 10000) {
        say("screen: %llu frames (%.1f/s), %.1f Mbit/s", g_frames,
            (double)(g_frames - st->last_frames) * 1000.0 / (double)(ms_now() - st->last),
            (double)st->bytes * 8 / 1000.0 / (double)(ms_now() - st->last));
        st->last = ms_now();
        st->last_frames = g_frames;
        st->bytes = 0;
    }
}

enum frame_step stream_frame(const unsigned char* head, unsigned head_n, unsigned size,
                             const struct frame_buffers* fb, struct stream_state* st)
{
    static const unsigned char aud[6] = {0, 0, 0, 1, 0x09, 0xf0};
    unsigned char nonce[12];
    const unsigned char* frame = fb->body;
    unsigned fn = size, on;
    int key;
    if (size >= 16) {
        nonce_counter(nonce, st->nonce_counter++);
        if (aead_open(g_key, nonce, head, head_n, fb->body, size, fb->plain)) {
            say("screen: frame %llu not authentic: stopping", st->nonce_counter - 1);
            return FRAME_STOP;
        }
        frame = fb->plain;
        fn = size - 16;
    }
    on = annexb_convert(frame, fn, g_nal_len, fb->out, fb->cap * 2, &key);
    if (g_wait_key && !key)
        return FRAME_SKIP;
    if (g_wait_key) {
        g_wait_key = 0;
        say("screen: key frame: decoding again");
    }
    if (key && g_params_n)
        fifo_write(g_params, g_params_n);
    if (on)
        fifo_write(fb->out, on);
    fifo_write(aud, sizeof(aud));
    ++g_frames;
    ++g_frames_run;
    st->bytes += on;
    if (!st->first)
        first_frame(st, on, key);
    stream_rate(st);
    return FRAME_ON;
}
