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
#include <time.h>
#include <unistd.h>
#include "core/contract/ram3_car.h"
#include "apps/decoder/base.h"
#include "apps/decoder/options.h"
#include "apps/decoder/car.h"
#include "apps/decoder/display.h"
#include "apps/decoder/window.h"
#include "apps/decoder/decode.h"
#include "apps/decoder/panel.h"
#include "apps/decoder/overlay.h"

volatile sig_atomic_t g_quit;

static void on_signal(int sig)
{
    (void)sig;
    g_quit = 1;
}

struct volume_state g_vol = {-1, 0, 0, 0, 0, 0, 0, 0, 0, 0};

struct fps_state g_fps = {0, -1, 0, 0, 0, 0};

/* the volume popup: iDrive's own is behind the phone's picture, so ours is drawn into it, 540 x 84, centred (see
 * README.md, Volume popup) */
#define VOL_FILE RAM3_VOLUME

/* the popup for level / max into g_vol_px: the base, then the fill (cream, its top and bottom rows and its end
 * paler; the end fades in, dithered) */
static void vol_draw(int level, int max, int muted, int type)
{
    static const unsigned char bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    if (muted != g_vol_base_muted || type != g_vol_base_type)
        vol_base(muted, type);
    memcpy(g_vol_px, g_vol_base, sizeof(g_vol_px));
    const int inner = VOL_BAR_W - 4;   /* outline and a 1 px gap on each side */
    const int fill = max > 0 ? (int)((double)inner * (level < 0 ? 0 : level > max ? max : level) / max + 0.5) : 0;
    for (int bry = 2; bry < VOL_BAR_H - 2; ++bry) {
        const int row = VOL_BAR_Y + bry;
        for (int bx = 2; bx < 2 + fill; ++bx) {
            const int col = VOL_BAR_X + bx, end = 2 + fill - bx;   /* 1 = the last column */
            const int glow = end <= VOL_GLOW && bayer[row & 3][col & 3] * VOL_GLOW >= (end - 1) * 16;
            const int index = bry == 2 || bry == VOL_BAR_H - 3 || end <= 2 || glow ? VOL_PALE : VOL_CREAM;
            g_vol_px[row * VOL_W + col] = (uint8_t)(15 << 4 | index);
        }
    }
}

/* the popup out of the picture */
void vol_take(void)
{
    sub_put(vol_x(), vol_y(), VOL_W, VOL_H, 0);
    g_sub.vol_in = 0;
    g_vol.fade = 0;
}

/* VOL_SHOW_MS after the last line: faded out, then out of the picture */
static void vol_fade(long long now)
{
    if (g_sub.vol_in && now >= g_vol.until + VOL_FADE_MS) {
        vol_take();
    } else if (g_sub.vol_in && now >= g_vol.until) {   /* fading: each step its alpha scaled down */
        const int step = 1 + (int)((now - g_vol.until) * VOL_FADE_STEPS / VOL_FADE_MS);   /* 1 .. VOL_FADE_STEPS */
        if (step != g_vol.fade && step < VOL_FADE_STEPS) {
            g_vol.fade = step;
            const int keep = VOL_FADE_STEPS - step;
            for (int i = 0; i < VOL_W * VOL_H; ++i) {
                const int a = (g_vol_px[i] >> 4) * keep / VOL_FADE_STEPS;
                g_vol_faded[i] = a ? (uint8_t)(a << 4 | (g_vol_px[i] & 15)) : 0;
            }
            sub_put(vol_x(), vol_y(), VOL_W, VOL_H, g_vol_faded);
        }
    }
}

/* every window policy round: a new line in VOL_FILE shows the popup, VOL_SHOW_MS after the last one it goes */
static void vol_policy(long long now)
{
    if (g_vol.off)
        return;
    if (now >= g_vol.read_at) {
        g_vol.read_at = now + VOL_POLL_MS;
        char line[64] = "";
        long seq;
        int level, max, muted = 0, type = 1;
        FILE* f = fopen(VOL_FILE, "r");
        if (f) {
            if (!fgets(line, sizeof(line), f))
                line[0] = 0;
            fclose(f);
        } else if (g_vol.seq == -1) {
            /* no volume file yet at startup: the first volume change (seq 1) shows the popup */
            g_vol.seq = 0;
        }
        if (sscanf(line, "%ld %d %d %d %d", &seq, &level, &max, &muted, &type) >= 3 && seq != g_vol.seq) {
            const int first = g_vol.seq == -1;
            g_vol.seq = seq;
            if (!first && g_win.shown == 1) {
                if (g_vol.shown++ < 20)
                    say("volume: %d of %d%s", level, max, muted ? ", muted" : "");
                if (!g_sub.vol_in || g_vol.fade || level != g_vol.level || max != g_vol.max ||
                    muted != g_vol.muted || type != g_vol.type) {
                    vol_draw(level, max, muted, type);
                    sub_put(vol_x(), vol_y(), VOL_W, VOL_H, g_vol_px);
                }
                g_vol.level = level;
                g_vol.max = max;
                g_vol.muted = muted;
                g_vol.type = type;
                g_vol.until = now + VOL_SHOW_MS;
                g_vol.fade = 0;
                g_sub.vol_in = 1;
            }
        }
    }
    vol_fade(now);
}

