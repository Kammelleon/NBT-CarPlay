/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: iAP2: identification, authentication with the car's chip, CarPlay start. */

/* Copyright (C) 2026 Valentin Radu */
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "plugins/carplay/carplay.h"
#include "core/contract/ram3_audio.h"
#include "core/contract/ram3_package.h"
#include "core/contract/ram3_phone.h"
#include "plugins/carplay/link/iap2/session.h"

static void csm_in(struct link* l, const unsigned char* b, unsigned n)
{
    if (n > sizeof(l->csm) - l->csmn)
        l->csmn = 0;
    memcpy(l->csm + l->csmn, b, n);
    l->csmn += n;
    for (;;) {
        unsigned skip = 0, len;
        while (skip + 1 < l->csmn && !(l->csm[skip] == 0x40 && l->csm[skip + 1] == 0x40))
            ++skip;
        if (skip) {
            memmove(l->csm, l->csm + skip, l->csmn - skip);
            l->csmn -= skip;
        }
        if (l->csmn < 6)
            return;
        len = get16(l->csm + 2);
        if (len < 6) {
            memmove(l->csm, l->csm + 1, --l->csmn);
            continue;
        }
        if (l->csmn < len)
            return;
        on_message(l, get16(l->csm + 4), l->csm + 6, len - 6);
        memmove(l->csm, l->csm + len, l->csmn - len);
        l->csmn -= len;
    }
}

static int send_syn(struct link* l)
{
    static const unsigned char wired[19] = {1, 4, 0xff, 0xff, 0, 0, 0, 0, 0, 0, 10, 0, 2, 11, 2, 1, 12, 1, 2};
    static const unsigned char bt[19] = {1, 4, 0xff, 0xff, 0x0f, 0xa0, 0x01, 0xf4, 4, 3, 10, 0, 2, 11, 2, 1, 12, 1, 2};
    l->syn_sent++;
    l->syn_at = ms_now();
    return link_packet(l, 0x80, l->sent_seq, 0, l->mode == IAP2_BLUETOOTH ? bt : wired, 19);
}

/* up to the next frame start (ff 5a); the iPhone's markers on the way are noted */
static void skip_to_frame(struct link* l)
{
    unsigned skip = 0;
    while (skip + 1 < l->inn && !(l->in[skip] == 0xff && l->in[skip + 1] == 0x5a)) {
        if (l->in[skip] == 0xff && skip + 6 <= l->inn && l->in[skip + 1] == 0x55) {
            skip += 6;   /* the iPhone's marker */
            if (!l->marker_seen) {
                l->marker_seen = 1;
                say("%s: the iPhone's marker", l->name);
                if (l->mode == IAP2_BLUETOOTH && !l->syn_sent)
                    send_syn(l);
            }
            continue;
        }
        ++skip;
    }
    if (skip) {
        memmove(l->in, l->in + skip, l->inn - skip);
        l->inn -= skip;
    }
}

static void syn_in(struct link* l, unsigned seq, const unsigned char* pl, unsigned pn)
{
    if (pn >= 10) {
        l->peer_window = pl[1] ? pl[1] : 1;
        l->peer_maxlen = get16(pl + 2);
        l->peer_acks = pl[9];
        say("%s: the iPhone's link: %u outstanding, %u bytes, retransmission %u ms, acknowledgement %u ms, "
            "%u cumulative", l->name, pl[1], l->peer_maxlen, get16(pl + 4), get16(pl + 6), pl[9]);
    }
    l->last_rx = seq;
    l->synced = 1;
    link_packet(l, 0x40, l->sent_seq, 0, 0, 0);
}

static void link_up(struct link* l)
{
    l->normal = 1;
    say("%s: link up", l->name);
    cp_phase(PH_IAP2_LINK);
    cp_step(STEP_IDENTIFY, l->mode == IAP2_WIRED ? "CarPlay: the iPhone is checking the car"
                                                 : "CarPlay: identification and authentication");
}

static void data_in(struct link* l, unsigned seq, unsigned session, const unsigned char* pl, unsigned pn)
{
    if (seq == ((l->last_rx + 1) & 0xff)) {
        l->last_rx = seq;
        if (session == CONTROL)
            csm_in(l, pl, pn);
    } else if (!l->skipped++)   /* diagnostic: the first one said, all counted (iap2_run's last lines) */
        say("%s: packet %u is not the next one (%u expected): dropped, as every such packet", l->name, seq,
            (l->last_rx + 1) & 0xff);
    if (l->peer_acks)
        link_packet(l, 0x40, l->sent_seq, 0, 0, 0);
}

/* a frame with good checksums that is not a reset */
static void frame_in(struct link* l, unsigned control, unsigned seq, unsigned session, const unsigned char* pl,
                     unsigned pn)
{
    if (control & 0x80)
        syn_in(l, seq, pl, pn);
    if (control & 0x40) {
        l->acked = l->in[6];
        if (l->queued)
            flush(l);
    }
    if ((control & 0x40) && !l->normal && l->synced)
        link_up(l);
    if (control == 0x40 && pn)
        data_in(l, seq, session, pl, pn);
}

