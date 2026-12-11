// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: handsfreed's audio scenarios

#pragma once
#include "core/knob/knob.hpp"

namespace knob {
extern const char* const kSiriMicOk;
extern bool g_siriPrepro;
extern volatile bool g_bmwMicBusy;
bool isBmwMicConnection(unsigned id);
extern nbt::DsiClient g_hf;
extern const char* const kNadScenario;
extern volatile int g_nadAdd;
void onHfAttached(nbt::DsiClient*, void*);
void onHfData(nbt::DsiClient*, uint32_t, uint32_t id, uint32_t, const uint8_t* p, uint32_t len, void*);
bool hfSendScenario(uint32_t req, const char* scenario, bool nad, const char* why);
void siriMicIfNeeded();
}  // namespace knob