/* the frame rate overlay (decoder.showfps): a small box in the top corner with the pictures shown in the last
 * second, updated every second (see README.md, Frame rate overlay) */
uint8_t g_fps_px[FPS_W * FPS_H];

static void fps_draw(int value, int w, int h)
{
    char text[32];
    if (w > 0 && h > 0)
        snprintf(text, sizeof(text), "%dx%d  %d fps", w, h, value);
    else
        snprintf(text, sizeof(text), "%d fps", value);
    static uint8_t cov[FPS_W * FPS_H];
    memset(cov, 0, sizeof(cov));
    fps_text_cover(text, cov);
    for (int row = 0; row < FPS_H; ++row)
        for (int col = 0; col < FPS_W; ++col) {
            const int cover = round_cover(col, row, FPS_W, FPS_H, FPS_RADIUS, 0);
            const int inner = round_cover(col, row, FPS_W, FPS_H, FPS_RADIUS, 1);
            int index = cover > inner ? VOL_LIGHT : 0, alpha = 15;   /* opaque black (palette 0), the light outline */
            const unsigned tc = cov[row * FPS_W + col];
            if (tc >= 40) {
                index = tc < 110 ? VOL_LIGHT : tc < 190 ? VOL_EDGE : VOL_PALE;
                alpha = 15;
            }
            alpha = alpha * cover / 16;
            g_fps_px[row * FPS_W + col] = alpha ? (uint8_t)(alpha << 4 | index) : 0;
        }
}

/* the frame rate box's place: the top corner, past the navigation bar on its side (g_lay); not moved by "Alternative
 * overlay position" */
int fps_x(void)
{
    return g_lay.right ? FPS_X : g_lay.bar + FPS_X;
}

int fps_y(void)
{
    return FPS_Y;
}

/* once a second: the resolution and frame rate into the overlay while it is on and the window is shown */
void fps_policy(long long now)
{
    pthread_mutex_lock(&g_box.lock);
    const unsigned long shown = g_fps_shown;
    const int w = g_fps_w, h = g_fps_h;
    pthread_mutex_unlock(&g_box.lock);
    const long long dt = g_fps.at ? now - g_fps.at : 0;
    const int value = dt > 0 ? (int)((shown - g_fps.last) * 1000 / dt) : -1;
    g_fps.last = shown;
    g_fps.at = now;
    const int want = g_fps.on && g_win.shown == 1 && value >= 0;
    if (!want) {
        if (g_sub.fps_in) {
            sub_put(fps_x(), fps_y(), FPS_W, FPS_H, 0);
            g_sub.fps_in = 0;
            g_fps.value = -1;
            g_fps.w = g_fps.h = 0;
        }
        return;
    }
    if (g_sub.fps_in && value == g_fps.value && w == g_fps.w && h == g_fps.h)
        return;
    fps_draw(value, w, h);
    sub_put(fps_x(), fps_y(), FPS_W, FPS_H, g_fps_px);
    g_sub.fps_in = 1;
    g_fps.value = value;
    g_fps.w = w;
    g_fps.h = h;
}

/* the first word of a small file: "left" / "right" give 0 / 1; -1 neither or no file */
static int side_of(const char* path)
{
    char b[16] = "";
    read_small(path, b, sizeof(b));
    return !strncmp(b, "right", 5) ? 1 : !strncmp(b, "left", 4) ? 0 : -1;
}

/* once a second (settings_poll): the overlays' layout (g_lay) from the driving side, the phone (CarPlay / Android Auto)
 * and "Alternative overlay position"; on a change, what is in the picture moves at once */
