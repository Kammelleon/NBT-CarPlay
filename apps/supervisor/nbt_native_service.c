/* native_service: the supervisor of Android Auto and CarPlay on the NBT (see README.md) */
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <dirent.h>

#include "apps/supervisor/ended.h"
#include "apps/supervisor/status.h"
#include "apps/supervisor/android_usb.h"
#include "apps/supervisor/car_config.h"
#include "apps/supervisor/phone_usb.h"
#include "apps/supervisor/phone_ignored.h"
#include "apps/supervisor/decoder.h"
#include "apps/supervisor/stop.h"
#include "apps/supervisor/log_guard.h"
#include "apps/supervisor/program_logs.h"
#include "apps/supervisor/child.h"
#include "apps/supervisor/service.h"
#include "apps/supervisor/journal.h"
#include "apps/supervisor/clock.h"
#include "core/contract/ram3_audio.h"
#include "core/contract/ram3_car.h"
#include "core/contract/ram3_package.h"
#include "core/contract/ram3_phone.h"
#include "core/contract/ram3_screen.h"

#define RUNTIME_DIR RAM3_RUNTIME
#define HMI_REQUEST_FILE RAM3_REQUEST
/* the "Connect automatically" switch of iDrive's menu (aa_entry_plugin), read before every connection */
#define GATE_FILE "/var/opt/hmi/data/rw/NbtAndroidAutoRT/gate-on"

volatile sig_atomic_t stopping;

static void stopped(int signal_number)
{
    (void)signal_number;
    stopping = 1;
}

/* read and discard everything currently in a non-blocking descriptor */
static void drain(int fd)
{
    char b[65536];
    while (read(fd, b, sizeof(b)) > 0) {
    }
}

/* split a line into at most max-1 space separated tokens in place (for the optional wal.args file) */
static int split(char* s, char** v, int max)
{
    int n = 0;
    char* p = s;
    while (*p && n < max - 1) {
        while (*p == ' ')
            p++;
        if (!*p)
            break;
        v[n++] = p;
        while (*p && *p != ' ')
            p++;
        if (*p)
            *p++ = 0;
    }
    v[n] = 0;
    return n;
}

/* center800: nbt_hwvideo hides the iDrive HMI window while Android Auto is in front; it is shown again after
 * nbt_hwvideo ended, also after a crash or SIGKILL of it */
static void hmi_visible(void)
{
    int r = system("LD_LIBRARY_PATH=/opt/sys/lib:/lib:/usr/lib ./nbt_hwvideo --hmi-visible >/dev/null 2>&1");
    (void)r;
}

/* the first line of native.log: date, version, slot and where the session logs go */
static void log_banner(void)
{
    const char* version = getenv("NBT_AA_VERSION");
    const char* slot = getenv("NBT_AA_SLOT");
    time_t now = time(0);
    char date[32] = "";
    strftime(date, sizeof(date), "%Y-%m-%d %H:%M:%S", gmtime(&now));
    printf("=== native.log %s UTC, version %s (%s)\n[native] session logs: %s%s\n", date,
           version ? version : "unknown", slot ? slot : "no slot", g_log_dir ? g_log_dir : "in RAM",
           g_log_dir ? " (persistent logging)" : "");
}

