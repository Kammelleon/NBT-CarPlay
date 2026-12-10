// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the CarPlay-only call mode: one focus up, down and its progress

#include "apps/knob/knob.hpp"
#include "apps/knob/fifo.hpp"
#include "apps/knob/tel.hpp"
#include "core/base/clock.h"
#define printf stamped

namespace knob {
// up: registrations, RegisterResponses, RequestFocus (the rest in telFocusStep). False: not even sent.
bool telFocusUp(TelFocus& f) {
    f.regId = ++g_amRegNext;
    f.startAudio = f.setAudible = f.stopAudio = f.error = 0;
    pthread_mutex_lock(&g_amMx);
    bool ok = g_am.attached();
    for (uint32_t k = 0; ok && k < 8; ++k) {
        std::vector<uint8_t> none;
        ok = g_amReg == AM_REG_HEADER ? g_am.sendStream(0x101u, 0x80000000u + k, none, f.regId)
                                      : g_am.setNotification(0x80000000u + k);
    }
    pthread_mutex_unlock(&g_amMx);
    printf("[Tel] %s: info ids 0x80000000..7 registered (id %u): %s\n", f.name, f.regId, ok ? "sent" : "FAILED");
    if (!ok) return false;
    f.step = 1;                          // held from here on (kTelHeld before the requests)
    telHeldWrite();
    if (!amSend(5, f, true, "RegisterResponses")) { f.step = 0; telHeldWrite(); return false; }
    f.ours = true;
    if (!amSend(2, f, false, "RequestFocus")) {
        amSend(8, f, true, "UnregisterResponses");
        f.step = 0;
        telHeldWrite();
        return false;
    }
    f.at = clock_ms();
    return true;
}

void telFocusDown(TelFocus& f, const char* why) {
    if (f.step == 0 || f.step == 4) return;
    printf("[Tel] %s down (%s)\n", f.name, why);
    amSend(3, f, false, "ReleaseFocus");
    f.step = 4;
    f.at = clock_ms();
}

// main thread: one focus's progress; returns 1 when it came up now, -1 when it failed now, 0 otherwise
int telFocusStep(TelFocus& f) {
    const long long now = clock_ms();
    if (f.step == 4) {   // releasing: StopAudio or 1.5 s (logged only), then UnregisterResponses
        if (f.stopAudio || now - f.at >= 1500) {
            printf("[Tel] %s released (%s)\n", f.name, f.stopAudio ? "StopAudio" : "no StopAudio in 1.5 s");
            amSend(8, f, true, "UnregisterResponses");
            f.step = 0;
            telHeldWrite();
        }
        return 0;
    }
    if (f.step == 0) {
        if (f.ours && !f.inTable) f.ours = false;   // our connection has left the table
        return 0;
    }
    if (f.error) { telFocusDown(f, "ErrorAudio"); return -1; }
    if (f.step == 1) {
        if (f.startAudio) {
            if (!amSend(4, f, false, "MakeAudible")) { telFocusDown(f, "MakeAudible not sent"); return -1; }
            f.step = 2;
            f.at = now;
        } else if (now - f.at >= 3000) { telFocusDown(f, "no StartAudio in 3 s"); return -1; }
    } else if (f.step == 2) {
        if (f.setAudible) {
            f.step = 3;
            printf("[Tel] %s up (connection %03X)\n", f.name, f.source == 0x80 ? 0x093 : 0x090);
            return 1;
        }
        if (now - f.at >= 3000) { telFocusDown(f, "no SetAudible in 3 s"); return -1; }
    }
    return 0;
}
}  // namespace knob
