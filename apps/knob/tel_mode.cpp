// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the CarPlay-only call mode's step in the main loop

#include "apps/knob/knob.hpp"
#include "apps/knob/fifo.hpp"
#include "apps/knob/handsfree.hpp"
#include "apps/knob/tel.hpp"
#include "core/base/clock.h"
#define printf stamped

namespace knob {
// kTelForeign for nbt_carplay, on every change of the foreign telephone connection
static void telForeignShow(unsigned foreign) {
    static unsigned foreignShown = 0;
    if (foreign != foreignShown) {
        foreignShown = foreign;
        if (foreign) {
            if (FILE* f = fopen(kTelForeign, "w")) { fprintf(f, "%03x\n", foreign); fclose(f); }
            printf("[Tel] foreign telephone connection %03X: everything down, nothing up while it lasts\n", foreign);
        } else {
            unlink(kTelForeign);
            printf("[Tel] the foreign telephone connection is gone\n");
        }
    }
}

// the call path's scenario requested once the ring's focus is gone
static void nadRequest(long long now) {
    if (!g_nadHeld && !g_telFailed && g_telRing.step == 0) {   // the ring's focus is gone first
        g_nadHeld = true;            // kTelHeld before the request
        telHeldWrite();
        if (!hfSendScenario(3, kNadScenario, true, "the call path")) {
            printf("[Tel] call: handsfreed is not there\n");
            g_nadHeld = false;
            telHeldWrite();
            g_telFailed = true;
        } else {
            g_nadOk = false;
            g_nadAdd = -1;
            g_nadAskedMs = now;
        }
    }
}

// handsfreed's answer to the scenario request
static void nadAnswer(long long now) {
    if (g_nadHeld && !g_nadOk) {
        const int r = g_nadAdd;
        if (r == 0) {
            g_nadOk = true;
            printf("[Tel] %s added after %lld ms\n", kNadScenario, now - g_nadAskedMs);
        } else if (r > 0 || r < -1) {
            printf("[Tel] %s refused (%d)\n", kNadScenario, r);
            g_nadHeld = false;
            g_telFailed = true;
        } else if (now - g_nadAskedMs >= 5000) {
            printf("[Tel] %s: no answer in 5 s (it may be set: removed on the way down)\n", kNadScenario);
            g_telFailed = true;
        }
    }
}

// nbt_carplay wants the call path (scenario) or the call itself
static void telScenarioStep(bool wantCall) {
    const long long now = clock_ms();
    nadRequest(now);
    nadAnswer(now);
    if (wantCall && g_nadOk && g_telCall.step == 0 && !g_telFailed) {
        if (!telFocusUp(g_telCall)) { printf("[Tel] call: the audio manager is not there\n"); g_telFailed = true; }
    }
    if (!wantCall)
        telHave(g_telFailed ? "scenario failed" : g_nadOk ? "scenario ok" : "scenario waiting");
    else
        telHave(g_telFailed ? "call failed" : g_telCall.step == 3 ? "call ok" : "call waiting");
}

// main thread, every loop (only in the CarPlay-only call mode)
void telIfNeeded() {
    const unsigned foreign = g_telForeign;
    telForeignShow(foreign);
    const bool cleaning = telCleanupStep();
    const std::string want = foreign || cleaning ? std::string() : telWant();
    g_telBusy = !want.empty() || g_telRing.step || g_telCall.step || g_nadHeld;   // callSourceIfNeeded
    if (g_telBusy) g_telBusyMs = clock_ms();
    const bool wantCall = want == "call", wantScenario = wantCall || want == "scenario";
    if (want != g_telLast) { g_telLast = want; g_telFailed = false; }
    if (want != "ring") telFocusDown(g_telRing, want.empty() ? "nbt_carplay wants nothing" : "the call instead");
    if (!wantCall) telFocusDown(g_telCall, want.empty() ? "nbt_carplay wants nothing" : "the call is not wanted");
    if (telFocusStep(g_telRing) < 0) g_telFailed = true;
    if (telFocusStep(g_telCall) < 0) g_telFailed = true;
    // the order down: the call focus released and unregistered first, then the scenario
    if (!wantScenario && g_telCall.step == 0) nadRemove("the call path is down");
    if (want == "ring") {
        if (g_telRing.step == 0 && !g_telFailed) {
            if (!telFocusUp(g_telRing)) { printf("[Tel] ring: the audio manager is not there\n"); g_telFailed = true; }
        }
        telHave(g_telFailed ? "ring failed" : g_telRing.step == 3 ? "ring ok" : "ring waiting");
        return;
    }
    if (wantScenario) {
        telScenarioStep(wantCall);
        return;
    }
    if (foreign) {
        char b[24];
        snprintf(b, sizeof(b), "blocked %03x", foreign);   // its counter does not matter: taken as it is
        telHave(b);
    } else if (g_telRing.step == 0 && g_telCall.step == 0 && !g_nadHeld) telHave("none");
}
}  // namespace knob
