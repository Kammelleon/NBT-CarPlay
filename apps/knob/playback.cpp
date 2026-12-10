// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: Listen to audio, and Resume playback when coming back

#include "apps/knob/knob.hpp"
#include "apps/knob/call.hpp"
#include "apps/knob/fifo.hpp"
#include "apps/knob/session.hpp"
#include "apps/knob/source.hpp"
#include "core/base/clock.h"
#define printf stamped

namespace knob {
// "Listen to audio" (HMI plugin): the source goes to Android Auto's / CarPlay's and the phone plays, never a pause
const char* const kListen = RAM3_LISTEN;
const char* const kAuxSourceFile = RAM3_AUXSOURCE;
void listenIfNeeded(nbt::most::Client& most) {
    if (unlink(kListen) != 0) return;
    if (!sessionRunning()) { printf("[Knob] listen: no session\n"); return; }
    const int st = mediaState();
    const bool onAux = g_lastSource == (int)g_auxSource;
    printf("[Knob] listen: source %02X, phone media state %d\n", g_lastSource < 0 ? 0xFF : g_lastSource, st);
    if (!onAux) {
        requestSource(most, g_auxSource);
        if (st == 2) return;                                       // already playing
        if (g_wePaused && g_auxResume) return;                     // the back-to-AUX resume (onSource) starts it
        g_prevMedia = 2;                                           // our own play: no second switch request
        g_mediaNextCheck = clock_ms() + 3000;
    } else if (st == 2) return;                                    // on it and playing: nothing to do
    // never a pause: CarPlay gets PLAY 126 (nothing when it already plays); Android Auto PLAY_PAUSE 85 only when not
    // playing (126 drops its session)
    const unsigned key = carPlaySession() ? 126 : 85;
    if (noPlayInCall("LISTEN_PLAY")) return;
    wheelKeyLine(key, 1, "LISTEN_PLAY");
    wheelKeyLine(key, 0, "LISTEN_PLAY");
}

// "Resume playback when coming back": when the phone played on our source as we left and does not on return, the source
// goes back to ours and it plays; not during a call, never a manual pause on our own source
const char* const kResumeBackOff = "/var/opt/hmi/data/rw/NbtAndroidAutoRT/resume-back-off";
static bool g_wasVisible = false;
static bool g_playingWhenLeft = false;
void resumeBackIfNeeded(nbt::most::Client& most) {
    const bool running = sessionRunning();
    if (!running) { g_wasVisible = false; g_playingWhenLeft = false; return; }
    const bool visible = access(RAM3_HIDDEN, F_OK) != 0;
    if (visible == g_wasVisible) return;
    g_wasVisible = visible;
    const long long now = clock_ms();
    pthread_mutex_lock(&g_auxMx);
    const bool wePaused = g_wePaused;
    const long long auxLeftMs = g_auxLeftMs;
    pthread_mutex_unlock(&g_auxMx);
    if (!visible) {
        const int st = mediaState();
        g_playingWhenLeft = (g_lastSource == (int)g_auxSource && st == 2) || (wePaused && now - auxLeftMs < 3000);
        return;
    }
    const bool wasPlaying = g_playingWhenLeft;
    g_playingWhenLeft = false;
    if (!wasPlaying || access(kResumeBackOff, F_OK) == 0) return;
    const int st = mediaState();
    const bool onAux = g_lastSource == (int)g_auxSource;
    if (onAux && st == 2) return;
    if (noPlayInCall("RESUME_BACK")) return;
    if (!onAux) {
        printf("[Source] back in %s (was playing when left, source %02X, media %d): resuming\n",
               carPlaySession() ? "CarPlay" : "Android Auto", g_lastSource < 0 ? 0xFF : g_lastSource, st);
        requestSource(most, g_auxSource);
        if (st == 2) return;
        if (wePaused && g_auxResume) return;   // onSource (AUX_BACK_PLAY) starts it once our source is up
        g_prevMedia = 2;
        g_mediaNextCheck = now + 3000;
        const unsigned key = carPlaySession() ? 126 : 85;
        wheelKeyLine(key, 1, "RESUME_BACK");
        wheelKeyLine(key, 0, "RESUME_BACK");
    } else if (wePaused) {
        pthread_mutex_lock(&g_auxMx);
        const bool stillPaused = g_wePaused;
        g_wePaused = false;
        pthread_mutex_unlock(&g_auxMx);
        if (!stillPaused) return;
        printf("[Source] back in %s (was playing when left, media %d): resuming\n",
               carPlaySession() ? "CarPlay" : "Android Auto", st);
        const unsigned key = carPlaySession() ? 126 : 85;
        wheelKeyLine(key, 1, "RESUME_BACK");
        wheelKeyLine(key, 0, "RESUME_BACK");
    }
}
}  // namespace knob
