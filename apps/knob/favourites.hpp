// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: a session that starts

#pragma once
#include "apps/knob/knob.hpp"

namespace knob {
extern unsigned g_auxButton;
extern unsigned g_aaButton;
void pressFavourite(nbt::most::Client& most, uint16_t src, uint16_t dst, unsigned button);
void favouritesIfNeeded(nbt::most::Client& most);
}  // namespace knob