/* the runtime directory, the native.log banner, the stop signals and the lock of the one instance; 2 = exit */
static int claim(int argc)
{
    int lock = -1;
    if (argc != 1 || geteuid() != 0 || chdir(RUNTIME_DIR))
        return 2;
    setvbuf(stdout, 0, _IOLBF, 0);   /* native.log (boot.sh): each line as it happens */
    g_log_dir = getenv("NBT_AA_LOG_DIR");
    if (g_log_dir && !g_log_dir[0])
        g_log_dir = 0;
    log_banner();
    signal(SIGTERM, stopped);
    signal(SIGINT, stopped);
    signal(SIGPIPE, SIG_IGN);
    /* one instance only */
    lock = open("service.lock", O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (lock < 0)
        return 2;
    close(lock);
    return 0;
}

/* the FIFOs and the reader kept open on raw.fifo; -1 = the service cannot run */
static int open_fifos(Service* s)
{
    /* annexb.fifo stays while a kept nbt_decoder waits on it */
    if ((mkfifo("annexb.fifo", 0600) && errno != EEXIST) || (mkfifo("raw.fifo", 0600) && errno != EEXIST))
        return -1;
    /* keep a reader on raw.fifo open so a writer (shared Cinemo service in the old PNG mode) never gets SIGPIPE */
    s->guard = open("raw.fifo", O_RDONLY | O_NONBLOCK);
    if (s->guard < 0)
        return -1;
    fcntl(s->guard, F_SETFD, FD_CLOEXEC);
    return 0;
}

/* peer.pin ("sha256:" and 64 hex digits) pins the phone's certificate in place of the chain to ca.pem */
static void peer_pin(void)
{
    FILE* f = fopen("peer.pin", "r");
    char pin[80];
    if (f) {
        if (fgets(pin, sizeof(pin), f)) {
            size_t n = strlen(pin);
            while (n && (pin[n - 1] == '\n' || pin[n - 1] == '\r'))
                pin[--n] = 0;
            if (n == 71 && !strncmp(pin, "sha256:", 7)) /* "sha256:" + 64 hex digits */
                setenv("NBT_AA_TLS_PEER", pin, 1);
        }
        fclose(f);
    }
}

/* the library path of the children and the TLS files of the Android Auto session (see README.md, TLS trust) */
static void tls_environment(void)
{
    setenv("LD_LIBRARY_PATH", CINEMO_LIBRARY_PATH, 1);
    setenv("NBT_AA_TLS_CERT", RUNTIME_DIR "/cert.pem", 1);
    setenv("NBT_AA_TLS_KEY", RUNTIME_DIR "/key.pem", 1);
    setenv("NBT_AA_TLS_CA", RUNTIME_DIR "/ca.pem", 1);
    /* any phone: its certificate must chain to ca.pem (Google Automotive Link root); peer.pin pins one certificate
     * instead */
    setenv("NBT_AA_TLS_PEER", "chain", 1);
    peer_pin();
}

/* the capture files, the identity the head unit reports to the phone, the picture's insets, side and DPI */
static void phone_environment(void)
{
    setenv("NBT_AA_CAPTURE_PREFIX", RUNTIME_DIR "/session", 1);
    setenv("NBT_AA_LIVE_FIFO", RUNTIME_DIR "/annexb.fifo", 1);
    /* identity the head unit reports to the phone in the service discovery response */
    setenv("NBT_SDR_IDENTITY", "1", 1);
    setenv("NBT_CAR_MAKE", "BMW", 1);
    setenv("NBT_CAR_MODEL", "F07", 1);
    /* phone canvas 800x480 (NBT_VID_RES=1 in capture): insets 0,180,0,0 leave 800x300, the 8:3 shape of the display;
     * not overwritten when the caller sets it (see README.md, Picture modes) */
    setenv("NBT_VID_INSETS", "0,180,0,0", 0);
    /* pad each H.264 access unit to 8 KB with a filler NAL so the decoder's byte buffers fill quickly (input lag) */
    setenv("NBT_AA_PAD", "8192", 0);
    setenv("NBT_CAR_YEAR", "2014", 1);
    setenv("NBT_HU_MODEL", "HU_NBT", 1);
    g_side_env = side_word(getenv("NBT_DRIVE_SIDE"));
    drive_side();
    snprintf(g_dpi_env, sizeof(g_dpi_env), "%s", getenv("NBT_VID_DPI") ? getenv("NBT_VID_DPI") : "");
}

/* the sound channels of the Android Auto session and its receive timeout */
static void audio_environment(void)
{
    /* Android Auto sound: media channel 9 goes to io-amp input_multich_0, main source f3 (Online Entertainment 1);
     * the file media-jack restores the cable setup (see README.md, Audio) */
    if (access("media-jack", F_OK) != 0) {
        setenv("NBT_SDR_DROP", "2,4", 1); /* services not offered to the phone (see NBT-AAD sdr_builder) */
        setenv("NBT_AA_MEDIA_OUT", "input_multich_0", 0);
        /* keep channel 8 a GUIDANCE sink: the NBT-AAD SDR builder retypes it to SYSTEM_AUDIO in its Bluetooth audio
         * mode, and without Bluetooth audio the phone then spoke navigation prompts on its own speaker */
        setenv("NBT_GUIDANCE_BT", "0", 1);
        /* prompts while another source plays: input_stereo_3 over connection b8 (nbt_knob builds it); file prompts-off
         * = only on Android Auto's own source */
        if (access("prompts-off", F_OK) != 0) setenv("NBT_AA_PROMPT_OUT", "input_stereo_3", 0);
        else { unsetenv("NBT_AA_PROMPT_OUT"); setenv("NBT_PROMPT_CONN", "0", 1); }
        setenv("NBT_AUX_SOURCE", "f3", 0);
        setenv("NBT_AUX_OPENS_AA", "1", 0);
    } else {
        setenv("NBT_SDR_DROP", "2,4,9", 1);
        unsetenv("NBT_AA_MEDIA_OUT");
        unsetenv("NBT_AA_PROMPT_OUT");
    }
    /* 15 s of silence before the session counts as dead: the phone pings every second, yet gaps of 5 s ended
     * sessions while its USB link stayed up */
    setenv("NBT_RX_TIMEOUT_S", "15", 1);
}

static void read_shadow(Service* s)
{
    /* old experimental mode: shadow.path names a file under /fs/usb0/ that nbt_live_file shadows with the live H.264
     * for the stock USB player; fifo_http, native_frames and decode_runner are not started (attic branch) */
    s->shadow[0] = 0;
    {
        FILE* f = fopen("shadow.path", "r");
        if (f) {
            if (fgets(s->shadow, sizeof(s->shadow), f)) {
                size_t n = strlen(s->shadow);
                while (n && (s->shadow[n - 1] == '\n' || s->shadow[n - 1] == '\r' || s->shadow[n - 1] == ' '))
                    s->shadow[--n] = 0;
                if ((strncmp(s->shadow, "/fs/usb0/", 9) && strncmp(s->shadow, "/fs/pfs0/", 9)) || n <= 9)
                    s->shadow[0] = 0;
            }
            fclose(f);
        }
    }
    s->live = s->shadow[0] != 0;
}

static void read_wal(Service* s)
{
    /* old experimental mode: wal.args present means nbt_wal_present (decoded picture as a WAL sprite, arguments from
     * that file) replaces native_frames (attic branch) */
    s->walargs[0] = 0;
    {
        FILE* f = fopen("wal.args", "r");
        if (f) {
            s->wal = 1;
            if (fgets(s->walargs, sizeof(s->walargs), f)) {
                size_t n = strlen(s->walargs);
                while (n && (s->walargs[n - 1] == '\n' || s->walargs[n - 1] == '\r'))
                    s->walargs[--n] = 0;
            }
            fclose(f);
        }
    }
    if (s->wal) {
        s->wargv[0] = "./nbt_wal_present";
        split(s->walargs, s->wargv + 1, 15);
    }
}

/* gate.mode and the picture modes of the hardware video path (see README.md, Picture modes) */
static void picture_modes(Service* s)
{
    s->gate = access("gate.mode", F_OK) == 0;
    /* hardware video mode (hw.mode): the decoder renders into the stock video window, nbt_hwvideo asks VideoApp to
     * show it in front of iDrive; takes precedence over wal.args */
    s->hw = access("hw.mode", F_OK) == 0 && access("nbt_hwvideo", X_OK) == 0;
    /* res720 (hardware mode only): the phone sends 1280x720 and draws into rows 0..479, the decoder crops these
     * rows; the capture stays 800x480 */
    s->res720 = s->hw && access("res720", F_OK) == 0;
    if (s->res720) {
        setenv("NBT_VID_RES", "2", 1);
        setenv("NBT_VID_INSETS", "0,240,0,0", 1);
    }
    /* center800 (hardware mode only, wins over res720): the whole 800x480 canvas 1:1 in the middle of the 1280x480
     * display, black bars of 240 px left and right */
    s->center = s->hw && access("center800", F_OK) == 0;
    /* split800: the same 1:1 picture at the left edge (0..799); iDrive stays visible on the right 480 px, where its
     * split screen sits (the "16:9" mode of the HMI page) */
    s->right = s->hw && !s->center && access("split800", F_OK) == 0;
    if (s->right)
        s->center = 1;
    if (s->center) {
        s->res720 = 0;
        setenv("NBT_VID_RES", "1", 1);
        setenv("NBT_VID_INSETS", "0,0,0,0", 1);
    }
    /* anamorph (hardware mode only): the phone is told pixels are 1.6x wider than tall (pixel_aspect_ratio_e4 =
     * 16000) and the GPU stretches 800 to 1280 horizontally only (the "wide" mode of the HMI page) */
    s->ana = s->hw && !s->center && access("anamorph", F_OK) == 0;
    if (s->ana) {
        s->res720 = 0;
        setenv("NBT_VID_RES", "1", 1);
        setenv("NBT_VID_INSETS", "0,0,0,0", 1);
        setenv("NBT_VID_PAR", "16000", 0);
    }
}

/* decoder.args: one line of extra arguments for nbt_decoder, after n of the service's own */
static void decoder_extra_args(Service* s, int n)
{
    FILE* f = fopen("decoder.args", "r");
    if (f) {
        if (fgets(s->ndecargs, sizeof(s->ndecargs), f)) {
            size_t k = strlen(s->ndecargs);
            while (k && (s->ndecargs[k - 1] == '\n' || s->ndecargs[k - 1] == '\r'))
                s->ndecargs[--k] = 0;
            split(s->ndecargs, s->ndargv + n, 24 - n);
        }
        fclose(f);
    }
}

/* nbt_decoder's command line for the decoder mode's shape and frame rate; returns its length */
static int decoder_argv(Service* s, int gsplit, int sharp, int want60)
{
    int n = 0;
    s->ndargv[n++] = "./nbt_decoder";
    s->ndargv[n++] = "--input";
    s->ndargv[n++] = "annexb.fifo";
    s->ndargv[n++] = "--ready";
    s->ndargv[n++] = "http.ready";
    if (gsplit) {
        s->ndargv[n++] = "--size";
        s->ndargv[n++] = "800x480";
    }
    if (sharp) {
        s->ndargv[n++] = "--rows";
        s->ndargv[n++] = "480";
    }
    /* decoder.hw: the car's own hardware H.264 decoder; decoder.hwfail (written by nbt_decoder when it gave up)
     * turns it off until the next boot */
    if (access("decoder.hw", F_OK) == 0) {
        if (access("decoder.hwfail", F_OK) == 0)
            printf("[native] decoder.hw: off until the next boot (decoder.hwfail)\n");
        else
            s->ndargv[n++] = "--hw";
    }
    if (want60) {
        s->ndargv[n++] = "--fps";
        s->ndargv[n++] = "60";
    }
    s->ndargv[n] = 0;
    return n;
}

/* the decoder mode's shape and frame rate for the phones, and nbt_decoder's command line */
static void decoder_setup(Service* s)
{
    int n;
    const int gsplit = s->right;
    const int want60 = access("decoder.60fps", F_OK) == 0;
    /* decoder.720 (full screen, the default unless decoder.800 exists): the phone draws a 1280x720 canvas with
     * its interface in the top 480 rows (inset 0,240,0,0) and nbt_decoder shows those rows 1:1 */
    const int sharp = !gsplit && access("decoder.720", F_OK) == 0;
    s->dmode_sharp = sharp;
    s->dmode_want60 = want60;
    s->center = s->right = s->res720 = 0;
    s->ana = !gsplit && !sharp;
    setenv("NBT_VID_RES", sharp ? "2" : "1", 1);
    setenv("NBT_VID_INSETS", sharp ? "0,240,0,0" : "0,0,0,0", 1);
    if (gsplit || sharp)
        unsetenv("NBT_VID_PAR");
    else
        setenv("NBT_VID_PAR", "16000", 0);
    if (want60)
        setenv("NBT_VID_FPS", "60", 1);
    n = decoder_argv(s, gsplit, sharp, want60);
    decoder_extra_args(s, n);
}

static void decoder_mode(Service* s)
{
    /* decoder mode (optional): nbt_decoder decodes and shows the picture in iDrive's EARLYVIDEO window instead of
     * fifo_http, decode_runner and nbt_hwvideo (see README.md, Decoder mode) */
    s->dmode = s->hw && access("decoder.mode", F_OK) == 0 && access("nbt_decoder", X_OK) == 0;
    /* NBT_AA_BG_FOCUS=1 (decoder mode): no video is decoded while the page is not on screen and both phones send a
     * fresh key frame when it returns; decoder.bgvideo keeps decoding (see README.md, Decoder mode) */
    if (s->dmode && access("decoder.bgvideo", F_OK) != 0)
        setenv("NBT_AA_BG_FOCUS", "1", 1);
    else
        unsetenv("NBT_AA_BG_FOCUS");
    if (s->dmode)
        decoder_setup(s);
}

/* old live mode: nbt_live_file, kept in 'http', runs all the time; -1 = it did not get ready */
static int start_live_file(Service* s)
{
    char* args[] = {"./nbt_live_file", "--path", s->shadow, "--fifo", "annexb.fifo", "--ready", "http.ready",
                    "--seconds", "0", 0};
    unlink("http.ready");
    s->http = child_spawn(args, 0, "live_file.log");
    {
        long long limit = ms() + 5000;
        while (!stopping && access("http.ready", F_OK) && alive(&s->http) && ms() < limit)
            usleep(100000);
    }
    if (access("http.ready", F_OK) || !alive(&s->http))
        return -1;
    return 0;
}

/* accessory_window keeps the stock USB stack away from the phone; -1 = it ended at once */
static int start_window(Service* s)
{
    {
        char* args[] = {"./accessory_window", "--owned-window", 0};
        s->lease = child_spawn(args, 0, "window.log");
    }
    usleep(500000);
    if (!alive(&s->lease))
        return -1;
    return 0;
}

static void start_knob(Service* s)
{
    /* nbt_knob (optional): observe-only MOST client that writes key lines into input.fifo for the session; it needs
     * /opt/sys/lib (libsys_dsi_colibry.so.3), so it gets its own library path for the fork */
    unlink(RAM3_BT_OFF);   /* no CarPlay session yet (see nbt_knob's Bluetooth audio) */
    unlink(RAM3_PHONECALL);   /* no call on the iPhone yet (plugins/carplay/link/iap2/call.c, nbt_knob) */
    if (!access("nbt_knob", X_OK) && (!mkfifo("input.fifo", 0600) || errno == EEXIST)) {
        char* args[] = {"./nbt_knob", 0};
        /* steering-wheel voice button: a long press starts the Google Assistant while Android Auto is on screen, a
         * short press stays with BMW's voice control; NBT_PTT_ASSISTANT=0 leaves the long press to iDrive too */
        setenv("NBT_PTT_ASSISTANT", "1", 0);
        setenv("LD_LIBRARY_PATH", SYSTEM_LIBRARY_PATH, 1);
        s->knob = child_spawn(args, 0, "knob.log");
        setenv("LD_LIBRARY_PATH", CINEMO_LIBRARY_PATH, 1);
    }
}

static void wait_for_hmi_ready(Service* s)
{
    long grace = 2;
    FILE* f = fopen("decoder.delay", "r");
    if (f) {
        long v;
        if (fscanf(f, "%ld", &v) == 1 && v >= 0 && v <= 60)
            grace = v;
        fclose(f);
    }
    while (!stopping && ms() < 60000 && system("sloginfo 2>/dev/null | grep -q 'MARKER HMIReady'") != 0) {
        report("waiting_for_hmi", s->session);
        usleep(500000);
    }
    {
        long long until = ms() + grace * 1000;
        while (!stopping && ms() < until)
            usleep(100000);
    }
}

/* optional HMI gate (gate.mode): the phone is only touched after the Android Auto page was opened, which
 * creates the request file (apps/hmi-plugin/aa_entry_plugin.cpp) */
static int gate_closed(Service* s)
{
    if (!((s->gate || access(GATE_FILE, F_OK) == 0) && access(HMI_REQUEST_FILE, F_OK)))
        return 0;
    find_phone(&s->bus, &s->device);
    report("waiting_for_hmi", s->session);
    sleep(1);
    return 1;
}

/* no single phone: the counts of a phone that is really gone start again */
static void no_phone(Service* s)
{
    s->attempts = 0;
    /* gone for more than 10 s: really unplugged (a USB reset of ours only makes it vanish for a moment) */
    if (!s->absent_since)
        s->absent_since = ms();
    if (ms() - s->absent_since > 10000) {
        s->resets = 0;
        /* manual connection: the press on "Use ..." was for that phone; the next one waits for another */
        if (access(GATE_FILE, F_OK) == 0 && unlink(HMI_REQUEST_FILE) == 0)
            printf("[native] phone gone: the HMI request is used up\n");
    }
    report(g_phone_present ? "several_devices" : "waiting_for_phone", s->session);
    sleep(1);
}

/* after a failed attempt the phone's USB port is reset (like pulling the cable) and tried again; "Reconnect
 * the phone" only after 3 resets in a row; a real unplug (> 10 s) or a good session restarts the count */
static void retry_phone(Service* s)
{
    if (s->resets >= 3) {
        report("replug_required", s->session);
        sleep(2);
        return;
    }
    ++s->resets;
    report("connecting", s->session);
    reset_phone(s->bus, s->device, s->type, s->resets);
    s->attempts = 0;
    sleep(3);
}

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
    report("starting_decoder", s->session);
    journal("session %u start kind=%s bus=%d dev=%d", s->session, kind, s->bus, s->device);
    old_logs(s->session);
    step(s->type == PHONE_BRIDGE ? "Wireless: starting the picture decoder"
                              : "iPhone found: starting the picture decoder");
    if (!decoder_ready(&s->ndec, s->ndargv, s->session)) {
        journal("session %u end kind=%s not started: nbt_decoder not ready", s->session, kind);
        report("connecting", s->session);
        sleep(2);
        return 0;
    }
    snprintf(cpname, size, "carplay-%u.log", s->session);
    carplay_args(s, args);
    unlink(RAM3_MEDIA);
    unlink(RAM3_NOWPLAYING);   /* an Android Auto session's title (nbt_knob's track list) */
    drive_side();
    setenv("LD_LIBRARY_PATH", SYSTEM_LIBRARY_PATH, 1);
    step(s->type == PHONE_BRIDGE ? "Wireless: starting CarPlay" : "CarPlay: starting");   /* nbt_carplay goes on */
    s->carplay = child_spawn(args, 0, cpname);
    setenv("LD_LIBRARY_PATH", CINEMO_LIBRARY_PATH, 1);
    report("running", s->session);
    return 1;
}

