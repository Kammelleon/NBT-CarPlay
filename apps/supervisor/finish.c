/* the end of a service run */
#include <stdio.h>
#include <unistd.h>

#include "apps/supervisor/finish.h"
#include "apps/supervisor/android_chain.h"
#include "apps/supervisor/child.h"
#include "apps/supervisor/ended.h"
#include "apps/supervisor/journal.h"
#include "apps/supervisor/status.h"
#include "apps/supervisor/stop.h"

/* every program ended except a kept nbt_decoder, the FIFOs and the lock gone, the last state and journal lines */
void finish(Service* s)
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
