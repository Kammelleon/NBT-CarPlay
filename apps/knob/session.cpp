// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the phone session's state, as native_service and the phone report it

#include "apps/knob/knob.hpp"
#include "apps/knob/session.hpp"
#define printf stamped

namespace knob {
// the Android Auto picture is on screen and a phone session runs (NAV's audio action)
bool aaActive() { return access(RAM3_HIDDEN, F_OK) != 0 && sessionRunning(); }

bool sessionRunning() {
    char buf[160];
    FILE* f = fopen(RAM3_STATE, "r");
    if (!f) return false;
    const size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = 0;
    return strstr(buf, "state=running") != 0;
}

// the session is CarPlay's (native_service's kind= line)
bool carPlaySession() {
    char buf[160];
    FILE* f = fopen(RAM3_STATE, "r");
    if (!f) return false;
    const size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = 0;
    return strstr(buf, "kind=carplay") != 0;
}

int mediaState() {   // 2 = playing, 3 = paused, 0 = unknown
    FILE* f = fopen(RAM3_MEDIA, "r");
    if (!f) return 0;
    int st = 0;
    if (fscanf(f, "%d", &st) != 1) st = 0;
    fclose(f);
    return st;
}
}  // namespace knob