static void link_in(struct link* l)
{
    for (;;) {
        unsigned len, control, seq, session, pn;
        const unsigned char* pl;
        skip_to_frame(l);
        if (l->inn < 9)
            return;
        if (csum(l->in, 8) != l->in[8]) {
            memmove(l->in, l->in + 1, --l->inn);
            continue;
        }
        len = get16(l->in + 2);
        control = l->in[4];
        seq = l->in[5];
        session = l->in[7];
        if (len < 9) {
            memmove(l->in, l->in + 1, --l->inn);
            continue;
        }
        if (l->inn < len)
            return;
        pl = l->in + 9;
        pn = len > 9 ? len - 10 : 0;
        if (len > 9 && csum(pl, pn) != pl[pn])
            say("%s: packet %u with a bad payload checksum (ignored)", l->name, seq);
        else if (control & 0x10) {
            say("%s: the iPhone reset the link", l->name);
            end_reason(l, CP_R_IAP2_RESET);
            l->failed = 1;
        } else
            frame_in(l, control, seq, session, pl, pn);
        memmove(l->in, l->in + len, l->inn - len);
        l->inn -= len;
    }
}

static const unsigned char marker[6] = {0xff, 0x55, 0x02, 0x00, 0xee, 0x10};

static void link_init(struct link* l, const struct iap2_io* io, const struct iap2_carplay* cp, int mode, long long t0)
{
    l->io = io;
    l->cp = cp;
    l->mode = mode;
    l->name = mode == IAP2_BLUETOOTH ? "iap2-bt" : mode == IAP2_TUNNEL ? "iap2-tunnel" : "iap2";
    /* the tunnel's comes after the screen: not shown (cp_step). Wired: the text of the stage before it again, which
     * also takes the "Trust" question off the page once it was answered */
    cp_step(STEP_LINK, mode == IAP2_WIRED ? "CarPlay: connecting to the iPhone" : "CarPlay: iAP2 link");
    l->sent_seq = l->wire_seq = l->acked = 99;
    l->peer_window = 1;
    l->marker_at = t0;
}

/* the timed work after each read: 1 = no identification within 60 s (the link ends), 0 = go on */
static int link_timers(struct link* l, int mode, long long now, long long t0)
{
    commands(l);
    /* nbt_cluster shows the guidance only while nav.state is younger than 15 s; the iPhone sends nothing while
     * nothing changes (standing at a light), so the file is written again every 5 s */
    if (GUIDING && ms_now() - g_rg.written > 5000)
        nav_write();
    if (l->lists_at && now >= l->lists_at) {
        l->lists_at = 0;
        if (!l->lists_seen) {
            say("%s: no ListUpdate yet: StartListUpdates again", l->name);
            start_lists(l);
        }
    }
    if (mode == IAP2_BLUETOOTH && !l->marker_seen && now - l->marker_at >= 1000) {
        l->marker_at = now;
        wire(l, marker, sizeof(marker));
    }
    if (!l->synced && l->syn_sent && l->syn_sent < 10 &&
        now - l->syn_at > (mode == IAP2_BLUETOOTH ? 1000 : 5000)) {
        send_syn(l);
        say("%s: SYN again", l->name);
    }
    if (mode != IAP2_TUNNEL)   /* the main thread's loop: a session that stands still says so (only a line) */
        cp_stuck(now);
    if (!l->identified && now - t0 > 60000) {
        say("%s: no identification within 60 s", l->name);
        end_reason(l, CP_R_IAP2_TIMEOUT);
        return 1;
    }
    return 0;
}

/* the link's last lines; a wired or tunnel session also clears what it showed */
static void link_over(const struct link* l, int mode)
{
    if (l->skipped)
        say("%s: %u packets were not the next one in sequence and were dropped", l->name, l->skipped);
    say("%s: over (identification %s, authentication %s, %d CarPlay start(s))", l->name,
        l->identified ? "accepted" : "not accepted", l->authenticated ? "succeeded" : "not succeeded",
        l->carplay_sent);
    if (mode != IAP2_BLUETOOTH) {
        flag_clear(RAM3_MEDIA);
        unlink(NAV_STATE);
        flag_clear(RAM3_CP_NOWPLAYING);
        flag_clear(RAM3_CP_SIGNAL);
        flag_clear(RAM3_CP_CALL);
        flag_clear(RAM3_CP_RECENTS);
        flag_clear(RAM3_CP_FAVOURITES);
        memset(&g_rec, 0, sizeof(g_rec));
        memset(&g_fav, 0, sizeof(g_fav));
        g_np.written[0] = 0;
    }
}

int iap2_run(const struct iap2_io* io, const struct iap2_carplay* cp, int mode)
{
    struct link* l = (struct link*)calloc(1, sizeof(struct link));
    const long long t0 = ms_now();
    int r;
    if (!l) {
        say("iap2: no memory for the link");
        if (mode == IAP2_WIRED)
            cp_fail(CP_R_IAP2_LINK_ENDED);
        return -1;
    }
    link_init(l, io, cp, mode, t0);
    if (wire(l, marker, sizeof(marker)) || (mode != IAP2_BLUETOOTH && send_syn(l))) {
        say("%s: the marker or the SYN could not be written: no link", l->name);
        end_reason(l, CP_R_IAP2_LINK_ENDED);
        free(l);
        return -1;
    }
    while (!g_stop && !l->failed && !usb_gone()) {
        unsigned char b[16384];
        const int n = io->read(io->ctx, b, sizeof(b), 300);
        const long long now = ms_now();
        if (n < 0) {
            say("%s: the connection ended", l->name);
            end_reason(l, CP_R_IAP2_LINK_ENDED);
            break;
        }
        if (n > 0) {
            if ((unsigned)n > sizeof(l->in) - l->inn)
                l->inn = 0;
            memcpy(l->in + l->inn, b, (unsigned)n);
            l->inn += (unsigned)n;
            link_in(l);
        }
        if (link_timers(l, mode, now, t0))
            break;
    }
    link_over(l, mode);
    r = l->authenticated ? 0 : -1;
    while (l->queued)
        free(l->queue[--l->queued]);
    free(l);
    return r;
}
