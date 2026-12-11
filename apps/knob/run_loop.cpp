// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the main loop's steps, its report and the end

#include "core/knob/knob.hpp"
#include "core/knob/bluetooth.hpp"
#include "core/knob/call.hpp"
#include "apps/knob/cluster.hpp"
#include "apps/knob/controller.hpp"
#include "apps/knob/favourites.hpp"
#include "apps/knob/fifo.hpp"
#include "core/knob/handsfree.hpp"
#include "apps/knob/hmi_keys.hpp"
#include "apps/knob/prompt.hpp"
#include "apps/knob/redirect.hpp"
#include "core/knob/source.hpp"
#include "plugins/carplay/knob/tel.hpp"
#include "apps/knob/trace.hpp"
#include "apps/knob/trip.hpp"
#include "apps/knob/voice.hpp"
#include "core/knob/wheel.hpp"
#include "apps/knob/startup.hpp"
#include "core/base/clock.h"
#define printf stamped

namespace knob {
// the first wait for the MOST link, and the --send messages once it is up
void loopSends(nbt::most::Client& most, std::vector<nbt::most::Msg>& sends) {
    if (!sends.empty()) {
        for (int w = 0; w < 50 && most.state() != nbt::most::kUp; ++w) usleep(100000);
        g_mydev = most.deviceId();
        printf("nbt_knob: link %s, own device 0x%04X, sending %u message(s)\n", nbt::most::linkStateName(most.state()),
               g_mydev, (unsigned)sends.size());
        for (size_t i = 0; i < sends.size() && !g_stop; ++i) { most.send(sends[i]); usleep(300000); }
    } else {
        for (int w = 0; w < 50 && most.state() != nbt::most::kUp; ++w) usleep(100000);
        g_mydev = most.deviceId();
    }
}

// ask the controller for its counter (see g_selfDev): at start, again after 5 s and 30 s if no answer
void loopCounterAsk(nbt::most::Client& most, int& counterAsks, long long& nextCounterAsk) {
    pthread_mutex_lock(&g_backMx);
    const bool known = g_counterKnown;
    pthread_mutex_unlock(&g_backMx);
    if (known) counterAsks = 3;
    else {
        g_selfDev = (uint16_t)most.deviceId();
        nbt::most::Msg q;
        q.txType = 0; q.varTag = 1; q.varVal = 0;
        q.dst = 0x3002; q.src = g_selfDev; q.fblock = 0xE5; q.inst = 0x01; q.fkt = 0xC20; q.opType = 0x1;
        q.hdrTag = 0xFFFFu;
        const bool ok = most.send(q);
        printf("[Knob] Get E5/01 C20 to the controller 3002 (counter): %s\n", ok ? "sent" : "FAILED");
        ++counterAsks;
        nextCounterAsk = clock_ms() + (counterAsks == 1 ? 5000 : 25000);
    }
}

// any other hard key for the HMI plugin: /fs/ram3/nbt-aa-hmi-key holds its sensor bit in hex (01 MENU)
void loopHmiKey(nbt::most::Client& most) {
    char kb[8] = "";
    if (FILE* kf = fopen(RAM3_HMI_KEY, "r")) {
        if (!fgets(kb, sizeof(kb), kf)) kb[0] = 0;
        fclose(kf);
        unlink(RAM3_HMI_KEY);
        const unsigned bit = (unsigned)strtoul(kb, 0, 16) & 0x7F;
        if (bit) sendHmiKey(most, (uint8_t)bit, bit == 0x02 ? "BACK" : bit == 0x01 ? "MENU" : "key");
    }
}

// the main loop's steps, in their order
void loopChecks(nbt::most::Client& most, bool trace) {
    favouritesIfNeeded(most);
    auxPendingIfNeeded(most);
    if (!trace) { screenIfNeeded(most); telStatusIfNeeded(most); redirectIfNeeded(most); }
    if (!trace) restoreSourceIfNeeded(most);       // before the play switch: sees the session start first
    playSwitchIfNeeded(most);
    if (!trace) listenIfNeeded(most);
    if (!trace) resumeBackIfNeeded(most);
    if (!trace) oemIfNeeded(most);
    if (!trace) tuiKeysIfNeeded(most);
    if (!trace) { wheelLongIfNeeded(); tripIfNeeded(most); kl::step(most); }
    if (!trace) promptRouteIfNeeded(most);
    if (!trace) btAudioIfNeeded(most);
    if (!trace && g_btAudio) btEnsureIfNeeded(most);
    if (!trace && g_btAudio) btCdIfNeeded(most);
    if (!trace && g_btAudio && g_telMode) btOwnIfNeeded(most);
    siriMicIfNeeded();
    if (g_telMode) telIfNeeded();
    voiceIfNeeded();
    if (!trace) callSourceIfNeeded(most);
    callIfNeeded();
}

// the counters to the log every 30 s
void loopReport(nbt::most::Client& most, long el, long& last_report) {
    if (el - last_report >= 30) {
        last_report = el;
        pthread_mutex_lock(&g_mx);
        printf("[Knob] t=%lds link=%s forwarded=%u dropped=%u traced=%u\n", el,
               nbt::most::linkStateName(most.state()), g_sent, g_dropped, g_traced);
        pthread_mutex_unlock(&g_mx);
    }
}

// the end: what we built or asked for is undone, then the process leaves
void loopShutdown(nbt::most::Client& most, bool trace, bool subscribed) {
    unlink(kOutWant);
    if (g_promptBuilt) { connectionCmd(most, 0x054, g_promptConn); unlink(kPromptReady); usleep(200000); }
    if (subscribed) { sourceNotification(most, false); usleep(200000); }
    if (trace && g_notify_n) { notifyAll(most, false); usleep(200000); }
    if (!trace) { kl::finish(most); usleep(200000); }
    printf("nbt_knob: end forwarded=%u dropped=%u\n", g_sent, g_dropped);
    fflush(stdout);
    _exit(0);   // the DSI library threads are not joined; leave without running their destructors
}
}  // namespace knob
