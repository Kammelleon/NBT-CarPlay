/* nbt_decoder: shows the phone's H.264 stream through the car's own video path (see README.md) */
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include "core/contract/ram3_car.h"
#include "apps/decoder/base.h"
#include "apps/decoder/options.h"
#include "apps/decoder/car.h"
#include "apps/decoder/display.h"
#include "apps/decoder/window.h"
#include "apps/decoder/hw.h"
#include "apps/decoder/decode.h"
#include "apps/decoder/panel.h"
#include "apps/decoder/overlay.h"
#include "apps/decoder/notice_ui.h"

volatile sig_atomic_t g_quit;

struct decoder_stats g_stat;

static void on_signal(int sig)
{
    (void)sig;
    g_quit = 1;
}

#include "apps/decoder/panel_text.inc"
#include "apps/decoder/panel_compose.inc"
#include "apps/decoder/panel_shape.inc"
#define NOTICE_BG VOL_DARK
#define NOTICE_EDGE VOL_LIGHT
#define NOTICE_CORNER VOL_TRACK
#define say decoder_say
#define now_ms decoder_now_ms
#include "apps/decoder/nbt_notice.h"
#undef now_ms
#undef say
static int g_notice_colour;

#include "apps/decoder/notice_ui.inc"
#include "apps/decoder/panel_palette.inc"
#include "apps/decoder/panel_open.inc"
#include "apps/decoder/vol_shape.inc"
#include "apps/decoder/notice_overlay.inc"
#include "apps/decoder/vol_policy.inc"
#include "apps/decoder/fps_box.inc"
#include "apps/decoder/layout_settings.inc"
#include "apps/decoder/panel_policy.inc"
#include "apps/decoder/notice_window.inc"
#include "apps/decoder/notice_display.inc"
#include "apps/decoder/notice_thread.inc"
#include "apps/decoder/read_loop.inc"

static int kd_main(int argc, const char* const* argv)
{
    (void)argc;
    (void)argv;
    _exit(run());
}

/* g_box.posted on CLOCK_MONOTONIC, as nbt_carplay's cond_init_mono() (plugins/carplay/util/util.h), which runs on
 * the same head unit; -1 when there is no condition variable at all */
static int posted_cond_init(void)
{
    pthread_condattr_t a;
    int made = 0;
    if (pthread_condattr_init(&a) == 0) {
        if (pthread_condattr_setclock(&a, CLOCK_MONOTONIC) == 0)
            made = pthread_cond_init(&g_box.posted, &a) == 0;
        pthread_condattr_destroy(&a);
    }
    if (!made) {   /* the calendar clock, for the wait and for its end alike */
        g_wait_clock = CLOCK_REALTIME;
        decoder_say(
            "nbt_decoder: no condition variable on CLOCK_MONOTONIC: the repeat timer counts on the calendar clock");
        if (pthread_cond_init(&g_box.posted, 0) != 0) {
            decoder_say("nbt_decoder: no condition variable");
            return -1;
        }
    }
    return 0;
}

int main(int argc, char** argv)
{
    const int bad = decoder_parse_options(argc, argv);
    if (bad)
        return bad;
    if (!g_opt.input)
        return options_usage();
    if (posted_cond_init() != 0)
        return 2;
    g_opt.stale_ms = decoder_read_number("decoder.stale", 5000);
    g_opt.repeat_ms = decoder_read_number(RT_DIR "/decoder.repeat", 50);
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    signal(SIGPIPE, SIG_IGN);
    char timeout[16];
    snprintf(timeout, sizeof(timeout), "%ld", decoder_read_number(RT_DIR "/decoder.timeout", 3000));
    setenv("NV_NMSDK_TASK_TIMEOUT_MS", timeout, 0);
    decoder_say("nbt_decoder: %s %s, window %dx%d, %d fps, stale %ld ms, repeat after %ld ms%s%s",
        g_opt.bench ? "bench" : "input", g_opt.input, g_opt.width, g_opt.height, g_opt.fps, g_opt.stale_ms,
        g_opt.repeat_ms, g_opt.rows ? ", top rows only" : "", g_opt.hw ? ", hardware decoding (test)" : "");
    if (g_opt.bench)
        _exit(run());
    /* the video calls need libKD's thread setup: run inside NvKdLaunch */
    void* kd = dlopen("libKD.so", RTLD_NOW | RTLD_GLOBAL);
    int (*launch)(int (*)(int, const char* const*), int, char**) =
        kd ? (int (*)(int (*)(int, const char* const*), int, char**))dlsym(kd, "NvKdLaunch") : 0;
    if (!launch) {
        decoder_say("libKD.so: NvKdLaunch not found");
        _exit(2);
    }
    launch(kd_main, argc, argv);
    _exit(0);
}
