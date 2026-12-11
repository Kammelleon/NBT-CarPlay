// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: hard keys for iDrive

#pragma once
#include "core/knob/knob.hpp"

namespace knob {
extern bool g_menuHeld;
extern unsigned g_backLongMs;
extern bool g_backHeld;
extern bool g_backLong;
extern long long g_backDownMs;
extern bool g_backOutHeld;
extern long long g_backOutDownMs;
void leaveForIdrive(uint8_t bit, const char* name);
void tuiKeysIfNeeded(nbt::most::Client& most);
void oemIfNeeded(nbt::most::Client& most);
void sendHmiKey(nbt::most::Client& most, uint8_t bit, const char* what);
}  // namespace knob
