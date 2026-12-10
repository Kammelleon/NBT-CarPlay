/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: lockdown: the USB multiplexor and its TCP connections. */

/* Copyright (C) 2026 Valentin Radu */
#include <errno.h>
#include <string.h>
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/link/lockdown/lockdown.h"
#include "plugins/carplay/usb/usb.h"
#include "plugins/carplay/link/lockdown/session.h"

struct mux_state g_mux;

struct tcpc g_tc[3];

int mux_send_raw(const unsigned char* data, unsigned n)
{
    unsigned actual = 0;
    const int rc = usb_xfer(&g_mux.u->mux_out, (void*)data, n, 2000, &actual);
    if (rc || actual != n) {
        say("mux: send of %u bytes failed (%d, %u sent)", n, rc, actual);
        return -1;
    }
    return 0;
}

int mux_send(unsigned protocol, const unsigned char* payload, unsigned n)
{
    static unsigned char f[16 + 16384];
    if (n > 16384 - 16)
        return -1;
    put32(f, protocol);
    put32(f + 4, 16 + n);
    put32(f + 8, 0xfeedfaceu);
    put16(f + 12, g_mux.seq);
    put16(f + 14, g_mux.ack);
    memcpy(f + 16, payload, n);
    g_mux.seq = (g_mux.seq + 1) & 0xffff;
    return mux_send_raw(f, 16 + n);
}

/* a whole frame from what was received: 1 = into f, 0 = not complete yet, -1 = a bad length */
static int frame_from_buffer(unsigned char* f, unsigned* n)
{
    if (g_mux.rxn >= 8) {
        const unsigned len = get32(g_mux.rx + 4);
        if (len < 8 || len > sizeof(g_mux.rx)) {
            say("mux: bad frame length %u", len);
            cp_fail(CP_R_MUX_BAD_DATA);
            return -1;
        }
        if (g_mux.rxn >= len) {
            memcpy(f, g_mux.rx, len);
            *n = len;
            memmove(g_mux.rx, g_mux.rx + len, g_mux.rxn - len);
            g_mux.rxn -= len;
            if (len >= 16)
                g_mux.ack = get16(f + 12);
            return 1;
        }
    }
    return 0;
}

/* one whole frame into f within ms: 1 = a frame, 0 = none, -1 = failed */
int mux_frame(unsigned char* f, unsigned* n, unsigned ms)
{
    const long long until = ms_now() + ms;
    static unsigned char b[16384];
    for (;;) {
        unsigned actual = 0;
        long long left;
        int rc;
        const int got = frame_from_buffer(f, n);
        if (got)
            return got;
        left = until - ms_now();
        if (left <= 0)
            return 0;
        if (usb_gone())
            return -1;
        rc = usb_xfer(&g_mux.u->mux_in, b, sizeof(b), left < 200 ? 200 : left > 1000 ? 1000 : (unsigned)left, &actual);
        if (!actual) {
            if (g_mux.u->mux_in.errs && g_mux.u->mux_in.err_status != g_mux.err_said) {
                g_mux.err_said = g_mux.u->mux_in.err_status;
                say("mux: a read ended with status %08x and no data (%u such reads so far): taken as nothing received",
                    g_mux.u->mux_in.err_status, g_mux.u->mux_in.errs);
            }
            if (rc == 0 || rc == ETIMEDOUT)
                continue;
            say("mux: read failed (%d)", rc);
            cp_fail(CP_R_MUX_READ_ERROR);
            return -1;
        }
        if (actual > sizeof(g_mux.rx) - g_mux.rxn) {
            say("mux: %u bytes more than the receive buffer holds (%u in it)", actual, g_mux.rxn);
            cp_fail(CP_R_MUX_BAD_DATA);
            return -1;
        }
        memcpy(g_mux.rx + g_mux.rxn, b, actual);
        g_mux.rxn += actual;
    }
}

int mux_tcp_send(struct tcpc* c, unsigned flags, const unsigned char* payload, unsigned n)
{
    static unsigned char t[20 + 16000];
    if (n > 16000)
        return -1;
    memset(t, 0, 20);
    put16(t, c->sport);
    put16(t + 2, c->dport);
    put32(t + 4, c->tseq);
    put32(t + 8, c->tack);
    t[12] = 0x50;
    t[13] = (unsigned char)flags;
    put16(t + 14, 512);
    if (n)
        memcpy(t + 20, payload, n);
    if (mux_send(MUX_TCP, t, 20 + n))
        return -1;
    c->tseq += n;
    return 0;
}

