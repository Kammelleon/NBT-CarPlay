// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the controller's BACK key: to the phone, to iDrive, or Android Auto to the front

#include "apps/knob/knob.hpp"
#include "apps/knob/controller.hpp"
#include "apps/knob/fifo.hpp"
#include "apps/knob/hmi_keys.hpp"
#include "apps/knob/knob_keys.hpp"
#include "apps/knob/session.hpp"
#include "core/base/clock.h"
#define printf stamped

namespace knob {
// a short BACK on the release: to the phone; no session: the main page is in full screen too, which keeps BACK
// from iDrive, so a short BACK is sent again as a long one
static void backShort() {
    if (!sessionRunning()) {
        pthread_mutex_lock(&g_backMx);
        leaveForIdrive(0x02, "BACK");
        pthread_mutex_unlock(&g_backMx);
        printf("[Knob] BACK (short), no session: for iDrive\n");
        return;
    }
    wheelKeyLine(nbt::AAK_BACK, 1, "BACK (short)");
    wheelKeyLine(nbt::AAK_BACK, 0, "BACK (short)");
}

// BACK on the Android Auto page: short goes to the phone (on the release), long to iDrive (tuiKeysIfNeeded)
// BACK elsewhere is iDrive's; held long it brings Android Auto to the front ("Hold BACK to show"); true: handled
bool knobBackKey(const nbt::car::CcsEvent& ev) {
    // our own BACK (sendHmiKey, for the HMI plugin) comes back here too: iDrive's, never the phone's
    if (ownKey(ev)) {
        printf("[Knob] BACK %s: our own (HMI plugin), not for the phone\n", ev.down ? "down" : "up");
        pthread_mutex_lock(&g_backMx);
        g_backHeld = false;
        pthread_mutex_unlock(&g_backMx);
        return true;
    }
    const bool hidden = access(RAM3_HIDDEN, F_OK) == 0;
    // "Hold BACK button to open CarPlay / Android Auto": with or without a session (the page shows its status)
    const bool mayShow = ev.down && !ev.cancel && hidden &&
                         access("/var/opt/hmi/data/rw/NbtAndroidAutoRT/hold-back-off", F_OK) != 0;
    pthread_mutex_lock(&g_backMx);
    if (mayShow) { g_backOutHeld = true; g_backOutDownMs = clock_ms(); }
    else if (!ev.down) g_backOutHeld = false;
    if (ev.down && !ev.cancel && !hidden) {
        g_backHeld = true; g_backLong = false; g_backDownMs = clock_ms();
        pthread_mutex_unlock(&g_backMx);
        return true;
    }
    if (!ev.down && g_backHeld) {
        const bool wasLong = g_backLong;
        g_backHeld = false;
        pthread_mutex_unlock(&g_backMx);
        if (!wasLong && !ev.cancel) backShort();
        return true;
    }
    pthread_mutex_unlock(&g_backMx);
    return false;
}
}  // namespace knob
