// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the trip computer from the cluster

#pragma once
#include "core/knob/knob.hpp"

namespace knob {
extern bool g_trip;
unsigned be16(const uint8_t* p);
void onTripStatus(const nbt::most::View& m, void*);
void tripIfNeeded(nbt::most::Client& most);
}  // namespace knob
