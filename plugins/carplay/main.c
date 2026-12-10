/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: wired CarPlay on the NBT, one iPhone session (docs/CARPLAY.md). */

/* Copyright (C) 2026 Valentin Radu
 * (license and the section 7 permission for the head unit's libraries: NOTICE.md, "GPLv3 parts") */
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <psa/crypto.h>
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/link/lockdown/lockdown.h"
#include "plugins/carplay/calls/calls.h"
#include "plugins/carplay/usb/usb.h"
#include "plugins/carplay/program.h"
#include "plugins/carplay/options.h"

struct cp_options g_opt;
volatile int g_stop;

static volatile long long g_reached_at;
volatile int g_relay_up;   /* wireless: the board's relay is connected (an end of the AirPlay session ends us) */

void cp_reached(int step)
{
    if (g_opt.stop_after == step && !g_reached_at) {
        g_reached_at = ms_now();
        say("nbt_carplay: step reached; ending in %d s (--stop-after)", g_opt.seconds);
    }
}

static void* watch(void* arg)
{
    long long idle_since = 0;
    int seen = 0;
    (void)arg;
    while (!g_stop) {
        if (g_reached_at && ms_now() - g_reached_at >= g_opt.seconds * 1000LL) {
            say("nbt_carplay: --stop-after: done");
            cp_fail(CP_R_STOP_AFTER);
            g_stop = 1;
        }
        if (usb_gone())
            g_stop = 1;
        airplay_night_poll();
        audio_gain_poll();
        if (g_opt.wireless && g_relay_up && airplay_active() && screen_last_message() &&
            ms_now() - screen_last_message() > 10000) {   /* over Wi-Fi a vanished iPhone closes nothing */
            say("nbt_carplay: nothing from the iPhone for 10 s (out of range?): session over");
            cp_fail(CP_R_PHONE_SILENT);
            g_stop = 1;
        }
        if (g_opt.wireless && g_relay_up) {   /* the session is over 5 s after all AirPlay connections ended */
            if (airplay_open() || airplay_active()) {
                seen = 1;
                idle_since = 0;
            } else if (seen && !idle_since)
                idle_since = ms_now();
            else if (seen && ms_now() - idle_since > 5000) {
                say("nbt_carplay: the AirPlay session is over");
                cp_fail(CP_R_AIRPLAY_OVER);
                g_stop = 1;
            }
        }
        sleep_ms(50);
    }
    return 0;
}

static void stopped(int s)
{
    (void)s;
    cp_fail(CP_R_STOPPED);   /* a plain store, as g_stop */
    g_stop = 1;
}

/* the end of the program: the log's last line (carplay.h), then the exit status `was` (0, 1 or 2); the result is in the log
 * only, because other programs may look at the exit status */
static int over(int result, int was)
{
    cp_summary(result, cp_phase_now() >= PH_AIRPLAY_SETUP ? (long long)screen_frames() : -1);
    return was;
}

static int carkit_write(void* ctx, const unsigned char* b, unsigned n)
{
    return stream_write((struct stream*)ctx, b, n);
}

static int carkit_read(void* ctx, unsigned char* b, unsigned n, unsigned ms)
{
    return stream_read_some((struct stream*)ctx, b, n, ms);
}

static int usage(void)
{
    fprintf(stderr, "usage: nbt_carplay [--wireless] [--stop-after usb|iap2|net|airplay|video [--seconds N]] [--pcap FILE] "
                    "[--dump FILE] [--audio-dump DIR] [--no-audio] [--no-mic] [--size WxH] [--fps N] [--knob-invert] "
                    "[--state DIR] [--fifo PATH|none] [--input PATH]\n");
    return over(CP_R_USAGE, 2);
}

/* random numbers, the authentication chip and the watch thread: 0 = go on, else the exit status */
static int start_chip(void)
{
    pthread_t t;
    if (cp_random_init() || psa_crypto_init() != PSA_SUCCESS) {
        say("nbt_carplay: no random numbers");
        return over(CP_R_NO_RANDOM, 1);
    }
    cp_step(STEP_CHIP, g_opt.wireless ? "CarPlay: checking the authentication chip" : "CarPlay: starting");
    if (acp_open()) {
        say("nbt_carplay: the authentication chip does not answer");
        return over(CP_R_ACP_FAIL, 1);
    }
    cp_phase(PH_ACP);
    airplay_identity();
    if (pthread_create(&t, 0, watch, 0))
        return over(CP_R_NO_THREAD, 1);
    return 0;
}

