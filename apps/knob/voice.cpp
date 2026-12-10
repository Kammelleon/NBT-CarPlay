// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the voice button: a short press pauses the phone while the car's voice dialog runs

#include "apps/knob/knob.hpp"
#include "apps/knob/call.hpp"
#include "apps/knob/fifo.hpp"
#include "apps/knob/session.hpp"
#include "apps/knob/source.hpp"
#include "apps/knob/voice.hpp"
#include "core/base/clock.h"
#define printf stamped

namespace knob {
static bool g_voiceHeld = false;
static long long g_voiceDownMs = 0;
bool g_voicePaused = false;
static bool g_voiceMuted = false;
static long long g_voicePausedMs = 0;
static int g_auxState = -1;            // Android Auto's source in the 100E table: 0 playing, 4 muted, -1 not in it
pthread_mutex_t g_voiceMx = PTHREAD_MUTEX_INITIALIZER;   // button and table: MOST thread; timer: main

static void voiceResume(const char* why) {
    g_voicePaused = false;
    const int st = mediaState();
    const bool play = sessionRunning() && g_lastSource == (int)g_auxSource && st != 2;
    printf("[Voice] %s: phone media state %d%s\n", why, st, play ? ", play again" : ", nothing to do");
    if (play && !noPlayInCall("VOICE_RESUME")) {
        wheelKeyLine(85, 1, "VOICE_RESUME"); wheelKeyLine(85, 0, "VOICE_RESUME");
    }
}

void onVoiceButton(const nbt::most::View& m) {
    if (m.len < 1) return;
    const uint8_t v = m.data[0];
    const long long t = clock_ms();
    if (v == 1) {                                  // pressed (copies for the other receivers: already held)
        if (!g_voiceHeld) { g_voiceHeld = true; g_voiceDownMs = t; }
        return;
    }
    if ((v != 0 && v != 3) || !g_voiceHeld) return; // 2 ignored; a release copy after the first one
    g_voiceHeld = false;
    if (v == 3 || t - g_voiceDownMs >= 750) return; // cancelled, or a long press (the Assistant)
    const int st = mediaState();
    pthread_mutex_lock(&g_voiceMx);
    if (g_voicePaused || !sessionRunning() || g_lastSource != (int)g_auxSource || st != 2) {
        printf("[Voice] short press: BMW voice control (source %02X, phone media state %d: no pause)\n",
               g_lastSource < 0 ? 0xFF : g_lastSource, st);
    } else {
        printf("[Voice] short press: BMW voice control, pause the phone until it is over\n");
        wheelKeyLine(85, 1, "VOICE_PAUSE");
        wheelKeyLine(85, 0, "VOICE_PAUSE");
        g_voicePaused = true;
        g_voiceMuted = g_auxState == 4;
        g_voicePausedMs = t;
    }
    pthread_mutex_unlock(&g_voiceMx);
}

// main thread: the dialog did not mute Android Auto's source within 4 s
void voiceIfNeeded() {
    pthread_mutex_lock(&g_voiceMx);
    if (g_voicePaused && !g_voiceMuted && clock_ms() - g_voicePausedMs > 4000)
        voiceResume("source not muted within 4 s");
    pthread_mutex_unlock(&g_voiceMx);
}

// from onSource: Android Auto's source muted / playing again / gone; other = the first connection in the table that is
// not a main source, -1 none
void voiceSourceState(int auxState, int other, const nbt::most::View& m) {
    pthread_mutex_lock(&g_voiceMx);
    if (auxState == g_auxState) { pthread_mutex_unlock(&g_voiceMx); return; }
    printf("[Voice] Android Auto source %02X: %s", g_auxSource,
           auxState == 0 ? "playing" : auxState == 4 ? "muted (interrupting connection)"
           : auxState < 0 ? "not in the table" : "other state");
    if (other >= 0) printf(", other connection %03X", other);
    printf(" (table:");
    for (size_t i = 2; i < m.len && i < 26; ++i) printf(" %02x", m.data[i]);
    printf(")\n");
    g_auxState = auxState;
    if (g_voicePaused) {
        if (auxState == 4) g_voiceMuted = true;
        else if (auxState == 0 && g_voiceMuted) voiceResume("voice dialog over");
        else if (auxState < 0) { g_voicePaused = false; printf("[Voice] Android Auto source left: no resume\n"); }
    }
    pthread_mutex_unlock(&g_voiceMx);
}
}  // namespace knob
