// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the phone plays on another source; the source back when a session ends

#include "apps/knob/knob.hpp"
#include "apps/knob/fifo.hpp"
#include "apps/knob/prompt.hpp"
#include "apps/knob/session.hpp"
#include "apps/knob/source.hpp"
#include "core/base/clock.h"
#define printf stamped

namespace knob {
// main thread, every 200 ms until done: the service's public state
bool g_playAux = true;
int g_prevMedia = -1;           // -1 = not read yet (the first read is only the starting point)
long long g_mediaNextCheck = 0;

void playSwitchIfNeeded(nbt::most::Client& most) {
    if (!g_playAux) return;
    const long long now = clock_ms();
    if (now < g_mediaNextCheck) return;
    g_mediaNextCheck = now + 200;
    // Google Assistant: its reply plays over b8 without a source switch; a "playing" that starts in the voice session
    // (music asked for) is taken once it is over
    if (access(kVoice, F_OK) == 0) return;
    const int st = mediaState(), prev = g_prevMedia;
    g_prevMedia = st;
    if (prev < 0 || st != 2 || prev == 2) return;                // only the change to "playing"
    if (g_lastSource == -1 || g_lastSource == (int)g_auxSource || !sessionRunning()) return;   // -2 (no source): switch
    printf("[Source] phone plays while the source is %02X\n", g_lastSource < 0 ? 0xFF : g_lastSource);
    requestSource(most, g_auxSource);
}

// "Restore audio source": when a session ends, the source it started on comes back, see README.md, Restore audio source
const char* const kRestoreSourceOff = "/var/opt/hmi/data/rw/NbtAndroidAutoRT/restore-source-off";
static bool g_sessionUp = false;               // the last state seen (sessionRunning)
static long long g_sessionDownMs = -100000;    // when it went down (0 while up)
static int g_sourceAtStart = -1;           // the main source when the session started (-1 unknown / nothing to restore)
static long long g_restoreNextCheck = 0;

void restoreSourceIfNeeded(nbt::most::Client& most) {
    const long long now = clock_ms();
    if (now < g_restoreNextCheck) return;
    g_restoreNextCheck = now + 500;
    const bool up = sessionRunning();
    if (up && !g_sessionUp) {
        if (now - g_sessionDownMs > 5000) {                       // a new session (not a short drop)
            int at = g_lastSource;
            // already on Android Auto's source through our own switch of the last 3 s (the phone started playing
            // right away): the source before that switch
            if (at == (int)g_auxSource && now - g_ourSourceRequestMs < 3000) at = g_sourceBeforeOurSwitch;
            g_sourceAtStart = at == (int)g_auxSource ? -1 : at;   // -2 none, -1 nothing to do
            printf("[Source] session started on %s\n", g_sourceAtStart == -1 ? "Android Auto's source / unknown" :
                   g_sourceAtStart == -2 ? "no source" : "the source before");
            if (g_sourceAtStart >= 0) printf("[Source] source at session start: %02X\n", g_sourceAtStart);
        }
        g_sessionDownMs = 0;
    } else if (!up && g_sessionUp) {
        g_sessionDownMs = now;
    }
    g_sessionUp = up;
    if (up || g_sessionDownMs == 0 || now - g_sessionDownMs < 5000 || g_sourceAtStart == -1) return;
    const int restore = g_sourceAtStart;
    g_sourceAtStart = -1;                                          // once per session
    if (access(kRestoreSourceOff, F_OK) == 0) return;
    if (g_lastSource != (int)g_auxSource) {
        printf("[Source] session over, source %02X is not Android Auto's: nothing to restore\n",
               g_lastSource < 0 ? 0xFF : g_lastSource);
        return;
    }
    if (restore == -2) {
        const unsigned h = connectionCmd(most, 0x054, g_auxSource);
        printf("[Source] session over: no source before, remove %02X (handle %04X)\n", g_auxSource, h);
    } else {
        printf("[Source] session over: back to %02X\n", restore);
        requestSource(most, (unsigned)restore);
    }
}
}  // namespace knob