/* until nbt_carplay or nbt_decoder ends; the run's length in ms */
static long long carplay_run(Service* s)
{
    long long began, ran;
    began = ms();
    while (!stopping && alive(&s->carplay) && alive(&s->ndec)) {
        usleep(200000);
        keep_reported(s->session);
    }
    report("draining", s->session);
    end(&s->carplay);
    unlink(RAM3_BT_OFF);   /* nbt_knob: the NBT's Bluetooth audio for this iPhone back on */
    unlink(RAM3_PHONECALL);
    /* the run's length is taken before the journal's reads and writes, which must not turn an early run into
     * a good one */
    ran = ms() - began;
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
            journal("iphone left alone until unplugged: 3 early runs, bus=%d dev=%d", s->bus, s->device);
        }
        else {
            printf("[native] not left alone: no single iPhone found just now\n");
            journal("iphone not left alone after 3 early runs: no single iPhone found just now");
        }
        s->carplay_failures = 0;
    }
}

/* an iPhone: nbt_carplay does everything itself (USB, pairing, iAP2, AirPlay) and writes the picture into
 * annexb.fifo; after three short runs in a row the iPhone is left alone until it is unplugged */
static void carplay_session(Service* s)
{
    char cpname[40];
    long long ran;
    const char* kind = s->type == PHONE_BRIDGE ? "carplay-wireless" : "carplay";   /* for the journal */
    if (!carplay_start(s, kind, cpname, sizeof(cpname)))
        return;
    ran = carplay_run(s);
    session_end_noted(s->session, kind, ran, &s->carplay, cpname);
    noted(&s->ndec, "nbt_decoder");   /* if it ended under the session */
    if (s->type == PHONE_BRIDGE) {
        if (!stopping)
            sleep(2);
        return;
    }
    carplay_early_runs(s, ran);
    if (!stopping)
        sleep(2);
}

