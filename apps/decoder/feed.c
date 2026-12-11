/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */

/* the FIFO cut into NAL units and access units */
#include <stdint.h>
#include <string.h>
#include <libavcodec/avcodec.h>
#include "apps/decoder/base.h"
#include "apps/decoder/decode.h"
#include "apps/decoder/nbt_boot_picture.h"

uint8_t g_input[INPUT_SIZE];
static uint8_t g_au[AU_SIZE + AV_INPUT_BUFFER_PADDING_SIZE];
static size_t g_au_len;
static int g_au_slices;

/* no access unit begun: a new writer starts from nothing */
void feed_reset(void)
{
    g_au_len = 0;
    g_au_slices = 0;
}

/* a NAL unit with its start code; a new access unit starts with AUD, SPS, PPS, SEI or types 14-18 after a slice, or
 * with a slice whose first_mb_in_slice is 0 (its first bit is 1) */
static void nal_unit(const uint8_t* nal, size_t len)
{
    const size_t head = nal[2] == 1 ? 3 : 4;
    if (len <= head)
        return;
    const int type = nal[head] & 0x1f;
    if (type == 12)
        return;   /* filler */
    const int slice = type == 1 || type == 5;
    if (g_au_slices && ((type >= 6 && type <= 9) || (type >= 14 && type <= 18) ||
                        (slice && len > head + 1 && (nal[head + 1] & 0x80)))) {
        decode_access_unit(g_au, g_au_len);
        g_au_len = 0;
        g_au_slices = 0;
    }
    if (g_au_len + len > AU_SIZE) {
        decoder_say("input: access unit larger than %d bytes, dropped", AU_SIZE);
        g_au_len = 0;
        g_au_slices = 0;
        return;
    }
    memcpy(g_au + g_au_len, nal, len);
    g_au_len += len;
    g_au_slices += slice;
}

/* the start codes from scan on: each NAL unit before one to nal_unit; returns where the last one starts */
long feed_scan(size_t fill, size_t scan, long start)
{
    for (size_t i = scan; i + 3 <= fill; ++i) {
        if (g_input[i + 2] > 1) {
            i += 2;   /* no start code can end before i + 3 */
            continue;
        }
        if (g_input[i] || g_input[i + 1] || g_input[i + 2] != 1)
            continue;
        const size_t at = i && !g_input[i - 1] ? i - 1 : i;
        if (start >= 0 && at > (size_t)start)
            nal_unit(g_input + start, at - (size_t)start);
        start = (long)at;
        /* an access unit delimiter ends the picture before it: decode now, not when the next frame comes (the
         * writer puts one after each frame) */
        const size_t h = g_input[at + 2] == 1 ? at + 3 : at + 4;
        if (h < fill && (g_input[h] & 0x1f) == 9 && g_au_slices) {
            decode_access_unit(g_au, g_au_len);
            g_au_len = 0;
            g_au_slices = 0;
        }
        i += 2;
    }
    return start;
}

/* the writer closed: the last NAL unit and access unit decoded */
void feed_end(size_t fill, long start)
{
    if (start >= 0)
        nal_unit(g_input + start, fill - (size_t)start);
    if (g_au_slices)
        decode_access_unit(g_au, g_au_len);
}

void feed_boot_picture(void)
{
    memcpy(g_au, g_boot_picture, sizeof(g_boot_picture));
    decode_access_unit(g_au, sizeof(g_boot_picture));
}
