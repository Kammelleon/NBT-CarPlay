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
#include "core/contract/ram3_package.h"
#include "plugins/carplay/program.h"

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

static const char* steps[] = {"", "usb", "iap2", "net", "airplay", "video"};

static void set_defaults(void)
{
    g_opt.width = 1280;
    g_opt.height = 480;       /* native 1280x480; nbt_decoder reconfigures INvVideo in-place when switching with 1280x720 Android Auto */
    g_opt.view_height = 480;
    g_opt.fps = 60;
    g_opt.width_mm = 243;     /* 10.25 inch, 8:3 */
    g_opt.height_mm = 91;
    g_opt.seconds = 15;
    g_opt.state_dir = "/var/opt/hmi/data/rw/NbtAndroidAutoRT/carplay";
    g_opt.fifo = RAM3_ANNEXB_FIFO;
    g_opt.input = RAM3_INPUT_FIFO;
    g_opt.audio = g_opt.mic = 1;
    g_opt.media_out = getenv("NBT_AA_MEDIA_OUT") ? getenv("NBT_AA_MEDIA_OUT") : "input_multich_0";
    g_opt.prompt_out = getenv("NBT_AA_PROMPT_OUT");
    g_opt.aux_source = getenv("NBT_AUX_SOURCE") ? (unsigned)strtoul(getenv("NBT_AUX_SOURCE"), 0, 16) : 0xf3;
    g_opt.knob_invert = getenv("NBT_KNOB_INVERT") && !strcmp(getenv("NBT_KNOB_INVERT"), "1");
    g_opt.right_hand_drive = getenv("NBT_DRIVE_SIDE") && !strcmp(getenv("NBT_DRIVE_SIDE"), "right");
    /* "Prefer rounded corners": read once per run, so it applies at the next connection (airplay/airplay.c, info_plist) */
    g_opt.rounded = access("/var/opt/hmi/data/rw/NbtAndroidAutoRT/carplay.rounded", F_OK) == 0;
}

static int parse_stop_after(const char* v)
{
    unsigned k;
    for (k = 1; k < sizeof(steps) / sizeof(steps[0]) && strcmp(v, steps[k]); ++k) {
    }
    if (k == sizeof(steps) / sizeof(steps[0]))
        return -1;
    g_opt.stop_after = (int)k;
    return 1;
}

static int parse_size(const char* v)
{
    if (sscanf(v, "%dx%d", &g_opt.width, &g_opt.height) != 2 || g_opt.width < 320 || g_opt.height < 240)
        return -1;
    g_opt.view_height = g_opt.height < 480 ? g_opt.height : 480;
    g_opt.width_mm = (243 * g_opt.width + 640) / 1280;
    g_opt.height_mm = (91 * g_opt.height + 240) / 480;
    return 1;
}

/* an option followed by its value: 1 = taken with the value, 0 = not such an option, -1 = wrong */
static int parse_valued(const char* a, const char* v)
{
    if (!strcmp(a, "--stop-after") && v)
        return parse_stop_after(v);
    if (!strcmp(a, "--seconds") && v)
        g_opt.seconds = atoi(v);
    else if (!strcmp(a, "--pcap") && v)
        g_opt.pcap = v;
    else if (!strcmp(a, "--dump") && v)
        g_opt.dump = v;
    else if (!strcmp(a, "--audio-dump") && v)
        g_opt.audio_dump = v;
    else if (!strcmp(a, "--state") && v)
        g_opt.state_dir = v;
    else if (!strcmp(a, "--fifo") && v)
        g_opt.fifo = strcmp(v, "none") ? v : 0;
    else if (!strcmp(a, "--input") && v)
        g_opt.input = v;
    else if (!strcmp(a, "--size") && v)
        return parse_size(v);
    else if (!strcmp(a, "--fps") && v)
        g_opt.fps = atoi(v);
    else
        return 0;
    return 1;
}

/* an option without a value: 0 = taken, -1 = unknown */
static int parse_flag(const char* a)
{
    if (!strcmp(a, "--no-audio"))
        g_opt.audio = g_opt.mic = 0;
    else if (!strcmp(a, "--no-mic"))
        g_opt.mic = 0;
    else if (!strcmp(a, "--knob-invert"))
        g_opt.knob_invert = 1;
    else if (!strcmp(a, "--wireless"))
        g_opt.wireless = 1;
    else
        return -1;
    return 0;
}

/* 0 = all options read, -1 = a wrong one */
static int parse_args(int argc, char** argv)
{
    int i;
    for (i = 1; i < argc; ++i) {
        const char* v = i + 1 < argc ? argv[i + 1] : 0;
        int taken = parse_valued(argv[i], v);
        if (taken == 0)
            taken = parse_flag(argv[i]);
        if (taken < 0)
            return -1;
        i += taken;
    }
    return 0;
}

static void say_options(void)
{
    say("nbt_carplay: %dx%d (view %dx%d, %dx%d mm) at %d fps, state in %s%s%s%s", g_opt.width, g_opt.height,
        g_opt.width, g_opt.view_height, g_opt.width_mm, g_opt.height_mm, g_opt.fps, g_opt.state_dir,
        g_opt.wireless ? ", wireless" : "", g_opt.stop_after ? ", stop after " : "",
        g_opt.stop_after ? steps[g_opt.stop_after] : "");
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
    set_defaults();
    if (parse_args(argc, argv))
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
    say_options();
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
