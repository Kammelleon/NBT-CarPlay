/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: iAP2: route guidance for the cluster. */

/* Copyright (C) 2026 Valentin Radu */
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>
#include "plugins/carplay/carplay.h"
#include "core/contract/ram3_package.h"
#include "plugins/carplay/link/iap2/session.h"

static struct {
    int type, angle;
    char road[124];
    char exits[36];   /* the junction's other roads, as nav.state's exits= */
} g_man[64];
struct route_state g_rg;

static char g_lanes[16][40];   /* per lane picture: "4h,1o,1o" as nbt_cluster reads it */

static int nav_type(unsigned t)
{
    switch (t) {
    case 1: case 20: return 7;                 /* left */
    case 2: case 21: return 8;                 /* right */
    case 47: return 9;                         /* sharp left */
    case 48: return 10;                        /* sharp right */
    case 49: return 5;                         /* slight left */
    case 50: return 6;                         /* slight right */
    case 13: return 3;                         /* keep left */
    case 14: return 4;                         /* keep right */
    case 4: case 18: case 26: return 11;       /* U-turn */
    case 22: case 52: return 13;               /* ramp / change of motorway to the left */
    case 8: case 23: case 53: return 14;       /* ... to the right */
    case 10: case 12: case 24: case 25: case 27: return 39;   /* arrival */
    case 6: case 7: case 19: return 34;        /* roundabout */
    default: return t >= 28 && t <= 46 ? 34 : 0;   /* roundabout exit 1..19; else straight */
    }
}

void nav_write(void)
{
    char buf[512];
    const int on = GUIDING && g_rg.cur < 64, two = on && g_rg.has_next && g_rg.next < 64;
    const int type = on ? nav_type((unsigned)g_man[g_rg.cur].type) : 0;
    const int m = snprintf(buf, sizeof(buf),
                           "seq=%u\nstatus=%d\ntype=%d\nangle=%d\nhas_angle=%d\ndist_m=%lld\ndist_text=%s\nunit=%u\nroad=%s\n"
                           "type2=%d\nroad2=%s\nlanes=%s\nexits=%s\n",
                           ++g_rg.seq, on, type, on ? 180 - g_man[g_rg.cur].angle : 0, type == 34, g_rg.dist, g_rg.dist_text,
                           g_rg.unit, on ? g_man[g_rg.cur].road : "", two ? nav_type((unsigned)g_man[g_rg.next].type) : -1,
                           two ? g_man[g_rg.next].road : "",
                           on && g_rg.lanes_on && g_rg.lane < 16 ? g_lanes[g_rg.lane] : "",
                           type == 34 ? g_man[g_rg.cur].exits : "");
    const int fd = open(NAV_STATE ".tmp", O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0)
        return;
    if (write(fd, buf, (size_t)m) == m)
        rename(NAV_STATE ".tmp", NAV_STATE);
    close(fd);
    g_rg.written = ms_now();
}

void manoeuvre(const unsigned char* p, unsigned n)
{
    unsigned l, i, at = 0, len = 0;
    const unsigned char* v = prm_find(p, n, 1, &l);
    if (!v || l < 2 || (i = get16(v)) >= 64)
        return;
    while (at + 4 <= n) {   /* every parameter 10 is another road of the junction; the one we came from is left out */
        const unsigned pl = get16(p + at);
        if (pl < 4 || at + pl > n)
            break;
        if (get16(p + at + 2) == 10 && pl >= 6 && len + 6 < sizeof(g_man[i].exits)) {
            const int a = (short)get16(p + at + 4);
            if (a > -160 && a < 160)
                len += (unsigned)snprintf(g_man[i].exits + len, sizeof(g_man[i].exits) - len, "%s%d", len ? "," : "",
                                          180 - a);
        }
        at += pl;
    }
    g_man[i].exits[len] = 0;
    if ((v = prm_find(p, n, 3, &l)) != 0 && l >= 1)
        g_man[i].type = v[0];
    if ((v = prm_find(p, n, 11, &l)) != 0 && l >= 2)
        g_man[i].angle = (short)get16(v);
    np_text(p, n, 4, g_man[i].road, sizeof(g_man[i].road));
    if (nav_type((unsigned)g_man[i].type) == 34)
        say("iap2: manoeuvre %u: roundabout type %d, exit at %d degrees, others %s", i, g_man[i].type, g_man[i].angle,
            g_man[i].exits);
}

static int lane_shape(int a)
{
    const int right = a > 0, m = a < 0 ? -a : a;
    return m < 20 ? 1 : m < 68 ? 2 + right : m < 113 ? 4 + right : m < 170 ? 6 + right : 8 + right;
}

void lane_guidance(const unsigned char* p, unsigned n)
{
    static unsigned shown;
    unsigned l, i, at = 0, len = 0;
    const unsigned char* v = prm_find(p, n, 1, &l);
    if (shown < 8) {   /* the first ones whole: the layout is unconfirmed */
        shown++;
        hexdump("iap2: lanes", p, n < 400 ? n : 400);
    }
    if (!v || l < 2 || (i = get16(v)) >= 16)
        return;
    while (at + 4 <= n) {   /* every parameter 2 is one lane, left to right */
        const unsigned gl = get16(p + at), id = get16(p + at + 2);
        unsigned sl, al;
        const unsigned char *s, *a;
        if (gl < 4 || at + gl > n)
            break;
        if (id == 2 && len + 6 < sizeof(g_lanes[i])) {
            const unsigned char* g = p + at + 4;
            const int take = (s = prm_find(g, gl - 4, 1, &sl)) != 0 && sl >= 1 && s[0] != 0;
            a = take ? prm_find(g, gl - 4, 3, &al) : 0;
            if (!a || al < 2)
                a = prm_find(g, gl - 4, 2, &al);
            len += (unsigned)snprintf(g_lanes[i] + len, sizeof(g_lanes[i]) - len, "%s%d%c", len ? "," : "",
                                      a && al >= 2 ? lane_shape((short)get16(a)) : 1, take ? 'h' : 'o');
        }
        at += gl;
    }
    g_lanes[i][len] = 0;
    if (g_rg.lanes_on && g_rg.lane == i)
        nav_write();
}

void route_guidance(const unsigned char* p, unsigned n)
{
    static const unsigned char units[5] = {3, 5, 1, 7, 6};
    unsigned l;
    const unsigned char* v;
    if ((v = prm_find(p, n, 1, &l)) != 0 && l >= 1) {
        if (v[0] != g_rg.state)
            say("iap2: route guidance state %u", v[0]);
        g_rg.state = v[0];
    }
    if ((v = prm_find(p, n, 10, &l)) != 0 && l >= 4)
        g_rg.dist = get32(v);
    if ((v = prm_find(p, n, 12, &l)) != 0 && l >= 1)
        g_rg.unit = v[0] < 5 ? units[v[0]] : 0;
    np_text(p, n, 11, g_rg.dist_text, sizeof(g_rg.dist_text));
    if ((v = prm_find(p, n, 13, &l)) != 0 && l >= 2) {
        g_rg.cur = get16(v);
        g_rg.has_next = l >= 4;
        if (g_rg.has_next)
            g_rg.next = get16(v + 2);
    }
    if ((v = prm_find(p, n, 16, &l)) != 0 && l >= 2)
        g_rg.lane = get16(v);
    if ((v = prm_find(p, n, 18, &l)) != 0 && l >= 1)
        g_rg.lanes_on = v[0];
    nav_write();
}
