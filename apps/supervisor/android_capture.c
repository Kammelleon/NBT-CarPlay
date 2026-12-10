/* the Android Auto session itself: oneplus_native --capture-video until it ends */
#include <stdio.h>
#include <unistd.h>

#include "apps/supervisor/android_capture.h"
#include "apps/supervisor/car_config.h"
#include "apps/supervisor/child.h"
#include "apps/supervisor/clock.h"
#include "apps/supervisor/status.h"
#include "apps/supervisor/stop.h"
#include "core/contract/ram3_audio.h"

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

void android_capture(Service* s)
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
