// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the volume popup from the audio master's status and the driver's volume keys

#include "apps/knob/knob.hpp"
#include "apps/knob/fifo.hpp"
#include "apps/knob/handsfree.hpp"
#include "apps/knob/trip.hpp"
#include "apps/knob/volume.hpp"
#include "core/base/clock.h"
#define printf stamped

namespace knob {
// volume popup from the audio master's C08 status, see README.md, Volume popup
const char* const kVolumeFile = RAM3_VOLUME;
static long long g_muteKeyAt = -100000;
static long long g_volKeyAt = -100000;
static long long g_volKnobHeldAt = -100000;
static long long g_volWheelHeldAt = -100000;
static long long g_telVolAt = -100000;
static bool g_volKnobHeld = false;
static bool g_volWheelHeld = false;
static bool g_muted = false;
// steering wheel volume + / -
void onWheelVolume(const nbt::most::View& m) {
    if (m.len < 2) return;
    const long long now = clock_ms();
    bool active = false;
    if (m.len >= 4) active = (m.data[2] == 0x01 || m.data[2] == 0x02) && m.data[3] != 0;
    else {
        for (size_t i = 0; i < m.len; ++i)
            if (m.data[i]) { active = true; break; }
    }
    if (active) {
        g_volKeyAt = now;
        g_volWheelHeld = true;
        g_volWheelHeldAt = now;
    } else if (g_volWheelHeld) {
        g_volWheelHeld = false;
        g_volKeyAt = now;
    }
}
// dashboard volume knob and mute button
void onVolKnob(const nbt::most::View& m, void*) {
    if (m.len < 1) return;
    const long long now = clock_ms();
    if (m.fkt == 0xC04) {
        if (m.data[0] == 0x01) g_muteKeyAt = g_volKeyAt = now;
    } else if (m.fkt == 0xC01) {
        if (m.data[0] == 0x01 || m.data[0] == 0x02) {
            g_volKeyAt = now;
            g_volKnobHeld = true;
            g_volKnobHeldAt = now;
        } else if (m.data[0] == 0x00 && g_volKnobHeld) {
            g_volKnobHeld = false;
            g_volKeyAt = now;
        }
    }
}
void onVolume(const nbt::most::View& m, void*) {
    static unsigned long n = 0, ignored = 0;
    if (m.len < 5) return;
    const long long now = clock_ms();
    const unsigned level = be16(m.data + 1), kind = m.data[3], max = m.data[4] ? m.data[4] : 100;
    const unsigned type = kind == 0 ? 1 : kind == 0x19 ? 2 : 0x100 + kind;
    if (level == 0 && now - g_muteKeyAt < 1000) g_muted = true;
    else if (level > 0) g_muted = false;
    // popup only after the driver's volume keys (350 ms): 100F also sends C08 on source switches, and a revert C08
    // (entertainment) ~500 ms after a telephone volume step: entertainment C08 is dropped in and right after a call
    const bool userVol = (now - g_volKeyAt < 350) || (now - g_muteKeyAt < 600) ||
                         (g_volKnobHeld && now - g_volKnobHeldAt < 10000) ||
                         (g_volWheelHeld && now - g_volWheelHeldAt < 10000);
    if (!userVol) {
        if (++ignored <= 20)
            printf("[Volume] %u of %u (%02x %02x: ignored, no volume key)\n", level, max, m.data[0], kind);
        return;
    }
    if (kind == 0 && (g_bmwMicBusy || now - g_telVolAt < 1500)) {
        if (++ignored <= 40)
            printf("[Volume] %u of %u (%02x %02x: ignored, entertainment during call)\n", level, max, m.data[0], kind);
        return;
    }
    if (kind == 0x19) g_telVolAt = now;
    char line[64], tmp[64];
    const int k = snprintf(line, sizeof(line), "%lu %u %u %d %u\n", ++n, level, max, g_muted ? 1 : 0, type);
    snprintf(tmp, sizeof(tmp), "%s.tmp", kVolumeFile);
    const int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return;
    const bool ok = write(fd, line, (size_t)k) == k;
    close(fd);
    if (ok) rename(tmp, kVolumeFile);
    if (n <= 20 || (kind && n <= 200))
        printf("[Volume] %u of %u%s (%02x %02x: %s)\n", level, max, g_muted ? ", muted" : "", m.data[0], kind,
               type == 1 ? "entertainment" : type == 2 ? "telephone" : "other");
}
}  // namespace knob