/* what the phone loop does after a step: go on with this phone, try again from the top, or stop */
enum { LOOP_ON, LOOP_NEXT, LOOP_STOP };

/* switch a normal-mode phone to accessory mode; it then reappears as 18d1:2d00/2d01 */
static int switch_to_accessory(Service* s)
{
    Child sw;
    char* args[] = {"./oneplus_native", "--switch-aa", s->bus_text, s->device_text, 0};
    char id[16];
    report("connecting", s->session);
    step("Android phone found: switching to Android Auto");
    snprintf(id, sizeof(id), "%04x:%04x", found_v, found_p);
    setenv("NBT_PHONE_ID", id, 1);
    snprintf(s->bus_text, sizeof(s->bus_text), "%d", s->bus);
    snprintf(s->device_text, sizeof(s->device_text), "%d", s->device);
    sw = child_spawn(args, 0, "switch.log");
    while (!stopping && alive(&sw))
        usleep(100000);
    end(&sw);
    if (stopping)
        return LOOP_STOP;
    /* no AOA answer: not an Android phone (USB stick, other device), left alone until it is unplugged */
    if (!log_has("switch.log", "AOA_PROTOCOL_OK")) {
        ignore_dev(s->bus, s->device, found_v, found_p);
        report("unsupported_device", s->session);
        sleep(1);
        return LOOP_NEXT;
    }
    sleep(1);
    if (find_phone(&s->bus, &s->device) != PHONE_ACCESSORY) {
        ++s->attempts;
        return LOOP_NEXT;
    }
    return LOOP_ON;
}

