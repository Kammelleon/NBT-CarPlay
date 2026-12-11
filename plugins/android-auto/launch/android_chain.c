/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* the start of an Android Auto session and its video chain */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include "plugins/android-auto/launch/android_chain.h"
#include "core/supervisor/child.h"
#include "core/base/clock.h"
#include "core/supervisor/journal.h"
#include "core/supervisor/log_guard.h"
#include "core/supervisor/phone_usb.h"
#include "core/supervisor/decoder.h"
#include "core/supervisor/runtime.h"
#include "core/supervisor/status.h"
#include "core/supervisor/stop.h"

/* read and discard everything currently in a non-blocking descriptor */
void fifo_drain(int fd)
{
    char b[65536];
    while (read(fd, b, sizeof(b)) > 0) {
    }
}

/* center800: nbt_hwvideo hides the iDrive HMI window while Android Auto is in front; it is shown again after
 * nbt_hwvideo ended, also after a crash or SIGKILL of it */
void hmi_visible(void)
{
    int r = system("LD_LIBRARY_PATH=/opt/sys/lib:/lib:/usr/lib ./nbt_hwvideo --hmi-visible >/dev/null 2>&1");
    (void)r;
}

/* a new Android Auto session: its count, journal line and the stock player's leftovers */
void android_start(Service* s)
{
    status_report("connecting", s->session);
    ++s->attempts;
    ++s->session;
    s->sess_bus = s->bus;
    s->sess_device = s->device;
    status_report("starting_decoder", s->session);
    journal_add("session %u start kind=android bus=%d dev=%d", s->session, s->bus, s->device);
    old_logs(s->session);
    status_step("Android Auto: starting the picture decoder");
    fifo_drain(s->guard);
    /* no leftover client of the shared io-nme from an earlier, abruptly ended session (only our own NmeCmdLine copy
     * exists: the stock player works through mme/io-media-cinemo, never NmeCmdLine) */
    if (s->hw) {
        int r = system("slay -f -Q -s TERM NmeCmdLine >/dev/null 2>&1");
        (void)r;
        usleep(500000);
        r = system("slay -f -Q -s KILL NmeCmdLine >/dev/null 2>&1");
        (void)r;
    }
    if (found_aoa == AOA_PRODUCT_ACCESSORY_ADB)
        setenv("NBT_AOA_PRODUCT", "2d01", 1);
    else
        unsetenv("NBT_AOA_PRODUCT");
}

/* hardware video: nbt_hwvideo shows the video window in front of iDrive */
static void start_hwvideo(Service* s)
{
    char* args[] = {"./nbt_hwvideo", "--rows", "480", s->center ? "--viewport" : 0,
                    s->right ? "0,0,800,480" : "240,0,800,480", s->right ? "--keep-hmi" : 0, 0};
    char hwname[40];
    snprintf(hwname, sizeof(hwname), "hwvideo-%u.log", s->session);
    spawn_with_libraries(&s->hwv, SYSTEM_LIBRARY_PATH, args, hwname);
}

/* the old video chain: fifo_http, the frame writer and decode_runner, nbt_hwvideo in hardware mode */
static void legacy_chain(Service* s)
{
    unlink("http.ready");
    {
        char* args[] = {"./fifo_http", "annexb.fifo", "http.ready", 0};
        s->http = child_spawn(args, 0, 0);
    }
    if (s->hw) {
        /* hardware mode: nothing between decoder and screen */
    } else if (s->wal)
        s->frames = child_spawn(s->wargv, "raw.fifo", "present.log");
    else {
        char* args[] = {"./native_frames", "--seconds", "0", "--fps", "3", 0};
        s->frames = child_spawn(args, "raw.fifo", "frames.log");
    }
    {
        char* args[] = {"./decode_runner", "0", RUNTIME_DIR "/NmeCmdLine", "http://127.0.0.1:18765/live.h264",
                        s->hw ? ((s->center || s->ana) ? "screencenter" : s->res720 ? "screen720" : "screen")
                           : RUNTIME_DIR "/raw.fifo",
                        0};
        char decname[40];
        snprintf(decname, sizeof(decname), "decoder-%u.log", s->session);
        s->decoder = child_spawn(args, 0, decname);
    }
    /* wait up to 10 s until the player is connected to fifo_http */
    {
        long long limit = clock_ms() + 10000;
        while (!stopping && access("http.ready", F_OK) && child_alive(&s->http) && child_alive(&s->decoder) &&
               clock_ms() < limit)
            usleep(100000);
    }
    /* the decoder already crops to the content rows (-vr), so the window is the plain 800x480 output;
     * viewport x,y,w,h on the 1280x480 display: centred (240,0) or left edge (0,0, iDrive stays visible) */
    if (s->hw && !stopping)
        start_hwvideo(s);
}

void android_video_chain(Service* s)
{
    if (s->dmode) {
        /* nbt_decoder reads the FIFO itself and creates http.ready when it waits for a writer; it is started
         * once and kept, because starting and killing it per session froze the iDrive display */
        decoder_ready(&s->ndec, s->ndargv, s->session);
    } else if (!s->live)
        legacy_chain(s);
}
