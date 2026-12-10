/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: Apple binary property lists (bplist00), the encoder. */

/* Copyright (C) 2026 Valentin Radu */
#include <stdlib.h>
#include <string.h>
#include "plugins/carplay/airplay/bplist/bplist.h"

struct obj {
    const struct bp* v;   /* or a key: */
    const char* key;
    unsigned* refs;
    unsigned nrefs;
};

struct enc {
    struct obj* o;
    unsigned n, cap;
    int failed;
};

static unsigned add_obj(struct enc* e, const struct bp* v, const char* key)
{
    if (e->n == e->cap) {
        const unsigned cap = e->cap ? e->cap * 2 : 64;
        struct obj* o = (struct obj*)realloc(e->o, cap * sizeof(*o));
        if (!o) {
            e->failed = 1;
            return 0;
        }
        e->o = o;
        e->cap = cap;
    }
    memset(&e->o[e->n], 0, sizeof(e->o[0]));
    e->o[e->n].v = v;
    e->o[e->n].key = key;
    return e->n++;
}

static unsigned flatten(struct enc* e, const struct bp* v)
{
    const unsigned me = add_obj(e, v, 0);
    unsigned i, k = 0, count;
    unsigned* refs;
    if (e->failed || (v->type != BP_ARRAY && v->type != BP_DICT))
        return me;
    count = v->type == BP_DICT ? 2 * v->n : v->n;
    refs = (unsigned*)malloc((count ? count : 1) * sizeof(unsigned));
    if (!refs) {
        e->failed = 1;
        return me;
    }
    if (v->type == BP_DICT)
        for (i = 0; i < v->n; ++i)
            refs[k++] = add_obj(e, 0, v->keys[i]);
    for (i = 0; i < v->n; ++i)
        refs[k++] = flatten(e, v->items[i]);
    e->o[me].refs = refs;
    e->o[me].nrefs = count;
    return me;
}

struct out {
    unsigned char* b;
    unsigned n, cap;
    int failed;
};

static void emit(struct out* o, const void* data, unsigned n)
{
    if (o->n + n > o->cap) {
        unsigned cap = o->cap ? o->cap : 256;
        unsigned char* b;
        while (cap < o->n + n)
            cap *= 2;
        b = (unsigned char*)realloc(o->b, cap);
        if (!b) {
            o->failed = 1;
            return;
        }
        o->b = b;
        o->cap = cap;
    }
    memcpy(o->b + o->n, data, n);
    o->n += n;
}

static void emit_be(struct out* o, unsigned long long v, unsigned bytes)
{
    unsigned char b[8];
    unsigned i;
    for (i = 0; i < bytes; ++i)
        b[i] = (unsigned char)(v >> (8 * (bytes - 1 - i)));
    emit(o, b, bytes);
}

static void emit_int(struct out* o, unsigned long long v, int big)
{
    unsigned char m;
    if (big) {
        m = 0x14;
        emit(o, &m, 1);
        emit_be(o, 0, 8);
        emit_be(o, v, 8);
        return;
    }
    if (v < 0x100) {
        m = 0x10;
        emit(o, &m, 1);
        emit_be(o, v, 1);
    } else if (v < 0x10000) {
        m = 0x11;
        emit(o, &m, 1);
        emit_be(o, v, 2);
    } else if (v < 0x100000000ULL) {
        m = 0x12;
        emit(o, &m, 1);
        emit_be(o, v, 4);
    } else {
        m = 0x13;
        emit(o, &m, 1);
        emit_be(o, v, 8);
    }
}

static void emit_marker(struct out* o, unsigned type, unsigned count)
{
    unsigned char m;
    if (count < 15) {
        m = (unsigned char)(type << 4 | count);
        emit(o, &m, 1);
        return;
    }
    m = (unsigned char)(type << 4 | 15);
    emit(o, &m, 1);
    emit_int(o, count, 0);
}

static void emit_real(struct out* o, double r)
{
    unsigned long long bits;
    unsigned char m = 0x23;
    memcpy(&bits, &r, 8);
    emit(o, &m, 1);
    emit_be(o, bits, 8);
}

