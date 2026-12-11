/* the end of a service run */
#include <stdio.h>
#include <unistd.h>

#include "apps/supervisor/finish.h"
#include "plugins/android-auto/launch/android_chain.h"
#include "core/supervisor/child.h"
#include "core/supervisor/ended.h"
#include "core/supervisor/journal.h"
#include "core/supervisor/status.h"
#include "core/supervisor/stop.h"

/* every program ended except a kept nbt_decoder, the FIFOs and the lock gone, the last state and journal lines */
void service_finish(Service* s)
{
    child_end(&s->carplay);
    /* nbt_decoder stays for the next service run (keep_decoder) */
    if (s->dmode && child_alive(&s->ndec))
        s->kept = 1;
    else
        child_end(&s->ndec);
    child_end(&s->hwv);
    if (s->center)
        hmi_visible();
    child_end(&s->capture);
    child_end(&s->http);
    child_end(&s->decoder);
    child_end(&s->frames);
    child_end(&s->knob);
    child_end(&s->lease);
    unlink("input.fifo");
    if (s->guard >= 0) {
        fifo_drain(s->guard);
        close(s->guard);
    }
    if (!s->kept && access("decoder.pid", F_OK) != 0) {   /* decoder.pid: not taken over yet (an early end) */
        unlink("annexb.fifo");
        unlink("http.ready");
    }
    unlink("raw.fifo");
    unlink("service.lock");
    status_report("stopped", s->session);
    unlink(HMI_STATE_FILE);
    ended_noted(&s->carplay, "nbt_carplay");
    ended_noted(&s->ndec, "nbt_decoder");
    ended_noted(&s->hwv, "nbt_hwvideo");
    ended_noted(&s->capture, "oneplus_native");
    ended_noted(&s->http, s->live ? "nbt_live_file" : "fifo_http");
    ended_noted(&s->decoder, "decode_runner");
    ended_noted(&s->frames, s->wal ? "nbt_wal_present" : "native_frames");
    ended_noted(&s->knob, "nbt_knob");
    ended_noted(&s->lease, "accessory_window");
    journal_add("service stop sessions=%u by=%s kept_decoder=%d", s->session, stopping ? "signal" : "self", s->kept);
}
