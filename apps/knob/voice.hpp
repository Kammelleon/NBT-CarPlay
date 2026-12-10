// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the voice button

#pragma once
#include "apps/knob/knob.hpp"

namespace knob {
extern bool g_voicePaused;
extern pthread_mutex_t g_voiceMx;
void onVoiceButton(const nbt::most::View& m);
void voiceIfNeeded();
void voiceSourceState(int auxState, int other, const nbt::most::View& m);
}  // namespace knob
