/* nbt_decoder: shows the phone's H.264 stream through the car's own video path (see README.md) */
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "apps/decoder/base.h"
#include "apps/decoder/options.h"
#include "apps/decoder/car.h"
#include "apps/decoder/display.h"
#include "apps/decoder/window.h"
#include "apps/decoder/decode.h"
#include "apps/decoder/overlay.h"

volatile sig_atomic_t g_quit;

static void on_signal(int sig)
{
    (void)sig;
    g_quit = 1;
}

static int run(void)
{
    if (!g_opt.bench && car_open() != 0)
        return 2;

    for (;;) {
        if (g_opt.ready)
            touch_file(g_opt.ready);
        say("input: waiting for a writer on %s", g_opt.input);
        int fd;
        do
            fd = open(g_opt.input, O_RDONLY);
        while (fd < 0 && errno == EINTR && !g_quit);
        if (fd < 0) {
            if (!g_quit)
                say("input: %s: %s", g_opt.input, strerror(errno));
            break;
        }
        /* the info box at the start of a session: shown only with "Show info overlay" in iDrive's Settings
         * (panel-at-start in the package); ticking it also shows or hides it at once */
        if (!g_opt.bench)
            panel_files_at_start();
        const long long t0 = now_ms();
        const int end = read_session(fd);
        close(fd);
        if (g_opt.bench) {
            const double secs = (now_ms() - t0) / 1000.0;
            say("bench: %lu pictures in %.2f s, %.1f pictures/s, %lu errors", g_stat.total, secs,
                secs > 0 ? g_stat.total / secs : 0.0, g_stat.errors);
            return 0;
        }
        if (end < 0)
            break;
        say("input: writer closed, %lu pictures so far; window hidden until the next session", g_stat.total);
        if (g_car.ready)
            window_set(0);
        g_win.shown = 0;
        g_win.last_picture = 0;
        g_win.stale_said = 0;
        decoder_reset();
    }
    say("stopping: window hidden, stream closed");
    car_close();
    usleep(200000);
    return 0;
}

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
        say("nbt_decoder: no condition variable on CLOCK_MONOTONIC: the repeat timer counts on the calendar clock");
        if (pthread_cond_init(&g_box.posted, 0) != 0) {
            say("nbt_decoder: no condition variable");
            return -1;
        }
    }
    return 0;
}

int main(int argc, char** argv)
{
    const int bad = parse_options(argc, argv);
    if (bad)
        return bad;
    if (!g_opt.input)
        return usage();
    if (posted_cond_init() != 0)
        return 2;
    g_opt.stale_ms = read_number("decoder.stale", 5000);
    g_opt.repeat_ms = read_number(RT_DIR "/decoder.repeat", 50);
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    signal(SIGPIPE, SIG_IGN);
    char timeout[16];
    snprintf(timeout, sizeof(timeout), "%ld", read_number(RT_DIR "/decoder.timeout", 3000));
    setenv("NV_NMSDK_TASK_TIMEOUT_MS", timeout, 0);
    say("nbt_decoder: %s %s, window %dx%d, %d fps, stale %ld ms, repeat after %ld ms%s%s",
        g_opt.bench ? "bench" : "input", g_opt.input, g_opt.width, g_opt.height, g_opt.fps, g_opt.stale_ms,
        g_opt.repeat_ms, g_opt.rows ? ", top rows only" : "", g_opt.hw ? ", hardware decoding (test)" : "");
    if (g_opt.bench)
        _exit(run());
    /* the video calls need libKD's thread setup: run inside NvKdLaunch */
    void* kd = dlopen("libKD.so", RTLD_NOW | RTLD_GLOBAL);
    int (*launch)(int (*)(int, const char* const*), int, char**) =
        kd ? (int (*)(int (*)(int, const char* const*), int, char**))dlsym(kd, "NvKdLaunch") : 0;
    if (!launch) {
        say("libKD.so: NvKdLaunch not found");
        _exit(2);
    }
    launch(kd_main, argc, argv);
    _exit(0);
}
