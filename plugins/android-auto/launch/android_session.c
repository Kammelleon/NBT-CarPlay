/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* an Android Auto session from its start to the checks after its end */
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

#include "plugins/android-auto/launch/android_session.h"
#include "plugins/android-auto/launch/android_capture.h"
#include "plugins/android-auto/launch/android_chain.h"
#include "plugins/android-auto/launch/android_usb.h"
#include "core/supervisor/child.h"
#include "core/base/clock.h"
#include "core/supervisor/ended.h"
#include "core/supervisor/phone_usb.h"
#include "core/supervisor/status.h"
#include "core/supervisor/stop.h"

static void android_teardown(Service* s)
{
    /* tear the chain down, video window first, so iDrive is visible again */
    status_report("draining", s->session);
    child_end(&s->hwv);
    if (s->center)
        hmi_visible();
    child_end(&s->capture);
    if (!s->live)
        child_end(&s->http);
    {
        long long limit = clock_ms() + 3000;
        while (child_alive(&s->decoder) && clock_ms() < limit)
            usleep(20000);
    }
    child_end(&s->decoder);
    {
        long long limit = clock_ms() + 2000;
        while (child_alive(&s->frames) && clock_ms() < limit)
            usleep(20000);
    }
    child_end(&s->frames);
    fifo_drain(s->guard);
    if (!s->live && !s->dmode)
        unlink("http.ready");
    /* Clear only the FIFO bytes left by this completed session (live mode: nbt_live_file owns the FIFO reader;
     * decoder mode: nbt_decoder keeps reading it). */
    if (!s->live && !s->dmode) {
        int fd = open("annexb.fifo", O_RDONLY | O_NONBLOCK);
        if (fd >= 0) {
            fifo_drain(fd);
            close(fd);
        }
    }
}

static void android_noted(Service* s)
{
    /* journal, once the chain is down: the session's program, then every other program that ended with it */
    session_end_noted(s->session, "android", clock_ms() - s->capture_began, &s->capture, 0);
    ended_noted(&s->hwv, "nbt_hwvideo");
    ended_noted(&s->http, s->live ? "nbt_live_file" : "fifo_http");
    ended_noted(&s->decoder, "decode_runner");
    ended_noted(&s->frames, s->wal ? "nbt_wal_present" : "native_frames");
    ended_noted(&s->ndec, "nbt_decoder");
}

static void android_after(Service* s)
{
    /* a new DPI (reconnect) is no failed attempt: the phone, still in accessory mode, gets a USB reset, returns
     * in normal mode and the next session uses the new DPI; a device that left by itself returns alone */
    if (s->reconnect) {
        int b2 = -1, d2 = -1;
        s->reconnect = 0;
        s->attempts = s->resets = 0;
        if (find_phone(&b2, &d2) == PHONE_ACCESSORY && b2 == s->sess_bus && d2 == s->sess_device)
            reset_phone(s->sess_bus, s->sess_device, PHONE_ACCESSORY, 0);
        else
            printf("[native] reconnect: the device left the bus by itself, no USB reset\n");
    }
    /* a device that left the bus by itself (a wireless adapter drops off and comes back while it connects the
     * phone) is not a stuck phone: no USB reset and no "Reconnect the phone" */
    if (s->attempts > 0) {
        int b2 = -1, d2 = -1;
        if (find_phone(&b2, &d2) != PHONE_ACCESSORY || b2 != s->sess_bus || d2 != s->sess_device) {
            printf("[native] the device reconnected by itself after session %u: no USB reset\n", s->session);
            s->attempts = 0;
        }
    }
}

/* an Android phone in accessory mode: the video chain, the session, then the chain torn down */
void android_session(Service* s)
{
    android_start(s);
    android_video_chain(s);
    android_capture(s);
    android_teardown(s);
    android_noted(s);
    android_after(s);
    if (!stopping)
        sleep(2);
}
