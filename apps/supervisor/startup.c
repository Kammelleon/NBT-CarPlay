/* the FIFOs and the programs that run for the whole service life */
#include <sys/stat.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include "apps/supervisor/startup.h"
#include "apps/supervisor/child.h"
#include "apps/supervisor/clock.h"
#include "apps/supervisor/status.h"
#include "apps/supervisor/stop.h"
#include "core/contract/ram3_phone.h"

/* the FIFOs and the reader kept open on raw.fifo; -1 = the service cannot run */
int open_fifos(Service* s)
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

/* old live mode: nbt_live_file, kept in 'http', runs all the time; -1 = it did not get ready */
int start_live_file(Service* s)
{
    char* args[] = {"./nbt_live_file", "--path", s->shadow, "--fifo", "annexb.fifo", "--ready", "http.ready",
                    "--seconds", "0", 0};
    unlink("http.ready");
    s->http = child_spawn(args, 0, "live_file.log");
    {
        long long limit = clock_ms() + 5000;
        while (!stopping && access("http.ready", F_OK) && child_alive(&s->http) && clock_ms() < limit)
            usleep(100000);
    }
    if (access("http.ready", F_OK) || !child_alive(&s->http))
        return -1;
    return 0;
}

/* accessory_window keeps the stock USB stack away from the phone; -1 = it ended at once */
int start_window(Service* s)
{
    {
        char* args[] = {"./accessory_window", "--owned-window", 0};
        s->lease = child_spawn(args, 0, "window.log");
    }
    usleep(500000);
    if (!child_alive(&s->lease))
        return -1;
    return 0;
}

void start_knob(Service* s)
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
        spawn_with_libraries(&s->knob, SYSTEM_LIBRARY_PATH, args, "knob.log");
    }
}

void wait_for_hmi_ready(unsigned session)
{
    long grace = 2;
    FILE* f = fopen("decoder.delay", "r");
    if (f) {
        long v;
        if (fscanf(f, "%ld", &v) == 1 && v >= 0 && v <= 60)
            grace = v;
        fclose(f);
    }
    while (!stopping && clock_ms() < 60000 && system("sloginfo 2>/dev/null | grep -q 'MARKER HMIReady'") != 0) {
        status_report("waiting_for_hmi", session);
        usleep(500000);
    }
    {
        long long until = clock_ms() + grace * 1000;
        while (!stopping && clock_ms() < until)
            usleep(100000);
    }
}
