// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the start: Bluetooth, the DSI clients and the files a run before left

#include "apps/knob/knob.hpp"
#include "apps/knob/bluetooth.hpp"
#include "apps/knob/fifo.hpp"
#include "apps/knob/handsfree.hpp"
#include "apps/knob/prompt.hpp"
#include "apps/knob/redirect.hpp"
#include "apps/knob/source.hpp"
#include "apps/knob/tel.hpp"
#include "apps/knob/trace.hpp"
#include "apps/knob/startup.hpp"
#include "core/base/clock.h"
#define printf stamped

namespace knob {
// the Bluetooth Audio a run before may have left off, or the driver's selection at every start
void startupBluetooth() {
    if (g_btAudio && readBtAddr(kBtRestore, g_btOnAddr, &g_btOnSel)) {   // Audio may still be off from before
        g_btOn = true;
        {
            uint8_t u[6];
            unsigned usel = 0;
            if (readBtUser(u, &usel) && !memcmp(u, g_btOnAddr, 6) && usel) g_btOnSel = usel;   // the driver's (kBtUser)
        }
        if (g_telMode) g_btOnHoldUntil = clock_ms() + 60 * 1000;       // not before CarPlay comes (see g_btOnHoldUntil)
        printf("[BT] Audio may have been left off for %02x:%02x:%02x:%02x:%02x:%02x: on again (selection %02X)%s\n",
               g_btOnAddr[0], g_btOnAddr[1], g_btOnAddr[2], g_btOnAddr[3], g_btOnAddr[4], g_btOnAddr[5],
               g_btOnSel ? g_btOnSel : g_btSelOn,
               g_telMode ? ", after the next CarPlay session, or in 1 min if none comes (Maintain Bluetooth off)" : "");
    } else if (g_btAudio && readBtUser(g_btOnAddr, &g_btOnSel) && g_btOnSel) {   // every start: the driver's selection
        g_btOn = true;
        g_btOnHoldUntil = clock_ms() + (g_telMode ? 60 : 20) * 1000;   // after CarPlay / the car's own connecting
        printf("[BT] start: %02x:%02x:%02x:%02x:%02x:%02x gets the driver's selection %02X in %d s unless a CarPlay "
               "session comes or a phone is the car's telephone by then, then connected if none is\n", g_btOnAddr[0],
               g_btOnAddr[1], g_btOnAddr[2], g_btOnAddr[3], g_btOnAddr[4], g_btOnAddr[5], g_btOnSel,
               g_telMode ? 60 : 20);
    }
}

// the prompt connection, handsfreed for Siri and the call path, the audio manager for the call focus
void startupClients(bool trace) {
    {
        const char* v = getenv("NBT_PROMPT_CONN");             // hex, 0 = no prompts over another source
        g_promptConn = trace ? 0 : (v && *v ? (unsigned)strtoul(v, 0, 16) : 0xB8u);
    }
    unlink(kPromptReady);
    unlink(kSiriMicOk);
    g_siriPrepro = wheelKey("NBT_SIRI_PREPRO", 1) != 0 && !trace;
    if (g_siriPrepro || g_telMode) {   // Siri's scenario, and the CarPlay-only call mode's AmxHandsfree_NAD
        g_hf.setQuiet(true);
        g_hf.setCallbacks(&onHfAttached, &onHfData, NULL);
        if (!g_hf.open("DSCPSpeechHandsfreeAudio", "Nuance_ATP_Audio_Service", 1, 0)) {
            printf("[Siri] no DSI client for handsfreed: Siri keeps the raw microphones%s\n",
                   g_telMode ? ", the calls play in CarPlay's sound" : "");
            g_siriPrepro = false;
        }
    }
    if (g_telMode) {   // the CarPlay-only call mode: the audio manager for the ring / call focus
        unlink(kTelHave);
        unlink(kTelForeign);
        telCleanupLoad();
        const char* reg = getenv("NBT_AM_REG");
        g_amReg = reg && !strcmp(reg, "payload") ? AM_REG_PAYLOAD
                : reg && !strcmp(reg, "none") ? AM_REG_NONE : AM_REG_HEADER;
        g_am.setCallbacks(&onAmAttached, &onAmData, NULL);
        if (!g_am.open("DMMAudioManagement", "AudioManagement", 1, 0))
            printf("[Tel] no DSI client for the audio manager: the calls play in CarPlay's sound\n");
    }
}

// the files a run before may have left, the trace tap and iDrive's screen; false: the tap could not be set
bool startupFiles(nbt::most::Client& most, bool trace) {
    unlink(kSourceFile);
    unlink(kOutWant);
    if (!trace) if (FILE* f = fopen(kAuxSourceFile, "w")) { fprintf(f, "%04x\n", g_auxSource); fclose(f); }
    if (!trace) unlink(RAM3_CALL);
    if (trace && !most.setTap(&onTap, NULL)) return false;
    // iDrive's current screen, for the redirected keys (see g_scr)
    if (!trace && (!most.addRoute(0xCF, nbt::most::kAny, nbt::most::kAny, nbt::most::kAny, &onScrStatus, NULL) ||
                   !most.setInfoTap(&onScrInfo, NULL)))
        printf("[Redirect] no room for iDrive's screen (HMIControl): the redirect goes without it\n");
    return true;
}
}  // namespace knob
