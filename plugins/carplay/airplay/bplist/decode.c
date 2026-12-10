/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: Apple binary property lists (bplist00), the decoder. */

/* Copyright (C) 2026 Valentin Radu */
#include <stdlib.h>
#include <string.h>
#include "plugins/carplay/airplay/bplist/bplist.h"
#include "plugins/carplay/airplay/bplist/node.h"

struct dec {
    const unsigned char* b;
    unsigned n;
    unsigned offsize, refsize;
    unsigned long long count, table;
    unsigned budget;   /* objects still allowed (shared references are decoded each time they are used) */
};

/* ~200 bytes of arrays referencing the next one twice expanded to 2^32 objects; real plists from the
 * iPhone have a few hundred */
#define BP_MAX_OBJECTS 65536u

static unsigned long long be(const unsigned char* p, unsigned bytes)
{
    unsigned long long v = 0;
    unsigned i;
    for (i = 0; i < bytes; ++i)
        v = v << 8 | p[i];
    return v;
}

static struct bp* object(struct dec* d, unsigned long long index, int depth);

/* the count of an object at p (after its marker); *p moved past it */
static int count_of(struct dec* d, unsigned low, unsigned* p, unsigned* count)
{
    unsigned bytes;
    if (low != 15) {
        *count = low;
        return 0;
    }
    if (*p >= d->n || (d->b[*p] & 0xf0) != 0x10)
        return -1;
    bytes = 1u << (d->b[*p] & 0x0f);
    if (bytes > 8 || *p + 1 + bytes > d->n)
        return -1;
    {
        const unsigned long long c = be(d->b + *p + 1, bytes);
        if (c > d->n)
            return -1;
        *count = (unsigned)c;
    }
    *p += 1 + bytes;
    return 0;
}

static struct bp* utf16_string(struct dec* d, unsigned p, unsigned low)
{
    unsigned count, i;
    struct bp* v;
    unsigned k = 0;
    if (count_of(d, low, &p, &count) || (unsigned long long)p + 2ull * count > d->n)
        return 0;
    v = make(BP_STR);
    if (!v || !(v->s = (char*)malloc(3 * count + 1))) {
        free(v);
        return 0;
    }
    for (i = 0; i < count; ++i) {
        const unsigned c = (unsigned)be(d->b + p + 2 * i, 2);
        const unsigned c2 = i + 1 < count ? (unsigned)be(d->b + p + 2 * i + 2, 2) : 0;
        if (c >= 0xd800 && c < 0xdc00 && c2 >= 0xdc00 && c2 < 0xe000) {
            const unsigned cp = 0x10000 + ((c - 0xd800) << 10) + (c2 - 0xdc00);
            v->s[k++] = (char)(0xf0 | cp >> 18);
            v->s[k++] = (char)(0x80 | ((cp >> 12) & 0x3f));
            v->s[k++] = (char)(0x80 | ((cp >> 6) & 0x3f));
            v->s[k++] = (char)(0x80 | (cp & 0x3f));
            ++i;
        } else if (c < 0x80)
            v->s[k++] = (char)c;
        else if (c < 0x800) {
            v->s[k++] = (char)(0xc0 | c >> 6);
            v->s[k++] = (char)(0x80 | (c & 0x3f));
        } else {
            v->s[k++] = (char)(0xe0 | c >> 12);
            v->s[k++] = (char)(0x80 | ((c >> 6) & 0x3f));
            v->s[k++] = (char)(0x80 | (c & 0x3f));
        }
    }
    v->s[k] = 0;
    v->n = k;
    return v;
}

/* object(): an array (type 0xa) or a dict (0xd) of references, each object decoded one level deeper */
static struct bp* container(struct dec* d, unsigned p, unsigned type, unsigned low, int depth)
{
    unsigned count, i;
    struct bp* v;
    const unsigned per = type == 0xd ? 2 : 1;
    if (count_of(d, low, &p, &count) || p + (unsigned long long)count * per * d->refsize > d->n)
        return 0;
    v = make(type == 0xd ? BP_DICT : BP_ARRAY);
    if (!v)
        return 0;
    for (i = 0; i < count; ++i) {
        struct bp* item;
        if (type == 0xd) {
            struct bp* key = object(d, be(d->b + p + i * d->refsize, d->refsize), depth + 1);
            if (!key || key->type != BP_STR) {
                bp_free(key);
                bp_free(v);
                return 0;
            }
            item = object(d, be(d->b + p + (count + i) * d->refsize, d->refsize), depth + 1);
            if (!item || !bp_set(v, key->s, item)) {
                bp_free(key);
                bp_free(v);
                return 0;
            }
            bp_free(key);
        } else {
            item = object(d, be(d->b + p + i * d->refsize, d->refsize), depth + 1);
            if (!item || !bp_add(v, item)) {
                bp_free(v);
                return 0;
            }
        }
    }
    return v;
}

