/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: iAP2: now playing information for the cluster. */

/* Copyright (C) 2026 Valentin Radu */
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "plugins/carplay/carplay.h"
#include "core/contract/ram3_audio.h"
#include "core/contract/ram3_phone.h"
#include "plugins/carplay/link/iap2/session.h"

void text_of(char* out, unsigned size, const unsigned char* v, unsigned n)
{
    unsigned i, k = 0;
    for (i = 0; v && i < n && v[i] && k + 1 < size; ++i)
        out[k++] = v[i] == '\t' || v[i] == '\n' || v[i] == '\r' ? ' ' : (char)v[i];
    out[k] = 0;
}

void cluster_write(const char* path, const char* text)
{
    file_write(path, text, (unsigned)strlen(text));
    chmod(path, 0644);
}

struct np_state g_np = {"", "", ~0u, 0, ""};

static void now_playing_file(void)
{
    char b[300];
    snprintf(b, sizeof(b), "%s\n%s\n%d %u\n", g_np.title, g_np.artist, g_np.index == ~0u ? -1 : (int)g_np.index,
             g_np.count);
    if (!strcmp(b, g_np.written))
        return;
    strcpy(g_np.written, b);
    cluster_write(RAM3_CP_NOWPLAYING, b);
}

void now_playing(struct link* l, const unsigned char* p, unsigned n)
{
    static char title[128];
    static unsigned index = ~0u;
    unsigned len, l2, ln;
    const unsigned char* g = prm_find(p, n, 1, &len);
    const unsigned char* item = prm_find(p, n, 0, &ln);
    const unsigned char *st, *v;
    int track = 0;
    if (item && (v = prm_find(item, ln, 1, &l2)) != 0 && l2 && strncmp(title, (const char*)v, sizeof(title) - 1)) {
        snprintf(title, sizeof(title), "%.*s", (int)l2, (const char*)v);
        track = 1;
    }
    if (item && (v = prm_find(item, ln, 1, &l2)) != 0)
        text_of(g_np.title, sizeof(g_np.title), v, l2);
    if (item && (v = prm_find(item, ln, 12, &l2)) != 0)
        text_of(g_np.artist, sizeof(g_np.artist), v, l2);
    if (g && (v = prm_find(g, len, 3, &l2)) != 0 && l2 == 4)
        g_np.count = get32(v);
    if (g && (v = prm_find(g, len, 2, &l2)) != 0 && l2 == 4)
        g_np.index = get32(v);
    now_playing_file();
    if (g && (v = prm_find(g, len, 2, &l2)) != 0 && l2 == 4 && get32(v) != index) {
        index = get32(v);
        track = 1;
    }
    if (g && (v = prm_find(g, len, 1, &l2)) != 0 && l2 == 4 && get32(v) < 1500)
        track = 1;
    if (track)
        audio_track_changed();
    if (!g || !(st = prm_find(g, len, 0, &l2)) || l2 < 1)
        return;
    say("%s: playback state %u", l->name, st[0]);
    audio_set_playing(st[0] == 1);
    flag_set(RAM3_MEDIA, st[0] == 1 ? "2\n" : "3\n");
}

/* a text parameter into out (one line); 1 if it changed */
int np_text(const unsigned char* g, unsigned len, unsigned id, char* out, unsigned size)
{
    char t[204];
    unsigned l, i;
    const unsigned char* v = prm_find(g, len, id, &l);
    if (!v)
        return 0;
    if (l >= size)
        l = size - 1;
    if (l >= sizeof(t))
        l = sizeof(t) - 1;
    for (i = 0; i < l && v[i]; ++i)
        t[i] = v[i] == '\n' || v[i] == '\r' ? ' ' : (char)v[i];
    t[i] = 0;
    if (!strcmp(t, out))
        return 0;
    strcpy(out, t);
    return 1;
}
