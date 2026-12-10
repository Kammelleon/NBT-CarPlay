/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: a frame of length-prefixed NAL units (avcC) to Annex B (start codes), for screen/screen.c. */
#ifndef NBT_CARPLAY_CP_ANNEXB_H
#define NBT_CARPLAY_CP_ANNEXB_H

#include <string.h>

/* in: n bytes of NAL units, each after its length of nal_len bytes (1 to 4, big endian). out: room for cap bytes.
 * Returns the bytes written; *key = 1 when a NAL unit of type 5 (a key frame's slice) is among them. */
static unsigned annexb_convert(const unsigned char* in, unsigned n, unsigned nal_len, unsigned char* out, unsigned cap,
                               int* key)
{
    unsigned at = 0, o = 0;
    *key = 0;
    while (nal_len && nal_len <= n - at) {
        unsigned len = 0, i;
        for (i = 0; i < nal_len; ++i)
            len = len << 8 | in[at + i];
        at += nal_len;
        if (!len || len > n - at)   /* at <= n here: no sum that could wrap */
            break;
        if (cap - o < 4 || len > cap - o - 4)   /* o <= cap here */
            break;
        if ((in[at] & 0x1f) == 5)
            *key = 1;
        memcpy(out + o, "\0\0\0\1", 4);
        memcpy(out + o + 4, in + at, len);
        o += 4 + len;
        at += len;
    }
    return o;
}

#endif