/* the offset of object index from the offset table; -1: outside the data */
static int object_offset(const struct dec* d, unsigned long long index, unsigned* p)
{
    const unsigned long long at = d->table + index * d->offsize;
    if (at + d->offsize > d->n)
        return -1;
    *p = (unsigned)be(d->b + at, d->offsize);
    return 0;
}

static struct bp* integer(const struct dec* d, unsigned p, unsigned low)
{
    const unsigned bytes = 1u << low;
    struct bp* v;
    if (bytes > 16 || p + bytes > d->n)
        return 0;
    if (bytes == 16) {   /* 128-bit: the low 64 bits */
        v = bp_uint(be(d->b + p + 8, 8));
    } else
        v = bp_uint(be(d->b + p, bytes));
    if (v && bytes == 8)
        v->big = 0;   /* 8 bytes are signed: keep the bits, written back as 8 bytes */
    return v;
}

static struct bp* double_at(const unsigned char* b)
{
    unsigned long long x = be(b, 8);
    double r;
    memcpy(&r, &x, 8);
    return bp_real(r);
}

static struct bp* real(const struct dec* d, unsigned p, unsigned low)
{
    const unsigned bytes = 1u << low;
    if (p + bytes > d->n)
        return 0;
    if (bytes == 4) {
        unsigned x = (unsigned)be(d->b + p, 4);
        float f;
        memcpy(&f, &x, 4);
        return bp_real(f);
    }
    if (bytes == 8)
        return double_at(d->b + p);
    return 0;
}

static struct bp* ascii_string(struct dec* d, unsigned p, unsigned low)
{
    unsigned count;
    struct bp* v;
    if (count_of(d, low, &p, &count) || (unsigned long long)p + count > d->n)
        return 0;
    v = make(BP_STR);
    if (!v || !(v->s = (char*)malloc(count + 1))) {
        free(v);
        return 0;
    }
    memcpy(v->s, d->b + p, count);
    v->s[count] = 0;
    v->n = count;
    return v;
}

static struct bp* object(struct dec* d, unsigned long long index, int depth)
{
    unsigned p, type, low, count;
    if (depth > 32 || index >= d->count || !d->budget)
        return 0;
    --d->budget;
    if (object_offset(d, index, &p))
        return 0;
    if (p >= d->n)
        return 0;
    type = d->b[p] >> 4;
    low = d->b[p] & 15;
    ++p;
    switch (type) {
    case 0x0:
        if (low == 8 || low == 9)
            return bp_bool(low == 9);
        return 0;
    case 0x1:
        return integer(d, p, low);
    case 0x2:
        return real(d, p, low);
    case 0x3:   /* date: seconds since 2001 as a real */
        if (p + 8 > d->n)
            return 0;
        return double_at(d->b + p);
    case 0x4:
        if (count_of(d, low, &p, &count) || (unsigned long long)p + count > d->n)
            return 0;
        return bp_data(d->b + p, count);
    case 0x5:
        return ascii_string(d, p, low);
    case 0x6:
        return utf16_string(d, p, low);
    case 0xa:
    case 0xd:
        return container(d, p, type, low, depth);
    default:
        return 0;
    }
}

struct bp* bp_decode(const void* data, unsigned n)
{
    struct dec d;
    const unsigned char* t;
    unsigned long long top;
    d.b = (const unsigned char*)data;
    d.n = n;
    if (n < 40 || memcmp(d.b, "bplist00", 8))
        return 0;
    t = d.b + n - 32;
    d.offsize = t[6];
    d.refsize = t[7];
    d.count = be(t + 8, 8);
    top = be(t + 16, 8);
    d.table = be(t + 24, 8);
    d.budget = BP_MAX_OBJECTS;
    if (!d.offsize || d.offsize > 8 || !d.refsize || d.refsize > 8 || d.table >= n ||
        d.count > (n - d.table) / d.offsize)
        return 0;
    return object(&d, top, 0);
}