/* a segment's data (len bytes after its header of hl) and its FIN, each acknowledged */
static void tcp_segment_in(struct tcpc* c, const unsigned char* t, unsigned hl, unsigned len, unsigned flags)
{
    if (len) {
        if (len > sizeof(c->data) - c->datan) {
            say("tcp %u: receive buffer full", c->dport);
            c->closed = 2;
            return;
        }
        memcpy(c->data + c->datan, t + hl, len);
        c->datan += len;
        c->tack += len;
        mux_tcp_send(c, TCP_ACK, 0, 0);
    }
    if (flags & TCP_FIN) {
        c->tack += 1;
        mux_tcp_send(c, TCP_ACK, 0, 0);
        c->closed = 1;
    }
}

/* one frame to its connection: 1 = a frame, 0 = none, -1 = the multiplexor failed */
int mux_tcp_poll(unsigned ms)
{
    static unsigned char f[70000];
    unsigned n, k;
    const int r = mux_frame(f, &n, ms);
    const unsigned char* t;
    unsigned hl, flags, port;
    struct tcpc* c = 0;
    if (r <= 0)
        return r;
    if (get32(f) != MUX_TCP || n < 16 + 20)
        return 1;
    t = f + 16;
    hl = (t[12] >> 4) * 4u;
    flags = t[13];
    port = get16(t + 2);
    for (k = 0; k < sizeof(g_tc) / sizeof(g_tc[0]); ++k)
        if (g_tc[k].sport == port && !g_tc[k].closed)
            c = &g_tc[k];
    if (!c || hl < 20 || 16 + hl > n)
        return 1;
    if (flags & TCP_RST) {
        say("tcp %u: reset by the iPhone", c->dport);
        c->closed = 2;
        return 1;
    }
    if ((flags & (TCP_SYN | TCP_ACK)) == (TCP_SYN | TCP_ACK)) {
        c->tseq += 1;
        c->tack = get32(t + 4) + 1;
        c->connected = 1;
        mux_tcp_send(c, TCP_ACK, 0, 0);
        return 1;
    }
    tcp_segment_in(c, t, hl, n - 16 - hl, flags);
    return 1;
}

struct tcpc* mux_tcp_open(unsigned slot, unsigned port)
{
    struct tcpc* c = &g_tc[slot];
    long long until;
    const long long began = ms_now();
    memset(c, 0, sizeof(*c));
    c->sport = g_mux.next_port++;
    c->dport = port;
    if (mux_tcp_send(c, TCP_SYN, 0, 0)) {
        say("tcp: port %u: the connection request could not be sent", port);
        cp_fail(CP_R_MUX_WRITE_ERROR);
        return 0;
    }
    until = ms_now() + 5000;
    while (!c->connected && !c->closed && ms_now() < until)
        if (mux_tcp_poll(200) < 0) {
            say("tcp: port %u: the multiplexor failed %lld ms after the connection request", port, ms_now() - began);
            return 0;
        }
    if (!c->connected) {
        /* diagnostic: how long it took, and whether the multiplexor's reads failed meanwhile (see mux_frame) */
        say("tcp: port %u %s (after %lld ms; multiplexor reads that ended with an error status: %u)", port,
            c->closed ? "refused" : "did not answer", ms_now() - began, g_mux.u->mux_in.errs);
        cp_fail(c->closed ? CP_R_TCP_REFUSED : CP_R_TCP_NO_ANSWER);
        c->closed = 2;
        return 0;
    }
    return c;
}

void mux_tcp_close(struct tcpc* c)
{
    if (c && c->connected && !c->closed)
        mux_tcp_send(c, TCP_FIN | TCP_ACK, 0, 0);
    if (c)
        c->closed = 1;
}

int mux_tcp_take(struct tcpc* c, unsigned char* out, unsigned n, unsigned ms)
{
    const long long until = ms_now() + ms;
    while (c->datan < n && !c->closed && ms_now() < until)
        if (mux_tcp_poll(200) < 0)
            return -1;
    if (c->datan < n)
        return -1;
    memcpy(out, c->data, n);
    memmove(c->data, c->data + n, c->datan - n);
    c->datan -= n;
    return 0;
}
