/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: Apple binary property lists (bplist00), the objects and their accessors. */

/* Copyright (C) 2026 Valentin Radu */
#include <stdlib.h>
#include <string.h>
#include "plugins/carplay/airplay/bplist/bplist.h"
#include "plugins/carplay/airplay/bplist/node.h"

struct bp* make(int type)
{
    struct bp* v = (struct bp*)calloc(1, sizeof(*v));
    if (v)
        v->type = type;
    return v;
}

struct bp* bp_dict(void)
{
    return make(BP_DICT);
}

struct bp* bp_array(void)
{
    return make(BP_ARRAY);
}

struct bp* bp_int(long long x)
{
    struct bp* v = make(BP_INT);
    if (v)
        v->u = (unsigned long long)x;
    return v;
}

struct bp* bp_uint(unsigned long long x)
{
    struct bp* v = make(BP_INT);
    if (v) {
        v->u = x;
        v->big = x >> 63 != 0;
    }
    return v;
}

struct bp* bp_real(double x)
{
    struct bp* v = make(BP_REAL);
    if (v)
        v->r = x;
    return v;
}

struct bp* bp_bool(int x)
{
    struct bp* v = make(BP_BOOL);
    if (v)
        v->u = x != 0;
    return v;
}

struct bp* bp_str(const char* s)
{
    struct bp* v = make(BP_STR);
    if (v) {
        v->n = (unsigned)strlen(s);
        v->s = (char*)malloc(v->n + 1);
        if (!v->s) {
            free(v);
            return 0;
        }
        memcpy(v->s, s, v->n + 1);
    }
    return v;
}

struct bp* bp_data(const void* d, unsigned n)
{
    struct bp* v = make(BP_DATA);
    if (v) {
        v->d = (unsigned char*)malloc(n ? n : 1);
        if (!v->d) {
            free(v);
            return 0;
        }
        if (n)
            memcpy(v->d, d, n);
        v->n = n;
    }
    return v;
}

static int grow(struct bp* c)
{
    if (c->n < c->cap)
        return 0;
    {
        const unsigned cap = c->cap ? c->cap * 2 : 8;
        struct bp** items = (struct bp**)realloc(c->items, cap * sizeof(*items));
        if (!items)
            return -1;
        c->items = items;
        if (c->type == BP_DICT) {
            char** keys = (char**)realloc(c->keys, cap * sizeof(*keys));
            if (!keys)
                return -1;
            c->keys = keys;
        }
        c->cap = cap;
    }
    return 0;
}

struct bp* bp_set(struct bp* dict, const char* key, struct bp* v)
{
    char* k;
    if (!dict || !v || dict->type != BP_DICT || grow(dict) || !(k = (char*)malloc(strlen(key) + 1))) {
        bp_free(v);
        return 0;
    }
    strcpy(k, key);
    dict->keys[dict->n] = k;
    dict->items[dict->n++] = v;
    return v;
}

struct bp* bp_add(struct bp* array, struct bp* v)
{
    if (!array || !v || array->type != BP_ARRAY || grow(array)) {
        bp_free(v);
        return 0;
    }
    array->items[array->n++] = v;
    return v;
}

const struct bp* bp_get(const struct bp* dict, const char* key)
{
    unsigned i;
    if (!dict || dict->type != BP_DICT)
        return 0;
    for (i = 0; i < dict->n; ++i)
        if (!strcmp(dict->keys[i], key))
            return dict->items[i];
    return 0;
}

int bp_num(const struct bp* v, long long* out)
{
    if (!v)
        return -1;
    if (v->type == BP_INT || v->type == BP_BOOL)
        *out = (long long)v->u;
    else if (v->type == BP_REAL)
        *out = (long long)v->r;
    else
        return -1;
    return 0;
}

long long bp_num_or(const struct bp* dict, const char* key, long long fallback)
{
    long long v;
    return bp_num(bp_get(dict, key), &v) ? fallback : v;
}

const char* bp_text(const struct bp* dict, const char* key)
{
    const struct bp* v = bp_get(dict, key);
    return v && v->type == BP_STR ? v->s : 0;
}

void bp_free(struct bp* v)
{
    unsigned i;
    if (!v)
        return;
    if (v->type == BP_ARRAY || v->type == BP_DICT) {
        for (i = 0; i < v->n; ++i) {
            bp_free(v->items[i]);
            if (v->type == BP_DICT)
                free(v->keys[i]);
        }
        free(v->items);
        free(v->keys);
    }
    free(v->s);
    free(v->d);
    free(v);
}
