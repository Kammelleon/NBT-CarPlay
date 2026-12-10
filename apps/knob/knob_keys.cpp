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
#define printf stamped

namespace knob {
// our own key coming back (see g_e5): from our own device, or within 1 s of sendHmiKey the very key it sent
bool ownKey(const nbt::car::CcsEvent& ev) {
    if (g_e5.valid && g_selfDev && g_e5.src == g_selfDev) return true;
    return nowMs() < g_ownC20Until && !strcmp(ev.what, g_ownKey);
}

void onKnob(const nbt::car::CcsEvent& ev, void*) {
    char line[48];
    int n;
    // the voice button held (CcsInput sends SEARCH 84, "PTT"): Siri / the Google Assistant, unless "Hold voice button"
    // is unticked (voice-off); then the long press stays with iDrive's voice control
    if (ev.keycode == nbt::AAK_SEARCH && !strcmp(ev.what, "PTT") &&
        access("/var/opt/hmi/data/rw/NbtAndroidAutoRT/voice-off", F_OK) == 0) {
        if (ev.down) printf("[Knob] voice button held: for iDrive's voice control (Siri / Assistant unticked)\n");
        return;
    }
    // a key, push or tilt: from the controller only (see g_e5); a hard key's message to the log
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
            return;
        }
    }
    // BACK on the Android Auto page: short goes to the phone (on the release), long to iDrive (tuiKeysIfNeeded)
    // BACK elsewhere is iDrive's; held long it brings Android Auto to the front ("Hold BACK to show")
    if (ev.keycode == nbt::AAK_BACK && ev.kind == 1) {
        // our own BACK (sendHmiKey, for the HMI plugin) comes back here too: iDrive's, never the phone's
        if (ownKey(ev)) {
            printf("[Knob] BACK %s: our own (HMI plugin), not for the phone\n", ev.down ? "down" : "up");
            pthread_mutex_lock(&g_backMx);
            g_backHeld = false;
            pthread_mutex_unlock(&g_backMx);
            return;
        }
        const bool hidden = access(RAM3_HIDDEN, F_OK) == 0;
        // "Hold BACK button to open CarPlay / Android Auto": with or without a session (the page shows its status)
        const bool mayShow = ev.down && !ev.cancel && hidden &&
                             access("/var/opt/hmi/data/rw/NbtAndroidAutoRT/hold-back-off", F_OK) != 0;
        pthread_mutex_lock(&g_backMx);
        if (mayShow) { g_backOutHeld = true; g_backOutDownMs = nowMs(); }
        else if (!ev.down) g_backOutHeld = false;
        if (ev.down && !ev.cancel && !hidden) {
            g_backHeld = true; g_backLong = false; g_backDownMs = nowMs();
            pthread_mutex_unlock(&g_backMx);
            return;
        }
        if (!ev.down && g_backHeld) {
            const bool wasLong = g_backLong;
            g_backHeld = false;
            pthread_mutex_unlock(&g_backMx);
            if (wasLong || ev.cancel) return;
            // no session: the main page is in full screen too, which keeps BACK from iDrive; a short BACK is sent
            // again as a long one
            if (!sessionRunning()) {
                pthread_mutex_lock(&g_backMx);
                leaveForIdrive(0x02, "BACK");
                pthread_mutex_unlock(&g_backMx);
                printf("[Knob] BACK (short), no session: for iDrive\n");
                return;
            }
            wheelKeyLine(nbt::AAK_BACK, 1, "BACK (short)");
            wheelKeyLine(nbt::AAK_BACK, 0, "BACK (short)");
            return;
        }
        pthread_mutex_unlock(&g_backMx);
    }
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
    // "Forward to CarPlay / Android Auto" (see redirectKey): MEDIA, TEL (MAP in ccs_decoder's names) and NAV open the
    // phone's own app; TEL only when no telephone is connected in iDrive
    if (!ev.keycode && ev.kind == 1 && ev.down && !ev.cancel) {
        if (!strcmp(ev.what, "MEDIA") && access("/var/opt/hmi/data/rw/NbtAndroidAutoRT/media-to-phone", F_OK) == 0 &&
            redirectKey("MEDIA", nbt::AAK_MEDIA)) return;
        if (!strcmp(ev.what, "MAP") && access(kTelToCp, F_OK) == 0) {
            if (idriveTelephoneConnected()) {
                printf("[Forward] TEL: telephone connected in iDrive (%d/%d), leaving TEL to iDrive\n",
                       (int)g_telLive[1], (int)g_telLive[2]);
            } else if (redirectKey("TEL", nbt::AAK_TEL)) {
                return;
            }
        }
        if (!strcmp(ev.what, "NAV") && access("/var/opt/hmi/data/rw/NbtAndroidAutoRT/nav-to-phone", F_OK) == 0 &&
            redirectKey("NAV", nbt::AAK_NAVIGATION)) return;
    }
    // a hard key that stays with iDrive (keycode 0) while Android Auto is on screen: tell the HMI page that the driver
    // wants iDrive, so it does not pull the page back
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
        return;
    }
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
    if (ev.kind == 2) n = snprintf(line, sizeof(line), "R %u %d\n", (unsigned)ev.keycode, ev.delta);
    else n = snprintf(line, sizeof(line), "K %u %d\n", (unsigned)ev.keycode, ev.down ? 1 : 0);
    if (n <= 0 || n >= (int)sizeof(line)) return;
    printf("[Knob->AA] %s %s", ev.what, line);
    forward(line, (size_t)n);
}
}  // namespace knob
