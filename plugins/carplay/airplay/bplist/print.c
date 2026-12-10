/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: Apple binary property lists (bplist00), the short text for the log. */

/* Copyright (C) 2026 Valentin Radu */
#include <stdio.h>
#include "plugins/carplay/airplay/bplist/bplist.h"

struct pr {
    char* o;
    unsigned size, n;
};

static void pr_add(struct pr* p, const char* s)
{
    while (*s && p->n + 1 < p->size)
        p->o[p->n++] = *s++;
    p->o[p->n] = 0;
}

static void pr(struct pr* p, const struct bp* v, int depth)
{
    char b[64];
    unsigned i;
    if (!v) {
        pr_add(p, "?");
        return;
    }
    switch (v->type) {
    case BP_BOOL:
        pr_add(p, v->u ? "true" : "false");
        break;
    case BP_INT:
        snprintf(b, sizeof(b), "%lld", (long long)v->u);
        pr_add(p, b);
        break;
    case BP_REAL:
        snprintf(b, sizeof(b), "%g", v->r);
        pr_add(p, b);
        break;
    case BP_STR:
        pr_add(p, "\"");
        pr_add(p, v->s);
        pr_add(p, "\"");
        break;
    case BP_DATA:
        snprintf(b, sizeof(b), "<%u bytes>", v->n);
        pr_add(p, b);
        break;
    default:
        if (depth > 6) {
            pr_add(p, "...");
            break;
        }
        pr_add(p, v->type == BP_DICT ? "{" : "[");
        for (i = 0; i < v->n; ++i) {
            if (i)
                pr_add(p, ", ");
            if (v->type == BP_DICT) {
                pr_add(p, v->keys[i]);
                pr_add(p, ": ");
            }
            pr(p, v->items[i], depth + 1);
        }
        pr_add(p, v->type == BP_DICT ? "}" : "]");
        break;
    }
}

void bp_print(const struct bp* v, char* out, unsigned size)
{
    struct pr p;
    p.o = out;
    p.size = size;
    p.n = 0;
    if (size)
        out[0] = 0;
    pr(&p, v, 0);
}
