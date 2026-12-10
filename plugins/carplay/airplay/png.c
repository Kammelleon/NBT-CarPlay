/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the AirPlay receiver, the PNG encoder for the car's icon. */

/* Copyright (C) 2026 Valentin Radu */
#include <stdlib.h>
#include <string.h>
#include "plugins/carplay/airplay/session.h"

static unsigned png_crc(const unsigned char* p, unsigned n, unsigned c)
{
    static unsigned t[256];
    static int made;
    unsigned i, k;
    if (!made) {
        for (i = 0; i < 256; ++i) {
            unsigned v = i;
            for (k = 0; k < 8; ++k)
                v = v & 1 ? 0xedb88320u ^ (v >> 1) : v >> 1;
            t[i] = v;
        }
        made = 1;
    }
    for (i = 0; i < n; ++i)
        c = t[(c ^ p[i]) & 0xff] ^ (c >> 8);
    return c;
}

static unsigned png_chunk(unsigned char* o, unsigned at, const char* type, const unsigned char* d, unsigned n)
{
    put32(o + at, n);
    memcpy(o + at + 4, type, 4);
    if (n)
        memcpy(o + at + 8, d, n);
    put32(o + at + 8 + n, png_crc(o + at + 4, n + 4, 0xffffffffu) ^ 0xffffffffu);
    return at + 12 + n;
}

/* a square RGBA picture (size x size, rows of 4 * size bytes) as a PNG, the image data as one stored deflate block
 * (size <= 120: under 64 KB) */
unsigned char* png_rgba(unsigned size, const unsigned char* rgba, unsigned* out_n)
{
    const unsigned row = 1 + 4 * size, raw_n = row * size;
    unsigned char* raw = (unsigned char*)calloc(1, raw_n);
    unsigned char* z = (unsigned char*)malloc(raw_n + 11);
    unsigned char* o = (unsigned char*)malloc(raw_n + 128);
    unsigned char ihdr[13];
    unsigned y, a = 1, b = 0, i, at;
    if (!raw || !z || !o || raw_n > 65535) {
        free(raw);
        free(z);
        free(o);
        return 0;
    }
    for (y = 0; y < size; ++y)   /* filter byte 0, then the row */
        memcpy(raw + y * row + 1, rgba + y * 4 * size, 4 * size);
    z[0] = 0x78;
    z[1] = 0x01;
    z[2] = 1;   /* the final block, stored */
    z[3] = (unsigned char)raw_n;
    z[4] = (unsigned char)(raw_n >> 8);
    z[5] = (unsigned char)~raw_n;
    z[6] = (unsigned char)(~raw_n >> 8);
    memcpy(z + 7, raw, raw_n);
    for (i = 0; i < raw_n; ++i) {
        a = (a + raw[i]) % 65521;
        b = (b + a) % 65521;
    }
    put32(z + 7 + raw_n, (b << 16) | a);
    memcpy(o, "\x89PNG\r\n\x1a\n", 8);
    put32(ihdr, size);
    put32(ihdr + 4, size);
    ihdr[8] = 8;
    ihdr[9] = 6;
    ihdr[10] = ihdr[11] = ihdr[12] = 0;
    at = png_chunk(o, 8, "IHDR", ihdr, 13);
    at = png_chunk(o, at, "IDAT", z, raw_n + 11);
    at = png_chunk(o, at, "IEND", 0, 0);
    free(raw);
    free(z);
    *out_n = at;
    return o;
}
