/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: iAP2: link packets, the send queue and control session messages. */

/* Copyright (C) 2026 Valentin Radu */
#include <stdlib.h>
#include <string.h>
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/link/iap2/session.h"

/* why the program is about to end, for the summary line: only the wired link's end is the program's end (the Bluetooth
 * link ends when the iPhone moves to Wi-Fi, the tunnel with its AirPlay stream) */
void end_reason(const struct link* l, int result)
{
    if (l->mode == IAP2_WIRED)
        cp_fail(result);
}

unsigned char csum(const unsigned char* b, unsigned n)
{
    unsigned s = 0, i;
    for (i = 0; i < n; ++i)
        s += b[i];
    return (unsigned char)(0x100 - (s & 0xff));
}

static int outstanding(const struct link* l)
{
    return (int)((l->wire_seq - l->acked) & 0xff);
}

int wire(struct link* l, const unsigned char* f, unsigned n)
{
    return l->io->write(l->io->ctx, f, n);
}

/* the queued packets the iPhone's window has room for */
int flush(struct link* l)
{
    unsigned k = 0;
    int r = 0;
    while (k < l->queued && outstanding(l) < (int)l->peer_window) {
        r |= wire(l, l->queue[k], l->queue_n[k]);
        l->wire_seq = l->queue[k][5];
        free(l->queue[k]);
        ++k;
    }
    memmove(l->queue, l->queue + k, (l->queued - k) * sizeof(l->queue[0]));
    memmove(l->queue_n, l->queue_n + k, (l->queued - k) * sizeof(l->queue_n[0]));
    l->queued -= k;
    return r;
}

int link_packet(struct link* l, unsigned control, unsigned seq, unsigned session, const unsigned char* p,
                       unsigned n)
{
    unsigned char* f = l->frame;
    const unsigned len = 9 + (n ? n + 1 : 0);
    if (len > sizeof(l->frame))
        return -1;
    f[0] = 0xff;
    f[1] = 0x5a;
    put16(f + 2, len);
    f[4] = (unsigned char)control;
    f[5] = (unsigned char)seq;
    f[6] = (unsigned char)l->last_rx;
    f[7] = (unsigned char)session;
    f[8] = csum(f, 8);
    if (n) {
        memcpy(f + 9, p, n);
        f[9 + n] = csum(p, n);
    }
    if (l->mode == IAP2_BLUETOOTH && n && control == 0x40) {   /* data: within the iPhone's window */
        unsigned char* c;
        if (l->queued == QUEUE || !(c = (unsigned char*)malloc(len))) {
            say("%s: send queue full", l->name);
            return -1;
        }
        memcpy(c, f, len);
        l->queue[l->queued] = c;
        l->queue_n[l->queued++] = len;
        return flush(l);
    }
    return wire(l, f, len);
}

int csm_send(struct link* l, unsigned id, const unsigned char* params, unsigned n)
{
    unsigned char* m = l->msg;
    unsigned off = 0;
    const unsigned chunk = l->peer_maxlen > 10 ? l->peer_maxlen - 10 : 1000;
    if (n + 6 > sizeof(l->msg))
        return -1;
    m[0] = 0x40;
    m[1] = 0x40;
    put16(m + 2, n + 6);
    put16(m + 4, id);
    memcpy(m + 6, params, n);
    say("%s: -> %04x (%u bytes)", l->name, id, n + 6);
    while (off < n + 6) {
        const unsigned k = n + 6 - off < chunk ? n + 6 - off : chunk;
        l->sent_seq = (l->sent_seq + 1) & 0xff;
        if (link_packet(l, 0x40, l->sent_seq, CONTROL, m + off, k))
            return -1;
        off += k;
    }
    return 0;
}