/* a new Android Auto session: its count, journal line and the stock player's leftovers */
static void android_start(Service* s)
{
    report("connecting", s->session);
    ++s->attempts;
    ++s->session;
    s->sess_bus = s->bus;
    s->sess_device = s->device;
    report("starting_decoder", s->session);
    journal("session %u start kind=android bus=%d dev=%d", s->session, s->bus, s->device);
    old_logs(s->session);
    step("Android Auto: starting the picture decoder");
    drain(s->guard);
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
    setenv("LD_LIBRARY_PATH", SYSTEM_LIBRARY_PATH, 1);
    s->hwv = child_spawn(args, 0, hwname);
    setenv("LD_LIBRARY_PATH", CINEMO_LIBRARY_PATH, 1);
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
        long long limit = ms() + 10000;
        while (!stopping && access("http.ready", F_OK) && alive(&s->http) && alive(&s->decoder) && ms() < limit)
            usleep(100000);
    }
    /* the decoder already crops to the content rows (-vr), so the window is the plain 800x480 output;
     * viewport x,y,w,h on the 1280x480 display: centred (240,0) or left edge (0,0, iDrive stays visible) */
    if (s->hw && !stopping)
        start_hwvideo(s);
}

static void android_video_chain(Service* s)
{
    if (s->dmode) {
        /* nbt_decoder reads the FIFO itself and creates http.ready when it waits for a writer; it is started
         * once and kept, because starting and killing it per session froze the iDrive display */
        decoder_ready(&s->ndec, s->ndargv, s->session);
    } else if (!s->live)
        legacy_chain(s);
}

