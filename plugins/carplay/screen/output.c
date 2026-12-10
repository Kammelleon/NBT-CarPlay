/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the screen stream: the video FIFO, pausing while hidden and the codec configuration. */

/* Copyright (C) 2026 Valentin Radu */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "plugins/carplay/carplay.h"
#include "core/contract/ram3_screen.h"
#include "plugins/carplay/screen/stream_state.h"

int fifo_write(const unsigned char* b, unsigned n)
{
    if (g_dump)
        fwrite(b, 1, n, g_dump);
    if (!g_opt.fifo || !g_opt.fifo[0])
        return 0;
    if (g_fifo < 0) {
        if (ms_now() < g_fifo_retry)
            return -1;
        /* not blocking while nobody reads (no nbt_decoder: frames dropped, tried again every second) */
        g_fifo = open(g_opt.fifo, O_WRONLY | O_NONBLOCK);
        if (g_fifo < 0) {
            if (!g_fifo_retry)
                say("screen: %s: %s (frames dropped until the decoder reads it)", g_opt.fifo, strerror(errno));
            g_fifo_retry = ms_now() + 1000;
            return -1;
        }
        fcntl(g_fifo, F_SETFL, fcntl(g_fifo, F_GETFL) & ~O_NONBLOCK);
        g_fifo_retry = 0;
        say("screen: writing into %s", g_opt.fifo);
        if (g_params_n && b != g_params) {   /* a decoder that comes late: parameters, and a key frame soon */
            const unsigned char* keep = g_params;
            if (write(g_fifo, keep, g_params_n) < 0) {
            }
            airplay_key_frame();
        }
    }
    while (n) {
        /* diagnostic: this write blocks without a limit while nbt_decoder does not read; a long one is said once it
         * is over (one that never returns shows as screen_close's "waiting" without its "ended") */
        const long long began = ms_now();
        const ssize_t w = write(g_fifo, b, n);
        if (ms_now() - began >= 1000)
            say("screen: the write into the decoder's FIFO took %lld ms (%u bytes)", ms_now() - began, n);
        if (w < 0) {
            if (errno == EINTR)
                continue;
            say("screen: FIFO: %s (the decoder went away)", strerror(errno));
            close(g_fifo);
            g_fifo = -1;
            g_fifo_retry = ms_now() + 1000;
            return -1;
        }
        b += w;
        n -= (unsigned)w;
    }
    return 0;
}

/* with pause_hidden: 1 while the page has not been on screen for 0.5 s; back on screen, g_wait_key until a key frame */
int screen_paused(void)
{
    const long long now = ms_now();
    if (!g_opt.pause_hidden || now - g_hidden_check < 200)
        return g_paused;
    g_hidden_check = now;
    if (access(RAM3_HIDDEN, F_OK) == 0) {
        if (!g_hidden_since)
            g_hidden_since = now;
        if (!g_paused && now - g_hidden_since >= 500) {
            g_paused = 1;
            g_wait_key = 0;
            say("screen: page not on screen: frames not decoded");
        }
    } else {
        g_hidden_since = 0;
        if (g_paused) {
            g_paused = 0;
            g_wait_key = 1;
            g_key_asked = now;
            airplay_key_frame();
            say("screen: page on screen: key frame asked for");
        }
    }
    return g_paused;
}

/* the avcC record in a configuration body: its SPS and PPS as Annex B */
void config(const unsigned char* b, unsigned n)
{
    unsigned i, at, count, k, out = 0;
    const unsigned char* c = 0;
    unsigned cn = 0;
    for (i = 0; i + 4 <= n; ++i)
        if (!memcmp(b + i, "avcC", 4)) {
            c = b + i + 4;
            cn = n - i - 4;
            break;
        }
    if (!c) {   /* the record itself */
        c = b;
        cn = n;
    }
    if (cn < 7 || c[0] != 1) {
        say("screen: configuration without an avcC record (%u bytes); HEVC is not offered", n);
        hexdump("configuration", b, n < 64 ? n : 64);
        return;
    }
    g_nal_len = (c[4] & 3) + 1u;
    at = 5;
    for (k = 0; k < 2 && at < cn; ++k) {   /* SPS list, then PPS list */
        count = k == 0 ? c[at] & 0x1f : c[at];
        ++at;
        for (i = 0; i < count && at + 2 <= cn; ++i) {
            const unsigned len = get16(c + at);
            at += 2;
            if (at + len > cn || out + 4 + len > sizeof(g_params))
                break;
            memcpy(g_params + out, "\0\0\0\1", 4);
            memcpy(g_params + out + 4, c + at, len);
            out += 4 + len;
            at += len;
        }
    }
    g_params_n = out;
    say("screen: H.264 profile %u level %u, %u-byte NAL lengths, %u bytes of SPS/PPS", c[1], c[3], g_nal_len, out);
    fifo_write(g_params, g_params_n);
}