/* a string: ASCII as it is, anything else as UTF-16BE from UTF-8 */
static void emit_string(struct out* o, const char* s, unsigned n)
{
    unsigned i, ascii = 1, units = 0;
    for (i = 0; i < n; ++i)
        if ((unsigned char)s[i] >= 0x80)
            ascii = 0;
    if (ascii) {
        emit_marker(o, 5, n);
        emit(o, s, n);
        return;
    }
    {
        unsigned short* u = (unsigned short*)malloc(2 * (n + 1));
        if (!u) {
            o->failed = 1;
            return;
        }
        for (i = 0; i < n;) {
            const unsigned char c = (unsigned char)s[i];
            unsigned cp = c;
            if (c >= 0xf0 && i + 3 < n) {   /* outside the BMP (emoji): a UTF-16 surrogate pair */
                cp = (c & 0x07) << 18 | ((unsigned char)s[i + 1] & 0x3f) << 12 | ((unsigned char)s[i + 2] & 0x3f) << 6 |
                     ((unsigned char)s[i + 3] & 0x3f);
                i += 4;
                if (cp >= 0x10000 && cp <= 0x10ffff) {
                    cp -= 0x10000;
                    u[units++] = (unsigned short)(0xd800 | cp >> 10);
                    cp = 0xdc00 | (cp & 0x3ff);
                }
            } else if (c >= 0xe0 && i + 2 < n) {
                cp = (c & 0x0f) << 12 | ((unsigned char)s[i + 1] & 0x3f) << 6 | ((unsigned char)s[i + 2] & 0x3f);
                i += 3;
            } else if (c >= 0xc0 && i + 1 < n) {
                cp = (c & 0x1f) << 6 | ((unsigned char)s[i + 1] & 0x3f);
                i += 2;
            } else
                ++i;
            u[units++] = (unsigned short)cp;
        }
        emit_marker(o, 6, units);
        for (i = 0; i < units; ++i)
            emit_be(o, u[i], 2);
        free(u);
    }
}

static void emit_object(struct out* o, const struct obj* ob, unsigned refsize)
{
    const struct bp* v = ob->v;
    unsigned k;
    if (ob->key) {
        emit_string(o, ob->key, (unsigned)strlen(ob->key));
        return;
    }
    switch (v->type) {
    case BP_BOOL: {
        const unsigned char m = v->u ? 0x09 : 0x08;
        emit(o, &m, 1);
        break;
    }
    case BP_INT:
        if ((long long)v->u < 0 && !v->big)
            emit_real(o, (double)(long long)v->u);
        else
            emit_int(o, v->u, v->big);
        break;
    case BP_REAL:
        emit_real(o, v->r);
        break;
    case BP_STR:
        emit_string(o, v->s, v->n);
        break;
    case BP_DATA:
        emit_marker(o, 4, v->n);
        emit(o, v->d, v->n);
        break;
    default:
        emit_marker(o, v->type == BP_DICT ? 0xd : 0xa, v->type == BP_DICT ? ob->nrefs / 2 : ob->nrefs);
        for (k = 0; k < ob->nrefs; ++k)
            emit_be(o, ob->refs[k], refsize);
        break;
    }
}

static void emit_trailer(struct out* o, unsigned offsize, unsigned refsize, unsigned count, unsigned table)
{
    unsigned char t[32];
    memset(t, 0, sizeof(t));
    t[6] = (unsigned char)offsize;
    t[7] = (unsigned char)refsize;
    emit(o, t, 8);
    emit_be(o, count, 8);
    emit_be(o, 0, 8);
    emit_be(o, table, 8);
}

static void free_objects(struct enc* e)
{
    unsigned i;
    for (i = 0; i < e->n; ++i)
        free(e->o[i].refs);
    free(e->o);
}

unsigned char* bp_encode(const struct bp* root, unsigned* n)
{
    struct enc e;
    struct out o;
    unsigned* offsets = 0;
    unsigned i, refsize, offsize, table;
    memset(&e, 0, sizeof(e));
    memset(&o, 0, sizeof(o));
    flatten(&e, root);
    if (e.failed)
        goto fail;
    offsets = (unsigned*)malloc(e.n * sizeof(unsigned));
    if (!offsets)
        goto fail;
    refsize = e.n > 0xffff ? 4 : e.n > 0xff ? 2 : 1;
    emit(&o, "bplist00", 8);
    for (i = 0; i < e.n; ++i) {
        offsets[i] = o.n;
        emit_object(&o, &e.o[i], refsize);
    }
    table = o.n;
    offsize = table > 0xffffff ? 4 : table > 0xffff ? 3 : table > 0xff ? 2 : 1;
    for (i = 0; i < e.n; ++i)
        emit_be(&o, offsets[i], offsize);
    emit_trailer(&o, offsize, refsize, e.n, table);
    if (o.failed)
        goto fail;
    free_objects(&e);
    free(offsets);
    *n = o.n;
    return o.b;
fail:
    free_objects(&e);
    free(offsets);
    free(o.b);
    return 0;
}