static void layout_poll(void)
{
    static int carplay = 1;   /* the last phone known: until one is, CarPlay's width (the wider) */
    char text[200] = "";
    read_small(STATE_FILE, text, sizeof(text));
    if (strstr(text, "kind=carplay"))
        carplay = 1;
    else if (strstr(text, "kind=android"))
        carplay = 0;
    const int side = side_of(RAM3_DRIVE_SIDE);
    const int right = side == 1;
    const long wanted = carplay ? read_number(RT_DIR "/decoder.cpbar", CP_NAVBAR_W)
                                : read_number(RT_DIR "/decoder.aabar", AA_NAVBAR_W);
    const int bar = wanted < 0 ? 0 : wanted > g_sub.fw / 2 ? g_sub.fw / 2 : (int)wanted;
    const int left = access(RT_DIR "/decoder.altoverlay", F_OK) == 0;
    if (right == g_lay.right && bar == g_lay.bar && left == g_lay.left)
        return;
    /* out of the picture at the old places, back in at the new ones */
    const int vol_in = g_sub.vol_in && !g_vol.fade, fps_in = g_sub.fps_in;
    if (g_sub.vol_in) {
        vol_take();
    }
    if (fps_in)
        sub_put(fps_x(), fps_y(), FPS_W, FPS_H, 0);
    box_take();
    g_lay.right = right;
    g_lay.bar = bar;
    g_lay.left = left;
    panel_geometry();
    g_sub.dirty = 1;   /* the box back at its new place (panel_policy) */
    if (vol_in) {
        sub_put(vol_x(), vol_y(), VOL_W, VOL_H, g_vol_px);
        g_sub.vol_in = 1;
    }
    if (fps_in)
        sub_put(fps_x(), fps_y(), FPS_W, FPS_H, g_fps_px);
    say("overlays: %s's navigation bar on the %s, %d px; trip box on the %s%s (box at %d,%d, volume at %d,%d, frame "
        "rate at %d,%d)", carplay ? "CarPlay" : "Android Auto", right ? "right" : "left", g_lay.bar,
        left ? "left" : "right", left != right ? ", next to the bar" : "", g_sub.x, g_sub.y, vol_x(), vol_y(), fps_x(),
        fps_y());
}

/* once a second: the settings iDrive's menu changes while we run (aa_entry_plugin): the box's size, the volume popup,
 * the frame rate overlay, the overlays' places; a few access() / small reads, nothing else */
void settings_poll(long long now)
{
    layout_poll();
    char size[16] = "";
    panel_read(RT_DIR "/decoder.panelsize", size, sizeof(size));
    if (strcmp(size, g_panel_size) != 0) {
        box_take();
        panel_geometry();
        g_panel.text_at = 0;
        say("panel: size now %s", g_panel.paged ? "small" : "full");
    }
    const int vol_off = access(RT_DIR "/decoder.novolume", F_OK) == 0;
    if (vol_off != g_vol.off) {
        g_vol.off = vol_off;
        say("volume popup %s", vol_off ? "off" : "on");
        if (vol_off && g_sub.vol_in) {
            vol_take();
        }
        if (!vol_off) {
            g_vol.seq = -1;   /* the next line is only the starting point again */
            vol_base(0, 1);
        }
    }
    const int fps_on = access(RT_DIR "/decoder.showfps", F_OK) == 0;
    if (fps_on != g_fps.on) {
        g_fps.on = fps_on;
        say("frame rate overlay %s", fps_on ? "on" : "off");
    }
    if (g_fps.on || g_sub.fps_in)
        fps_policy(now);
    else
        g_fps.at = 0;
}

/* every window policy round (main thread): the box is drawn every second and put into the picture only while the
 * window is shown; the volume popup is vol_policy; one upload for both (see README.md, Info overlay) */
void panel_policy(void)
{
    if (!g_panel.ok)
        return;
    if (g_sub_failed) {   /* the picture first: nothing more in it for the rest of this program */
        say("panel: VideoRenderFrame failed with the subpicture in the picture, box and volume off");
        g_sub.box_in = g_sub.vol_in = g_sub.fps_in = 0;
        g_sub.upload = 1;
        sub_commit();
        g_panel.ok = 0;
        return;
    }
    const long long now = now_ms();
    const int want = access(PANEL_OFF_FILE, F_OK) != 0;
    if (g_panel.pages == 2) {   /* another page (page 2 file): drawn and uploaded at once */
        const int page = access(PANEL_PAGE2_FILE, F_OK) == 0 ? 2 : 1;
        if (page != g_panel.page) {
            g_panel.page = page;
            g_panel.text_at = 0;
            say("panel: page %d", page);
        }
    }
    if (now >= g_panel.text_at) {
        g_panel.text_at = now + 1000;
        settings_poll(now);
        panel_compose();
        g_sub.dirty = 1;
    }
    if (!want)
        box_take();
    else if (g_win.shown == 1 && g_panel.have && g_sub.dirty) {
        g_sub.dirty = 0;
        box_put();
    }
    vol_policy(now);
    sub_commit();
}

/* the page and the info box itself at the start of a session */
void panel_files_at_start(void)
{
    /* the paged box starts on its first page, on its second with decoder.panelpage2 (the cluster's overlay
     * menu keeps "Vehicle" so) */
    if (access(RT_DIR "/decoder.panelpage2", F_OK) == 0)
        touch_file(PANEL_PAGE2_FILE);
    else
        unlink(PANEL_PAGE2_FILE);
    if (access(RT_DIR "/panel-at-start", F_OK) == 0)
        unlink(PANEL_OFF_FILE);
    else
        touch_file(PANEL_OFF_FILE);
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
