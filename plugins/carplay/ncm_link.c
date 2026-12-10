/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the NCM link to the iPhone: frames out, frames in, notifications. */

/* Copyright (C) 2026 Valentin Radu
 * (license and the section 7 permission for the head unit's libraries: NOTICE.md, "GPLv3 parts") */
#include <errno.h>
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/usb/usb.h"
#include "plugins/carplay/program.h"

struct usb g_usb;

static unsigned long long g_send_errors;

int ncm_send(void* ctx, const unsigned char* block, unsigned n)
{
    unsigned actual = 0;
    const int rc = usb_xfer(&g_usb.ncm_out, (void*)block, n, 1000, &actual);
    (void)ctx;
    if (rc || actual != n) {
        if (++g_send_errors <= 5)
            say("ncm: send of %u bytes: result %d, status %08x, %u sent", n, rc, g_usb.ncm_out.status, actual);
        return -1;
    }
    return 0;
}

/* NCM in, with what the transfers end with */
void* ncm_rx(void* arg)
{
    static unsigned char b[65536];
    unsigned long long reads = 0, empty = 0, bytes = 0, fin, fout;
    unsigned last_status = 0, logged = 0;
    long long next = ms_now() + 10000;
    (void)arg;
    while (!g_stop && !usb_gone()) {
        unsigned actual = 0;
        const int rc = usb_xfer(&g_usb.ncm_in, b, g_usb.ntb_in + 2048, 1000, &actual);
        if (actual) {
            if (!reads++)
                hexdump("ncm: first transfer in", b, actual < 48 ? actual : 48);
            bytes += actual;
            ncm_input(b, actual);
        } else {
            ++empty;
            if (g_usb.ncm_in.status != last_status && logged < 8) {
                ++logged;
                say("ncm: read ended without data: result %d, status %08x", rc, g_usb.ncm_in.status);
            }
            last_status = g_usb.ncm_in.status;
            if (rc && rc != ETIMEDOUT)
                sleep_ms(100);
        }
        if (ms_now() >= next) {
            next = ms_now() + 10000;
            ncm_counts(&fin, &fout);
            say("ncm: %llu transfers in (%llu bytes), %llu empty, frames %llu in / %llu out, %llu send errors", reads,
                bytes, empty, fin, fout, g_send_errors);
            if (ncm_dropped())
                say("ncm: %llu frames or blocks in dropped so far (size, no buffer, lwIP's input, a bad frame table)",
                    ncm_dropped());
        }
    }
    return 0;
}

void* ncm_notify(void* arg)
{
    unsigned char b[64];
    unsigned n = 0;
    (void)arg;
    while (!g_stop && !usb_gone()) {
        unsigned actual = 0;
        const int rc = usb_xfer(&g_usb.ncm_int, b, sizeof(b), 1000, &actual);
        if (actual && n++ < 10)
            hexdump("ncm: notification", b, actual);
        else if (!actual && rc && rc != ETIMEDOUT)
            sleep_ms(500);
    }
    return 0;
}
