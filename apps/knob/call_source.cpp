// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: a call only over CarPlay: the source goes to CarPlay's for it and back

#include "apps/knob/knob.hpp"
#include "apps/knob/bluetooth.hpp"
#include "apps/knob/call.hpp"
#include "apps/knob/fifo.hpp"
#include "apps/knob/session.hpp"
#include "apps/knob/source.hpp"
#include "apps/knob/tel.hpp"
#include "apps/knob/wheel.hpp"
#include "core/base/clock.h"
#define printf stamped

namespace knob {
// a call only over CarPlay: the source goes to CarPlay's for it and back afterwards, see README.md, A call only over
// CarPlay
static bool g_callSwitched = false;            // we switched to CarPlay's source for the call
static int g_sourceBeforeCall = -1;            // the source then (-2 none)
static bool g_phoneSeen = false;               // kPhoneCall seen at the last check
static long long g_callSourceNext = 0;
static long long g_phoneSinceMs = 0;           // when kPhoneCall came
// in the CarPlay-only call mode the switch waits: not while a ring / call path is asked for or held, nor in the first
// 4 s of a call; only a call without the paths switches

void callSourceIfNeeded(nbt::most::Client& most) {
    const long long now = clock_ms();
    if (now < g_callSourceNext) return;
    g_callSourceNext = now + 200;
    const bool phone = access(kPhoneCall, F_OK) == 0 && sessionRunning();
    if (phone && !g_phoneSeen) { telAsk(most); g_phoneSinceMs = now; }   // a new call: ask the car's telephone
    g_phoneSeen = phone;
    const bool cpOnly = phone && telCpOnly() == 1 && access(RAM3_CALL, F_OK) != 0;
    if (cpOnly != g_cpOnly) printf("[Call] call only over CarPlay: %s\n", cpOnly ? "yes" : "no");
    g_cpOnly = cpOnly;
    if (cpOnly && !g_callSwitched) {
        if (g_lastSource == (int)g_auxSource || g_lastSource == -1) return;   // on it already / not known yet
        if (g_telMode && (g_telBusy || now - g_telBusyMs < 2000 || now - g_phoneSinceMs < 4000)) {
            static long long told = 0;
            if (g_telBusy && told != g_phoneSinceMs) {
                told = g_phoneSinceMs;
                printf("[Call] CarPlay-only call mode: the call is on our call path, the source stays %02X\n",
                       g_lastSource < 0 ? 0xFF : g_lastSource);
            }
            return;
        }
        g_sourceBeforeCall = g_lastSource;
        g_callSwitched = true;
        printf("[Call] call only over CarPlay: source %02X -> %02X\n", g_lastSource < 0 ? 0xFF : g_lastSource,
               g_auxSource);
        requestSource(most, g_auxSource);
    } else if (!phone && g_callSwitched) {
        g_callSwitched = false;
        if (g_lastSource != (int)g_auxSource) {
            printf("[Call] call over, source %02X chosen meanwhile: left as it is\n",
                   g_lastSource < 0 ? 0xFF : g_lastSource);
            return;
        }
        g_callBackMs = now;
        if (g_sourceBeforeCall == -2) {
            const unsigned h = connectionCmd(most, 0x054, g_auxSource);
            printf("[Call] call over: no source before, remove %02X (handle %04X)\n", g_auxSource, h);
        } else {
            printf("[Call] call over: back to %02X\n", g_sourceBeforeCall);
            requestSource(most, (unsigned)g_sourceBeforeCall);
        }
    }
}
}  // namespace knob
