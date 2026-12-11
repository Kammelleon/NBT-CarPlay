/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* a CarPlay session: nbt_decoder ready, nbt_carplay until it ends, the count of early runs */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include "plugins/carplay/launch/carplay_session.h"
#include "core/supervisor/car_config.h"
#include "core/supervisor/child.h"
#include "core/base/clock.h"
#include "core/supervisor/decoder.h"
#include "core/supervisor/ended.h"
#include "core/supervisor/journal.h"
#include "core/supervisor/log_guard.h"
#include "core/supervisor/phone_ignored.h"
#include "core/supervisor/phone_usb.h"
#include "core/supervisor/status.h"
#include "core/supervisor/stop.h"
#include "core/contract/ram3_audio.h"
#include "core/contract/ram3_phone.h"

/* nbt_carplay's command line: the board's --wireless, and the decoder mode's shape and frame rate */
static void carplay_args(Service* s, char** args)
{
    int na = 0;
    args[na++] = "./nbt_carplay";
    if (s->type == PHONE_BRIDGE)   /* waits for iPhones over the board, one session per run */
        args[na++] = "--wireless";
    if (!s->dmode_sharp) {   /* split800 / decoder.800: match Android Auto's 800x480 stream */
        args[na++] = "--size";
        args[na++] = "800x480";
    }
    if (!s->dmode_want60) {
        args[na++] = "--fps";
        args[na++] = "30";
    }
    args[na] = 0;
}

/* a new session: nbt_decoder ready, then nbt_carplay started; 0 = nbt_decoder was not ready */
static int carplay_start(Service* s, const char* kind, char* cpname, size_t size)
{
    char* args[8];
    ++s->session;
    status_report("starting_decoder", s->session);
    journal_add("session %u start kind=%s bus=%d dev=%d", s->session, kind, s->bus, s->device);
    old_logs(s->session);
    status_step(s->type == PHONE_BRIDGE ? "Wireless: starting the picture decoder"
                              : "iPhone found: starting the picture decoder");
    if (!decoder_ready(&s->ndec, s->ndargv, s->session)) {
        journal_add("session %u end kind=%s not started: nbt_decoder not ready", s->session, kind);
        status_report("connecting", s->session);
        sleep(2);
        return 0;
    }
    snprintf(cpname, size, "carplay-%u.log", s->session);
    carplay_args(s, args);
    unlink(RAM3_MEDIA);
    unlink(RAM3_NOWPLAYING);   /* an Android Auto session's title (nbt_knob's track list) */
    drive_side();
    setenv("LD_LIBRARY_PATH", SYSTEM_LIBRARY_PATH, 1);
    /* nbt_carplay goes on */
    status_step(s->type == PHONE_BRIDGE ? "Wireless: starting CarPlay" : "CarPlay: starting");
    s->carplay = child_spawn(args, 0, cpname);
    setenv("LD_LIBRARY_PATH", CINEMO_LIBRARY_PATH, 1);
    status_report("running", s->session);
    return 1;
}

/* until nbt_carplay or nbt_decoder ends; the run's length in ms */
static long long carplay_run(Service* s)
{
    long long began, ran;
    began = clock_ms();
    while (!stopping && child_alive(&s->carplay) && child_alive(&s->ndec)) {
        usleep(200000);
        keep_reported(s->session);
    }
    status_report("draining", s->session);
    child_end(&s->carplay);
    unlink(RAM3_BT_OFF);   /* nbt_knob: the NBT's Bluetooth audio for this iPhone back on */
    unlink(RAM3_PHONECALL);
    /* the run's length is taken before the journal's reads and writes, which must not turn an early run into
     * a good one */
    ran = clock_ms() - began;
    return ran;
}

/* the count of early runs: after three in a row the iPhone is left alone until it is unplugged */
static void carplay_early_runs(Service* s, long long ran)
{
    /* every run's length and what the count below does with it; a run under 60 s counts as early */
    printf("[native] nbt_carplay session %u ended after %lld ms (early runs so far: %d)\n", s->session,
           ran, ran >= 60000 ? 0 : s->carplay_failures + 1);
    if (ran >= 60000)
        s->carplay_failures = 0;
    else if (++s->carplay_failures >= 3) {
        printf("[native] nbt_carplay ended early 3 times: the iPhone is left alone until it is unplugged\n");
        if (find_phone(&s->bus, &s->device) == PHONE_CARPLAY) {   /* its address after the CarPlay re-connect */
            ignore_dev(s->bus, s->device, found_v, found_p);
            printf("[native] left alone: the device at bus %d address %d\n", s->bus, s->device);
            journal_add("iphone left alone until unplugged: 3 early runs, bus=%d dev=%d", s->bus, s->device);
        }
        else {
            printf("[native] not left alone: no single iPhone found just now\n");
            journal_add("iphone not left alone after 3 early runs: no single iPhone found just now");
        }
        s->carplay_failures = 0;
    }
}

/* an iPhone: nbt_carplay does everything itself (USB, pairing, iAP2, AirPlay) and writes the picture into
 * annexb.fifo; after three short runs in a row the iPhone is left alone until it is unplugged */
void carplay_session(Service* s)
{
    char cpname[40];
    long long ran;
    const char* kind = s->type == PHONE_BRIDGE ? "carplay-wireless" : "carplay";   /* for the journal */
    if (!carplay_start(s, kind, cpname, sizeof(cpname)))
        return;
    ran = carplay_run(s);
    session_end_noted(s->session, kind, ran, &s->carplay, cpname);
    ended_noted(&s->ndec, "nbt_decoder");   /* if it ended under the session */
    if (s->type == PHONE_BRIDGE) {
        if (!stopping)
            sleep(2);
        return;
    }
    carplay_early_runs(s, ran);
    if (!stopping)
        sleep(2);
}
