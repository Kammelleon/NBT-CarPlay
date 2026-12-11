// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: --trace, --notify and --probe

#pragma once
#include "core/knob/knob.hpp"

namespace knob {
extern unsigned g_traced;
extern int g_filter[8];
extern int g_filter_n;
extern int g_notify[4];
extern int g_notify_n;
void notifyAll(nbt::most::Client& most, bool set);
extern unsigned g_mydev;
void onTap(const nbt::most::View& m, nbt::most::MsgClass, void*);
int probe();
}  // namespace knob