/* oneplus_native --capture-video: the Android Auto session */
static void capture_start(Service* s)
{
    char* args[] = {"./oneplus_native", "--capture-video", s->bus_text, s->device_text, 0};
    snprintf(s->bus_text, sizeof(s->bus_text), "%d", s->bus);
    snprintf(s->device_text, sizeof(s->device_text), "%d", s->device);
    {
        char capname[40];
        snprintf(capname, sizeof(capname), "capture-%u.log", s->session);
        unlink(RAM3_MEDIA); /* the phone's media state, written anew by this session */
        unlink(RAM3_NOWPLAYING); // its title, likewise
        unlink(RECONNECT_FILE);   /* first: a change after this goes with a new request */
        interface_dpi();
        drive_side();
        step("Android Auto: connecting");   /* oneplus_native goes on (aa_video_capture.cpp, the core) */
        s->capture = child_spawn(args, 0, capname);
        s->capture_began = ms();
    }
}

/* until the session or a program of its chain ends, or the plugin asks for a new connection */
static void capture_wait(Service* s)
{
    long long began = ms();
    s->reconnect = 0;
    while (!stopping && alive(&s->capture) && (s->dmode ? alive(&s->ndec) : alive(&s->http)) &&
           (s->live || s->dmode || (alive(&s->decoder) && (s->hw || alive(&s->frames))))) {
        usleep(200000);
        keep_reported(s->session);
        if (access(RECONNECT_FILE, F_OK) == 0) {
            unlink(RECONNECT_FILE);
            s->reconnect = 1;
            printf("[native] a new DPI for session %u: it ends, the phone connects again\n", s->session);
            break;
        }
    }
    /* a session that ran for a minute is a good one: its end does not count as a failed attempt */
    if (ms() - began >= 60000)
        s->attempts = s->resets = 0;
}

