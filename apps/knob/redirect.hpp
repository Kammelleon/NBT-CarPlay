// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: keys redirected to the phone's own app, and iDrive's current screen

#pragma once
#include "core/knob/knob.hpp"

namespace knob {
void onScrInfo(uint32_t id, const uint8_t* p, uint32_t len, void*);
void onScrStatus(const nbt::most::View& m, void*);
void screenIfNeeded(nbt::most::Client& most);
bool redirectKey(const char* key, unsigned aaKey);
void redirectIfNeeded(nbt::most::Client& most);
bool telPhoneApp(const char* key);
}  // namespace knob
