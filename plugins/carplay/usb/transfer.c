/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the iPhone on the car's USB port: transfers and closing. */

/* Copyright (C) 2026 Valentin Radu */
#include <errno.h>
#include <string.h>
#include <unistd.h>
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/util/util.h"
#include "plugins/carplay/usb/usb.h"
#include "plugins/carplay/usb/stack.h"

static void done(struct usbd_urb* urb, struct usbd_pipe* pipe, void* arg)
{
    struct usb_pipe* p = (struct usb_pipe*)arg;
    _Uint32t status = 0, actual = 0;
    (void)pipe;
    usbd_urb_status(urb, &status, &actual);
    pthread_mutex_lock(&p->m);
    p->status = (unsigned)status;
    p->actual = (unsigned)actual;
    p->done = 1;
    pthread_cond_broadcast(&p->c);
    pthread_mutex_unlock(&p->m);
}

static int wait_done(struct usb_pipe* p, unsigned ms)
{
    struct timespec t;
    int r = 0, d;
    /* CLOCK_MONOTONIC: the car sets its wall clock while running; against CLOCK_REALTIME a jump ended a healthy
     * transfer's wait at once or stretched it */
    deadline_mono(&t, ms);
    pthread_mutex_lock(&p->m);
    while (!p->done && (r == 0 || r == EINTR))
        r = pthread_cond_timedwait(&p->c, &p->m, &t);
    d = p->done;
    pthread_mutex_unlock(&p->m);
    return d;
}

static volatile int g_closing;

int usb_xfer(struct usb_pipe* p, void* data, unsigned n, unsigned ms, unsigned* actual)
{
    int rc = EOK;
    *actual = 0;
    if (n > p->size || g_closing || (g_gone && !p->pending))
        return EINVAL;
    /* diagnostic: only a write whose abort did not end (EIO below) leaves its pipe pending. The next write's data is
     * then not handed to the stack: the call waits for that earlier transfer and returns its result */
    if (p->pending && !p->in)
        say("usb: a write of %u bytes is not sent: the pipe's earlier transfer is still with the stack", n);
    if (!p->pending) {
        if (!p->in)
            memcpy(p->buf, data, n);
        p->done = 0;
        if (p->interrupt)
            usbd_setup_interrupt(p->urb, URB_DIR_IN | URB_SHORT_XFER_OK, p->buf, n);
        else
            usbd_setup_bulk(p->urb, p->in ? URB_DIR_IN | URB_SHORT_XFER_OK : URB_DIR_OUT, p->buf, n);
        rc = usbd_io(p->urb, p->pipe, done, p, USBD_TIME_INFINITY);
        if (rc != EOK)
            return rc;
        p->pending = 1;
    }
    if (!wait_done(p, ms)) {
        if (p->in)
            return ETIMEDOUT;   /* still with the stack: the next call waits for the same transfer */
        usbd_abort_pipe(p->pipe);
        if (!wait_done(p, 2000)) {   /* the stack still owns the buffer: no further transfer on this pipe */
            say("usb: a transfer did not end after its abort");
            return EIO;
        }
        rc = ETIMEDOUT;
    }
    p->pending = 0;
    *actual = p->actual;
    if (p->in && p->actual)
        memcpy(data, p->buf, p->actual);
    if (rc == EOK && p->status && !p->actual && p->in) {
        rc = ETIMEDOUT;   /* a read that ends with a status and nothing in it: as "nothing came" */
        if (p->status & 0x0a000000u) {   /* ended with an error or aborted: the callers try again at once */
            ++p->errs;   /* diagnostic: the caller cannot tell this from silence; counted, said by the readers */
            p->err_status = p->status;
            usleep(50000);
        }
    }
    return rc;
}

void usb_close(struct usb* u)
{
    struct usb_pipe* all[5];
    unsigned i, round, left = 0;
    all[0] = &u->mux_in;
    all[1] = &u->mux_out;
    all[2] = &u->ncm_in;
    all[3] = &u->ncm_out;
    all[4] = &u->ncm_int;
    g_closing = 1;   /* no new transfers */
    /* what is still with the stack is ended and waited for BEFORE the connection goes (see usb_xfer); twice, for a
     * reader that was handing a transfer over */
    for (round = 0; round < 2 && u->conn; ++round) {
        left = 0;
        for (i = 0; i < 5; ++i) {
            struct usb_pipe* p = all[i];
            if (!p->pipe || !p->pending || p->done)
                continue;
            usbd_abort_pipe(p->pipe);
            if (!wait_done(p, 2000))
                ++left;
        }
        usleep(100000);
    }
    if (left)   /* without timers in the stack nothing of ours is left behind in it either way */
        say("usb: %u transfer(s) did not end before the disconnect", left);
    if (u->mux_in.errs || u->ncm_in.errs || u->ncm_int.errs)   /* diagnostic: see usb_xfer */
        say("usb: reads that ended with an error status and no data: multiplexor %u (last %08x), NCM %u (last %08x), "
            "notifications %u (last %08x)", u->mux_in.errs, u->mux_in.err_status, u->ncm_in.errs,
            u->ncm_in.err_status, u->ncm_int.errs, u->ncm_int.err_status);
    if (u->conn)
        usbd_disconnect(u->conn);
    u->conn = 0;
}