static void android_capture(Service* s)
{
    /* the Android Auto session itself (old live mode: nbt_live_file, kept in 'http', runs all the time) */
    if (!stopping && (s->dmode ? (!access("http.ready", F_OK) && alive(&s->ndec))
                      : s->live ? alive(&s->http)
                                : (!access("http.ready", F_OK) && alive(&s->decoder) && alive(&s->http)))) {
        capture_start(s);
        report("running", s->session);
        capture_wait(s);
    }
}

static void android_teardown(Service* s)
{
    /* tear the chain down, video window first, so iDrive is visible again */
    report("draining", s->session);
    end(&s->hwv);
    if (s->center)
        hmi_visible();
    end(&s->capture);
    if (!s->live)
        end(&s->http);
    {
        long long limit = ms() + 3000;
        while (alive(&s->decoder) && ms() < limit)
            usleep(20000);
    }
    end(&s->decoder);
    {
        long long limit = ms() + 2000;
        while (alive(&s->frames) && ms() < limit)
            usleep(20000);
    }
    end(&s->frames);
    drain(s->guard);
    if (!s->live && !s->dmode)
        unlink("http.ready");
    /* Clear only the FIFO bytes left by this completed session (live mode: nbt_live_file owns the FIFO reader;
     * decoder mode: nbt_decoder keeps reading it). */
    if (!s->live && !s->dmode) {
        int fd = open("annexb.fifo", O_RDONLY | O_NONBLOCK);
        if (fd >= 0) {
            drain(fd);
            close(fd);
        }
    }
}

