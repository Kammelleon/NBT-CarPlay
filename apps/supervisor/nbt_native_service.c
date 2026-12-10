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
#include "apps/supervisor/words.h"
#include "apps/supervisor/runtime.h"
#include "apps/supervisor/startup.h"
#include "apps/supervisor/environment.h"
#include "apps/supervisor/modes.h"
#include "apps/supervisor/decoder_mode.h"
#include "apps/supervisor/phone_loop.h"
#include "apps/supervisor/carplay_session.h"
#include "apps/supervisor/android_session.h"
#include "apps/supervisor/android_capture.h"
#include "apps/supervisor/android_chain.h"
#include "core/contract/ram3_audio.h"
#include "core/contract/ram3_car.h"
#include "core/contract/ram3_package.h"
#include "core/contract/ram3_phone.h"
#include "core/contract/ram3_screen.h"

volatile sig_atomic_t stopping;

static void stopped(int signal_number)
{
    (void)signal_number;
    stopping = 1;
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
