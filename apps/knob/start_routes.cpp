// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the start: the process, the MOST routes and the telephone settings

#include "core/knob/knob.hpp"
#include "core/knob/bluetooth.hpp"
#include "core/knob/call.hpp"
#include "apps/knob/cluster.hpp"
#include "apps/knob/controller.hpp"
#include "apps/knob/favourites.hpp"
#include "apps/knob/fifo.hpp"
#include "apps/knob/hmi_keys.hpp"
#include "apps/knob/prompt.hpp"
#include "core/knob/source.hpp"
#include "apps/knob/trip.hpp"
#include "apps/knob/volume.hpp"
#include "core/knob/wheel.hpp"
#include "apps/knob/startup.hpp"
#define printf stamped

namespace knob {
// the process: line-buffered log, signals, and only BACK of the hard keys to the phone
void startupProcess(bool trace) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    g_stamp = !trace;
    signal(SIGTERM, onSignal);
    signal(SIGINT, onSignal);
    signal(SIGPIPE, SIG_IGN);
    // only BACK of the hard keys goes to the phone (unless overridden in the environment).
    setenv("NBT_KEY_MENU", "0", 0);
    setenv("NBT_KEY_OPTIONS", "0", 0);
    setenv("NBT_KEY_BACK", "4", 0);
    setenv("NBT_KEY_COM", "0", 0);
    setenv("NBT_KEY_MEDIA", "0", 0);
    setenv("NBT_KEY_NAV", "0", 0);
    setenv("NBT_KEY_MAP", "0", 0);
}

// the steering wheel, trip, volume, source and cluster routes, with their settings from the environment
void startupRoutes(nbt::most::Client& most, bool trace) {
    g_wheelUp = wheelKey("NBT_WHEEL_UP", 87); g_wheelDown = wheelKey("NBT_WHEEL_DOWN", 88);
    g_wheelPush = wheelKey("NBT_WHEEL_PUSH", 85);
    if (!most.addRoute(0x15, 0x02, nbt::most::kAny, 0xC, &onWheel, NULL))
        printf("[Knob] no room for the steering wheel route\n");
    if (!trace && !most.addRoute(0x15, 0x0C, 0xC07, nbt::most::kAny, &onPanelSkip, NULL))
        printf("[Knob] no room for the panel skip route\n");
    g_auxButton = wheelKey("NBT_AUX_FAVORITE", 0);
    g_aaButton = wheelKey("NBT_AA_FAVORITE", 1);        // on (show request) / 0 = off
    if (g_auxButton > 8 || trace) g_auxButton = 0;   // a --trace copy (tests, boot.sh trace) never presses anything
    if (trace) g_aaButton = 0;
    g_playAux = wheelKey("NBT_PLAY_AUX", 1) != 0 && !trace;
    g_auxOpensAa = wheelKey("NBT_AUX_OPENS_AA", 1) != 0 && !trace;
    g_pushLongMs = wheelKey("NBT_PUSH_LONG_MS", 700);
    g_trip = wheelKey("NBT_TRIP", 1) != 0 && !trace;
    if (g_trip && !most.addRoute(0xE0, 0x00, nbt::most::kAny, 0xC, &onTripStatus, NULL))
        printf("[Knob] no room for the trip computer route\n");
    g_callPause = wheelKey("NBT_CALL_PAUSE", 1) != 0 && !trace;
    if (!most.addRoute(0xE5, 0x0F, 0xC06, 0xC, &onE5Periodic, NULL))
        printf("[Knob] no room for the HMI address route\n");
    {
        const char* v = getenv("NBT_AUX_SOURCE");
        if (v && *v) g_auxSource = (unsigned)strtoul(v, 0, 16) & 0xFF;
        g_auxPause = wheelKey("NBT_AUX_PAUSE", 1) != 0 && !trace;   // a --trace copy never sends keys
        g_auxResume = wheelKey("NBT_AUX_RESUME", 1) != 0;
        g_wheelAuxOnly = wheelKey("NBT_WHEEL_AUX_ONLY", 1) != 0;
        g_listHoldMs = wheelKey("NBT_LIST_HOLD_S", 4) * 1000;
    }
    if (!trace && (!most.addRoute(0x20, 0x00, 0xC08, 0xC, &onVolume, NULL)
                   || !most.addRoute(0x15, 0x0C, nbt::most::kAny, 0xC, &onVolKnob, NULL)))
        printf("[Knob] no room for the volume routes\n");
    if (!most.addRoute(0x03, 0x00, 0xC03, 0xC, &onSource, NULL)) printf("[Knob] no room for the audio source route\n");
    if (!trace && !most.addRoute(0xCA, 0x00, nbt::most::kAny, 0xC, &kl::onKombi, NULL))
        printf("[Knob] no room for the cluster list route (the HMI's lists are not answered)\n");
    if (!most.addRoute(0x03, 0x00, 0x053, nbt::most::kAny, &onSourceResult, NULL))
        printf("[Knob] no room for the switch result route\n");
    if (!most.addRoute(0x03, 0x00, 0x054, nbt::most::kAny, &onSourceResult, NULL))
        printf("[Knob] no room for the remove result route\n");
}

// the CarPlay-only call mode, the Bluetooth selections and the telephone and Bluetooth unit routes
void startupTelephone(nbt::most::Client& most, bool trace) {
    g_btAudio = wheelKey("NBT_BT_AUDIO", 1) != 0 && !trace;
    g_telMode = !trace && telModeOff();
    if (g_telMode && getenv("NBT_CP_TEL") && !strcmp(getenv("NBT_CP_TEL"), "0")) {
        // the kill switch: Maintain Bluetooth off behaves as on (only without the shim, linked at boot)
        g_telMode = false;
        printf("[Tel] NBT_CP_TEL=0: Maintain Bluetooth off, but the CarPlay-only call mode is switched off\n");
    }
    if (g_telMode) {
        g_btSelOff = 0x00;   // telephone and audio unticked while CarPlay runs (see kBtOff)
        printf("[Tel] Maintain Bluetooth off: CarPlay-only calls, Bluetooth selection 00 during CarPlay\n");
    }
    if (const char* v = getenv("NBT_BT_SEL_OFF")) if (*v) g_btSelOff = (unsigned)strtoul(v, 0, 16) & 0xFF;
    g_backLongMs = wheelKey("NBT_BACK_LONG_MS", 700);
    if (const char* v = getenv("NBT_BT_SEL_ON")) if (*v) g_btSelOn = (unsigned)strtoul(v, 0, 16) & 0xFF;
    if (!trace && !most.addRoute(0x50, nbt::most::kAny, 0x700, nbt::most::kAny, &onTelephone, NULL))
        printf("[Knob] no room for the telephone route\n");
    if (g_btAudio && !most.addRoute(0x54, 0x00, nbt::most::kAny, nbt::most::kAny, &onBtUnit, NULL)) {
        printf("[Knob] no room for the Bluetooth result route\n");
        g_btAudio = false;
    }
}
}  // namespace knob