static void android_noted(Service* s)
{
    /* journal, once the chain is down: the session's program, then every other program that ended with it */
    session_end_noted(s->session, "android", ms() - s->capture_began, &s->capture, 0);
    noted(&s->hwv, "nbt_hwvideo");
    noted(&s->http, s->live ? "nbt_live_file" : "fifo_http");
    noted(&s->decoder, "decode_runner");
    noted(&s->frames, s->wal ? "nbt_wal_present" : "native_frames");
    noted(&s->ndec, "nbt_decoder");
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
static void android_session(Service* s)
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

/* every program ended except a kept nbt_decoder, the FIFOs and the lock gone, the last state and journal lines */
static void finish(Service* s)
{
    end(&s->carplay);
    /* nbt_decoder stays for the next service run (keep_decoder) */
    if (s->dmode && alive(&s->ndec))
        s->kept = 1;
    else
        end(&s->ndec);
    end(&s->hwv);
    if (s->center)
        hmi_visible();
    end(&s->capture);
    end(&s->http);
    end(&s->decoder);
    end(&s->frames);
    end(&s->knob);
    end(&s->lease);
    unlink("input.fifo");
    if (s->guard >= 0) {
        drain(s->guard);
        close(s->guard);
    }
    if (!s->kept && access("decoder.pid", F_OK) != 0) {   /* decoder.pid: not taken over yet (an early end) */
        unlink("annexb.fifo");
        unlink("http.ready");
    }
    unlink("raw.fifo");
    unlink("service.lock");
    report("stopped", s->session);
    unlink(HMI_STATE_FILE);
    noted(&s->carplay, "nbt_carplay");
    noted(&s->ndec, "nbt_decoder");
    noted(&s->hwv, "nbt_hwvideo");
    noted(&s->capture, "oneplus_native");
    noted(&s->http, s->live ? "nbt_live_file" : "fifo_http");
    noted(&s->decoder, "decode_runner");
    noted(&s->frames, s->wal ? "nbt_wal_present" : "native_frames");
    noted(&s->knob, "nbt_knob");
    noted(&s->lease, "accessory_window");
    journal("service stop sessions=%u by=%s kept_decoder=%d", s->session, stopping ? "signal" : "self", s->kept);
}

/* the previous run's nbt_decoder, the reboot flag and CarPlay mode */
static void decoder_and_carplay(Service* s)
{
    keep_decoder(&s->ndec, s->ndargv, s->dmode);
    g_reboot = access("reboot.required", F_OK) == 0;   /* RAM: until the next boot */

    g_carplay = s->dmode && access("nbt_carplay", X_OK) == 0 && access("carplay.off", F_OK) != 0;
    if (g_carplay)
        printf("[native] CarPlay mode: an iPhone starts nbt_carplay\n");
    journal("mode decoder=%d carplay=%d", s->dmode, g_carplay);
}

/* one phone after the other until the service is stopped or accessory_window ended */
static void phone_loop(Service* s)
{
    while (!stopping && alive(&s->lease)) {
        if (gate_closed(s))
            continue;
        s->type = find_phone(&s->bus, &s->device);
        if (!s->type) {
            no_phone(s);
            continue;
        }
        s->absent_since = 0;
        if (s->type == PHONE_CARPLAY || s->type == PHONE_BRIDGE) {
            carplay_session(s);
            continue;
        }
        if (s->attempts > 0) {
            retry_phone(s);
            continue;
        }

        if (s->type == PHONE_NORMAL) {
            const int next = switch_to_accessory(s);
            if (next == LOOP_STOP)
                break;
            if (next == LOOP_NEXT)
                continue;
        }
        android_session(s);
    }
}

int main(int argc, char** argv)
{
    Service service = {.sess_bus = -1, .sess_device = -1, .guard = -1, .dmode_sharp = 1, .dmode_want60 = 1};
    Service* s = &service;
    (void)argv;

    if (claim(argc))
        return 2;
    own_log_appends();
    journal("service start pid=%d", (int)getpid());
    if (open_fifos(s))
        goto done;

    /* environment for oneplus_native and the NBT-AAD core */
    tls_environment();
    phone_environment();
    audio_environment();

    /* mode switches are files in the runtime directory (see README.md, Mode files) */

    read_shadow(s);
    read_wal(s);
    picture_modes(s);
    decoder_mode(s);

    decoder_and_carplay(s);

    /* processes that run for the whole service life */
    if (s->live && start_live_file(s))
        goto done;
    if (start_window(s))
        goto done;
    start_knob(s);

    /* right after boot the phone is not touched until "MARKER HMIReady" is in the system log, plus decoder.delay
     * seconds, because a decoder started earlier never gets stable uploads (see README.md, Decoder mode at boot) */
    if (s->dmode && ms() < 90000)
        wait_for_hmi_ready(s);

    phone_loop(s);

done:
    finish(s);
    return 0;
}
