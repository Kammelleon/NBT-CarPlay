/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the program's options (g_opt) from the environment and the command line. */

/* Copyright (C) 2026 Valentin Radu
 * (license and the section 7 permission for the head unit's libraries: NOTICE.md, "GPLv3 parts") */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "plugins/carplay/carplay.h"
#include "core/contract/ram3_package.h"
#include "plugins/carplay/options.h"

static const char* steps[] = {"", "usb", "iap2", "net", "airplay", "video"};

void options_default(void)
{
    g_opt.width = 1280;
    /* native 1280x480; nbt_decoder reconfigures INvVideo in-place when switching with 1280x720 Android Auto */
    g_opt.height = 480;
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
    /* "Prefer rounded corners": read once per run, so it applies at the next connection
     * (airplay/airplay.c, info_plist) */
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

int options_parse(int argc, char** argv)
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

void options_say(void)
{
    say("nbt_carplay: %dx%d (view %dx%d, %dx%d mm) at %d fps, state in %s%s%s%s", g_opt.width, g_opt.height,
        g_opt.width, g_opt.view_height, g_opt.width_mm, g_opt.height_mm, g_opt.fps, g_opt.state_dir,
        g_opt.wireless ? ", wireless" : "", g_opt.stop_after ? ", stop after " : "",
        g_opt.stop_after ? steps[g_opt.stop_after] : "");
}
