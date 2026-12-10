// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: steering wheel keys

#pragma once
#include "apps/knob/knob.hpp"
#include "apps/knob/cluster.hpp"

namespace knob {
extern unsigned g_wheelUp;
extern unsigned g_wheelDown;
extern unsigned g_wheelPush;
extern int g_pushLongMs;
extern bool g_wheelAuxOnly;
bool wheelAllowed(const char* what);
void onPanelSkip(const nbt::most::View& m, void*);
extern unsigned g_listHoldMs;
extern volatile bool g_cpOnly;
extern long long g_listUntil;
bool wheelPhoneKey(const nbt::most::View& m);
void onWheel(const nbt::most::View& m, void*);
void wheelLongIfNeeded();
}  // namespace knob