/* USB, the NCM network and the AirPlay port: 0 = go on, else the exit status */
static int start_link(void)
{
    pthread_t t;
    cp_step(STEP_USB, g_opt.wireless ? "Wireless: connecting to the bridge board"
                                     : "CarPlay: waiting for the iPhone on USB");
    if (usb_open(&g_usb, 60))   /* every way out of it notes its reason (usb/usb.c) */
        return over(cp_cause(CP_R_UNKNOWN), 1);
    cp_phase(PH_USB_PIPES);
    if (g_opt.pcap)
        ncm_pcap(g_opt.pcap);
    /* this end and the next leave without usb_close() */
    if (net_init() || ncm_start(g_usb.mac, ncm_send, 0) || pthread_create(&t, 0, ncm_rx, 0))
        return over(CP_R_NCM_DOWN, 1);
    cp_phase(PH_NCM);
    if (g_usb.have_int)
        pthread_create(&t, 0, ncm_notify, 0);
    cp_reached(STOP_USB);
    if (airplay_start(AIRPLAY_PORT))
        return over(CP_R_AIRPLAY_NO_LISTEN, 1);
    return 0;
}

static void start_media(void)
{
    if (g_opt.audio)
        audio_start();
    if (g_opt.audio)
        tel_start();   /* the CarPlay-only call mode's call runtime (calls/calls.c) */
    input_start();
}

static void describe_session(struct iap2_carplay* cp, char* mac, size_t mac_size)
{
    snprintf(mac, mac_size, "%02x:%02x:%02x:%02x:%02x:%02x", g_usb.mac[0], g_usb.mac[1], g_usb.mac[2],
             g_usb.mac[3], g_usb.mac[4], g_usb.mac[5]);
    memset(cp, 0, sizeof(*cp));
    cp->address = ncm_address();
    cp->port = AIRPLAY_PORT;
    cp->mac = mac;
    cp->public_key = airplay_public_hex();
    cp->source_version = SOURCE_VERSION;
    cp->ncm_interface = g_usb.ncm_ctrl;
}

/* the session over the relay or the wired iAP2 link; 0 when it ended well */
static int run_session(struct iap2_carplay* cp)
{
    struct stream* carkit;
    int r = -1;
    if (!g_opt.wireless)
        cp_step(STEP_PAIRING, "CarPlay: connecting to the iPhone");   /* the question itself: link/lockdown/lockdown.c */
    if (g_opt.wireless) {
        r = g_stop ? 1 : wireless(cp);
        g_stop = 1;
        net_close(g_relay.s);
    } else if (!g_stop && !carkit_connect(&g_usb, &carkit)) {
        struct iap2_io io = {carkit_write, carkit_read, 0};
        io.ctx = carkit;
        r = iap2_run(&io, cp, IAP2_WIRED);
    }
    return r;
}

int main(int argc, char** argv)
{
    struct iap2_carplay cp;
    char mac[20];
    int r;
    setvbuf(stdout, 0, _IOLBF, 0);
    cp_begin();
    options_default();
    if (options_parse(argc, argv))
        return usage();
    {
        const char* bg = getenv("NBT_AA_BG_FOCUS");
        g_opt.pause_hidden = bg && !strcmp(bg, "1");
    }
    if (g_opt.fps < 15 || g_opt.fps > 60 || g_opt.seconds < 0)
        return usage();
    signal(SIGTERM, stopped);
    signal(SIGINT, stopped);
    signal(SIGPIPE, SIG_IGN);
    options_say();
    tel_init();   /* "Maintain Bluetooth" unticked: the CarPlay-only call mode (calls/calls.c); after the options (--wireless) */
    if ((r = start_chip()) || (r = start_link()))
        return r;
    start_media();
    describe_session(&cp, mac, sizeof(mac));
    r = run_session(&cp);
    g_stop = 1;
    carkit_close();
    tel_stop();
    audio_stop();
    usb_close(&g_usb);
    say("nbt_carplay: over");
    return over(cp_cause(CP_R_UNKNOWN), r ? 1 : 0);
}
