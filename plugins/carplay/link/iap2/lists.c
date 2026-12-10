/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: iAP2: recent and favourite call lists and the commands to the iPhone. */

/* Copyright (C) 2026 Valentin Radu */
#include <stdio.h>
#include <string.h>
#include "plugins/carplay/carplay.h"
#include "core/contract/ram3_phone.h"
#include "plugins/carplay/link/iap2/session.h"

struct phone_list g_rec, g_fav;

static void list_entry(struct link* l, struct phone_list* pl, const unsigned char* e, unsigned en, int fav)
{
    unsigned len, a = 0, index = pl->n;
    const unsigned char* v;
    struct list_entry x;
    memset(&x, 0, sizeof(x));
    x.type = -1;
    if ((v = prm_find(e, en, 0, &len)) != 0 && len == 2)
        index = get16(v);
    if ((v = prm_find(e, en, 1, &len)) != 0)
        text_of(x.number, sizeof(x.number), v, len);
    if ((v = prm_find(e, en, 2, &len)) != 0)
        text_of(x.name, sizeof(x.name), v, len);
    if (!fav && (v = prm_find(e, en, 6, &len)) != 0 && len >= 1)
        x.type = v[0];
    if (!pl->logged++) {
        char ids[96] = "";
        unsigned k = 0;
        while (a + 4 <= en && k + 12 < sizeof(ids)) {
            const unsigned p = get16(e + a);
            k += (unsigned)snprintf(ids + k, sizeof(ids) - k, " %u(%u)", get16(e + a + 2), p >= 4 ? p - 4 : 0);
            if (p < 4)
                break;
            a += p;
        }
        say("%s: %s, first entry: parameters%s; index %u, type %d", l->name, fav ? "favourites" : "recent calls", ids,
            index, x.type);
    }
    if (index >= LIST_MAX)
        return;
    pl->e[index] = x;
    if (pl->n <= index)
        pl->n = index + 1;
}

static void list_file(struct phone_list* pl, int fav, const char* path)
{
    static char b[8192];
    unsigned i, at = 0;
    b[0] = 0;
    for (i = 0; i < pl->n && at < sizeof(b) - 1; ++i) {
        const struct list_entry* x = &pl->e[i];
        if (!x->number[0] && !x->name[0])
            continue;
        at += (unsigned)snprintf(b + at, sizeof(b) - at, "%c\t%s\t%s\n",
                                 fav ? 'f' : x->type == 1 ? 'i' : x->type == 2 ? 'o' : x->type == 3 ? 'm' : '?',
                                 x->number, x->name);
    }
    if (at >= sizeof(b))
        b[sizeof(b) - 1] = 0;
    cluster_write(path, b);
}

void lists(struct link* l, const unsigned char* p, unsigned n)
{
    unsigned a = 0;
    int rec = 0, fav = 0;
    l->lists_seen = 1;
    while (a + 4 <= n) {
        const unsigned pl = get16(p + a), id = get16(p + a + 2);
        const unsigned char* v = p + a + 4;
        if (pl < 4 || a + pl > n)
            break;
        if (id == 1 || id == 6)
            list_entry(l, id == 1 ? &g_rec : &g_fav, v, pl - 4, id == 6);
        else if ((id == 2 || id == 7) && pl - 4 == 2) {
            struct phone_list* t = id == 2 ? &g_rec : &g_fav;
            t->n = get16(v) < LIST_MAX ? get16(v) : LIST_MAX;
            say("%s: %s count %u", l->name, id == 2 ? "recent calls" : "favourites", get16(v));
        } else if ((id == 0 || id == 5) && pl > 4)
            say("%s: %s %savailable", l->name, id == 0 ? "recent calls" : "favourites", v[0] ? "" : "not ");
        if (id <= 2)
            rec = 1;
        else if (id >= 5 && id <= 7)
            fav = 1;
        a += pl;
    }
    if (rec) {
        say("%s: recent calls: %u", l->name, g_rec.n);
        list_file(&g_rec, 0, RAM3_CP_RECENTS);
    }
    if (fav) {
        say("%s: favourites: %u", l->name, g_fav.n);
        list_file(&g_fav, 1, RAM3_CP_FAVOURITES);
    }
}
