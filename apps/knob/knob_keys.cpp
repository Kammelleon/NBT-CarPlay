// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the controller's keys, turns and tilts: to the phone or to iDrive

#include "apps/knob/knob.hpp"
#include "apps/knob/call.hpp"
#include "apps/knob/controller.hpp"
#include "apps/knob/fifo.hpp"
#include "apps/knob/hmi_keys.hpp"
#include "apps/knob/knob_keys.hpp"
#include "apps/knob/redirect.hpp"
#include "apps/knob/session.hpp"
#include "core/base/clock.h"
#define printf stamped

namespace knob {
// our own key coming back (see g_e5): from our own device, or within 1 s of sendHmiKey the very key it sent
bool ownKey(const nbt::car::CcsEvent& ev) {
    if (g_e5.valid && g_selfDev && g_e5.src == g_selfDev) return true;
    return clock_ms() < g_ownC20Until && !strcmp(ev.what, g_ownKey);
}

// the voice button held (CcsInput sends SEARCH 84, "PTT"): Siri / the Google Assistant, unless "Hold voice button"
// is unticked (voice-off); then the long press stays with iDrive's voice control
static bool voiceForIdrive(const nbt::car::CcsEvent& ev) {
    if (ev.keycode == nbt::AAK_SEARCH && !strcmp(ev.what, "PTT") &&
        access("/var/opt/hmi/data/rw/NbtAndroidAutoRT/voice-off", F_OK) == 0) {
        if (ev.down) printf("[Knob] voice button held: for iDrive's voice control (Siri / Assistant unticked)\n");
        return true;
    }
    return false;
}

// a key, push or tilt: from the controller only (see g_e5); a hard key's message to the log
static bool notController(const nbt::car::CcsEvent& ev) {
    if (ev.kind == 1 && !ev.cancel && strcmp(ev.what, "PTT") && g_e5.valid) {
        if (nbt::car::CcsDecoder::slotByName(ev.what) >= 0) {
            printf("[Knob]   %s %s from E5/%02X %03X op %X %04X->%04X:", ev.what, ev.down ? "down" : "up", g_e5.inst,
                   g_e5.fkt, g_e5.op, g_e5.src, g_e5.dst);
            for (unsigned i = 0; i < g_e5.len && i < sizeof(g_e5.d); ++i) printf(" %02x", g_e5.d[i]);
            printf("\n");
        }
        const int proto = g_e5.fkt == 0xC10 || g_e5.fkt == 0xC20 ? 1 : 2;
        if (g_ctrlProto && !(g_selfDev && g_e5.src == g_selfDev) && (g_e5.src != g_ctrlSrc || proto != g_ctrlProto)) {
            printf("[Knob] %s %s ignored: not the controller's (its knob turns: %04X, %s)\n", ev.what,
                   ev.down ? "down" : "up", g_ctrlSrc, g_ctrlProto == 1 ? "C10" : "C46");
            return true;
        }
    }
    return false;
}

// "Forward to CarPlay / Android Auto" (see redirectKey): MEDIA, TEL (MAP in ccs_decoder's names) and NAV open the
// phone's own app; TEL only when no telephone is connected in iDrive
static bool phoneApp(const nbt::car::CcsEvent& ev) {
    if (!ev.keycode && ev.kind == 1 && ev.down && !ev.cancel) {
        if (!strcmp(ev.what, "MEDIA") && access("/var/opt/hmi/data/rw/NbtAndroidAutoRT/media-to-phone", F_OK) == 0 &&
            redirectKey("MEDIA", nbt::AAK_MEDIA)) return true;
        if (!strcmp(ev.what, "MAP") && access(kTelToCp, F_OK) == 0) {
            if (idriveTelephoneConnected()) {
                printf("[Forward] TEL: telephone connected in iDrive (%d/%d), leaving TEL to iDrive\n",
                       (int)g_telLive[1], (int)g_telLive[2]);
            } else if (redirectKey("TEL", nbt::AAK_TEL)) {
                return true;
            }
        }
        if (!strcmp(ev.what, "NAV") && access("/var/opt/hmi/data/rw/NbtAndroidAutoRT/nav-to-phone", F_OK) == 0 &&
            redirectKey("NAV", nbt::AAK_NAVIGATION)) return true;
    }
    return false;
}

// a hard key that stays with iDrive (keycode 0) while Android Auto is on screen: tell the HMI page that the driver
// wants iDrive, so it does not pull the page back
static bool hardKeyLeaves(const nbt::car::CcsEvent& ev) {
    if (!ev.keycode && ev.kind == 1 && ev.down && !ev.cancel && access(RAM3_HIDDEN, F_OK) != 0) {
        int fd = open(RAM3_LEAVE, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd >= 0) close(fd);
        // and hide the picture at once: the plugin reacts only to a focus change of its hold state
        fd = open(RAM3_HIDDEN, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd >= 0) close(fd);
        if (!strcmp(ev.what, "MENU")) {   // the full screen page keeps MENU from iDrive: sent again on its release
            pthread_mutex_lock(&g_backMx);
            leaveForIdrive(0x01, "MENU");
            g_menuHeld = true;
            pthread_mutex_unlock(&g_backMx);
        }
        printf("[Knob] %s: leave Android Auto (iDrive key)\n", ev.what);
        return true;
    }
    return false;
}

// the key, turn or tilt as a line for the phone's input FIFO
static void sendToPhone(const nbt::car::CcsEvent& ev) {
    char line[48];
    int n;
    if (ev.kind == 2) n = snprintf(line, sizeof(line), "R %u %d\n", (unsigned)ev.keycode, ev.delta);
    else n = snprintf(line, sizeof(line), "K %u %d\n", (unsigned)ev.keycode, ev.down ? 1 : 0);
    if (n <= 0 || n >= (int)sizeof(line)) return;
    printf("[Knob->AA] %s %s", ev.what, line);
    forward(line, (size_t)n);
}

void onKnob(const nbt::car::CcsEvent& ev, void*) {
    if (voiceForIdrive(ev)) return;
    if (notController(ev)) return;
    if (ev.keycode == nbt::AAK_BACK && ev.kind == 1 && knobBackKey(ev)) return;
    if (!ev.keycode && ev.kind == 1 && !ev.down && !strcmp(ev.what, "MENU")) {   // MENU released: iDrive's MENU may go
        pthread_mutex_lock(&g_backMx);
        g_menuHeld = false;
        pthread_mutex_unlock(&g_backMx);
    }
    // our own hard key (sendHmiKey) comes back here too: not the driver's, so no leave (the plugin would take it for
    // "the driver chose iDrive" and drop its show); only that key (ownKey) counts as ours
    if (!ev.keycode && ev.kind == 1 && ownKey(ev)) {
        printf("[Knob] %s %s: our own (HMI plugin), not the driver's\n", ev.what, ev.down ? "down" : "up");
        return;
    }
    if (phoneApp(ev)) return;
    if (hardKeyLeaves(ev)) return;
    // the same key while the picture is hidden: a show request may still be pending in the HMI plugin and must not pull
    // Android Auto back over the screen chosen now
    if (!ev.keycode && ev.kind == 1 && ev.down && !ev.cancel) {
        int fd = open(RAM3_LEAVE, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd >= 0) close(fd);
    }
    if (!ev.keycode) return;
    const bool release = ev.kind == 1 && !ev.down;
    if (!release && access(RAM3_HIDDEN, F_OK) == 0) {
        printf("[Knob] %s ignored: Android Auto page not on screen\n", ev.what);
        return;
    }
    sendToPhone(ev);
}
}  // namespace knob
