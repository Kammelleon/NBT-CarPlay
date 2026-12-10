// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: calls over the phone's music: pause and play again; the iPhone's call state

#include "apps/knob/knob.hpp"
#include "apps/knob/bluetooth.hpp"
#include "apps/knob/call.hpp"
#include "apps/knob/fifo.hpp"
#include "apps/knob/session.hpp"
#include "apps/knob/source.hpp"
#include "apps/knob/voice.hpp"
#include "core/base/clock.h"
#define printf stamped

namespace knob {
// the iPhone's call state, from ringing or dialling to the end (see README.md, The iPhone's call state)
const char* const kPhoneCall = RAM3_PHONECALL;
// every play we send on our own asks this first; the driver's own keys are not touched
bool noPlayInCall(const char* what) {
    if (access(kPhoneCall, F_OK) != 0) return false;
    printf("[Call] %s: not during the iPhone's call\n", what);
    return true;
}
bool telCallNow() { return g_telMode && access(kPhoneCall, F_OK) == 0; }
bool telModeOn() { return g_telMode; }
// TEL / PHONE in the CarPlay-only call mode open CarPlay's Phone app, see README.md, Redirect buttons to the phone
const char* const kTelToCp = "/var/opt/hmi/data/rw/NbtAndroidAutoRT/tel-to-carplay";

// a short voice button press pauses the phone while the car's voice dialog mutes the music, a call does the same:
// see README.md, Voice dialog and calls over Android Auto music
bool g_callPause = true;
static bool g_callActive = false, g_callPaused = false;   // under g_voiceMx
bool isCallConnection(unsigned id) { return id == 0x090 || id == 0x093; }

// the call ends once the table has had no call and no other interrupting connection (not a main source, not our
// b8) for 2 s
static long long g_callGoneMs = 0;              // under g_voiceMx: the call connection left the table (0 = still there)
// CarPlay: only another phone's call pauses its music (Pause 127, Play 126 after); the iPhone's call state decides,
// 1.5 s after the call connection came
static long long g_callCpCheckMs = 0;                 // under g_voiceMx: when to decide (0 = nothing to decide)
static bool g_callCpPaused = false;                // under g_voiceMx: that pause was CarPlay's (Play 126 after, not 85)

// under g_voiceMx: the call is over
static void callOver() {
    g_callActive = false;
    g_callGoneMs = 0;
    g_callCpCheckMs = 0;
    unlink(RAM3_CALL);
    const int st = mediaState();
    if (g_callPaused) {
        g_callPaused = false;
        const bool play = sessionRunning() && g_lastSource == (int)g_auxSource && st != 2;
        const unsigned key = g_callCpPaused ? 126 : 85;
        g_callCpPaused = false;
        printf("[Call] call over: phone media state %d%s\n", st, play ? ", play again" : ", nothing to do");
        if (play && !noPlayInCall("CALL_RESUME")) {
            wheelKeyLine(key, 1, "CALL_RESUME"); wheelKeyLine(key, 0, "CALL_RESUME");
        }
    } else {
        printf("[Call] call over\n");
    }
}

// from onSource: a call connection in the table (call = its id, -1 none); other: another interrupting connection is
// in it (not a main source, not our b8)
void callState(int call, bool other) {
    pthread_mutex_lock(&g_voiceMx);
    if (g_callActive) {
        if (call >= 0 || other) {
            if (g_callGoneMs) printf("[Call] call still on (connection %03X)\n", call >= 0 ? call : 0xfff);
            g_callGoneMs = 0;
        } else if (!g_callGoneMs) {
            g_callGoneMs = clock_ms();
            printf("[Call] call connection gone: the call is over if it stays gone for 2 s\n");
        }
        pthread_mutex_unlock(&g_voiceMx);
        return;
    }
    if (call < 0) { pthread_mutex_unlock(&g_voiceMx); return; }
    g_callActive = true;
    g_callGoneMs = 0;
    // the HMI plugin sends iDrive's call screen back while Android Auto was on screen (aa_entry_plugin, kCall)
    if (FILE* cf = fopen(RAM3_CALL, "w")) fclose(cf);
    const int st = mediaState();
    if (carPlaySession()) {   // the iPhone's own call or another phone's: decided in 1.5 s (callIfNeeded)
        g_callCpCheckMs = clock_ms() + 1500;
        printf("[Call] call (connection %03X): CarPlay: the iPhone's own call or another phone's, decided in 1.5 s\n",
               call);
    } else if (g_callPause && !g_voicePaused && sessionRunning() && g_lastSource == (int)g_auxSource && st == 2) {
        printf("[Call] call (connection %03X): pause the phone until it is over\n", call);
        wheelKeyLine(85, 1, "CALL_PAUSE");
        wheelKeyLine(85, 0, "CALL_PAUSE");
        g_callPaused = true;
    } else {
        printf("[Call] call (connection %03X), source %02X, phone media state %d: nothing to pause\n", call,
               g_lastSource < 0 ? 0xFF : g_lastSource, st);
    }
    pthread_mutex_unlock(&g_voiceMx);
}

// main thread: the call connection has stayed gone for 2 s
void callIfNeeded() {
    pthread_mutex_lock(&g_voiceMx);
    if (g_callActive && g_callCpCheckMs && clock_ms() >= g_callCpCheckMs) {
        g_callCpCheckMs = 0;
        const int st = mediaState();
        if (access(kPhoneCall, F_OK) == 0) {
            printf("[Call] the iPhone's own call: its music left to the iPhone\n");
        } else if (g_callPause && !g_voicePaused && sessionRunning() && g_lastSource == (int)g_auxSource && st == 2) {
            printf("[Call] another phone's call: pause CarPlay until it is over\n");
            wheelKeyLine(127, 1, "CALL_PAUSE");
            wheelKeyLine(127, 0, "CALL_PAUSE");
            g_callPaused = true;
            g_callCpPaused = true;
        } else {
            printf("[Call] another phone's call, source %02X, phone media state %d: nothing to pause\n",
                   g_lastSource < 0 ? 0xFF : g_lastSource, st);
        }
    }
    if (g_callActive && g_callGoneMs && clock_ms() - g_callGoneMs >= 2000)
        callOver();
    pthread_mutex_unlock(&g_voiceMx);
}
}  // namespace knob
