// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: Android Auto prompts over another source

#pragma once
#include "core/knob/knob.hpp"

namespace knob {
extern const char* const kSourceFile;
extern const char* const kPromptReady;
extern unsigned g_promptConn;
extern bool g_promptBuilt;
extern const char* const kVoice;
void promptRouteIfNeeded(nbt::most::Client& most);
void onSourceResult(const nbt::most::View& m, void*);
}  // namespace knob
