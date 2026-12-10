/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the AirPlay receiver, the TLV8 helpers of pairing. */

/* Copyright (C) 2026 Valentin Radu */
#include <stdlib.h>
#include <string.h>
#include "plugins/carplay/airplay/session.h"

/* the value of a type (fragments of 255 bytes joined); its length, -1 = not there */
int tlv_get(const unsigned char* b, unsigned n, unsigned type, unsigned char* out, unsigned size)
{
    unsigned at = 0, len = 0;
    int found = 0, last = -1;
    while (at + 2 <= n) {
        const unsigned t = b[at], l = b[at + 1];
        if (at + 2 + l > n)
            break;
        if (t == type) {
            if (!(found && last == (int)type))
                len = 0;   /* a new item of this type: the last one wins, as xcertplay */
            if (len + l > size)
                return -1;
            memcpy(out + len, b + at + 2, l);
            len += l;
            found = 1;
        }
        last = (int)t;
        at += 2 + l;
    }
    return found ? (int)len : -1;
}

void tlv_put(unsigned char* b, unsigned* at, unsigned type, const unsigned char* v, unsigned n)
{
    unsigned off = 0;
    do {
        const unsigned k = n - off > 255 ? 255 : n - off;
        b[(*at)++] = (unsigned char)type;
        b[(*at)++] = (unsigned char)k;
        memcpy(b + *at, v + off, k);
        *at += k;
        off += k;
    } while (off < n);
}

void tlv_byte(unsigned char* b, unsigned* at, unsigned type, unsigned v)
{
    const unsigned char x = (unsigned char)v;
    tlv_put(b, at, type, &x, 1);
}

void tlv_error(struct response* a, unsigned state)
{
    unsigned at = 0;
    a->body = (unsigned char*)malloc(6);
    if (!a->body) {
        a->status = 500;
        return;
    }
    tlv_byte(a->body, &at, T_STATE, state);
    tlv_byte(a->body, &at, T_ERROR, 2);
    a->body_n = at;
    a->type = "application/pairing+tlv8";
}

/* the TLV8 answer of at bytes in out, copied for the response */
void tlv_answer(struct response* a, const unsigned char* out, unsigned at)
{
    a->body = (unsigned char*)malloc(at);
    if (!a->body) {
        a->status = 500;
        return;
    }
    memcpy(a->body, out, at);
    a->body_n = at;
}
