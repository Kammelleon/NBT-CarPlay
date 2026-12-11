// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the iDrive controller's addresses, counter and hard key messages

#pragma once
#include "core/knob/knob.hpp"

namespace knob {
struct E5Msg { bool valid; uint16_t src, dst, fkt; uint8_t inst, op, len, d[8]; };
extern pthread_mutex_t g_backMx;
extern uint16_t g_ccsSrc;
extern uint16_t g_ccsDst;
extern uint16_t g_selfDev;
extern bool g_counterKnown;
extern uint8_t g_ccsCounter;
extern long long g_ownC20Until;
extern const char* g_ownKey;
extern E5Msg g_e5;
extern uint16_t g_ctrlSrc;
extern int g_ctrlProto;
void onE5(const nbt::most::View& m, void* user);
uint8_t nextCounter(uint8_t c);
nbt::most::Msg hardKeyMsg(uint16_t src, uint16_t dst, uint8_t counter, bool down, uint8_t bit);
nbt::most::Msg rebaseMsg(uint16_t src, uint16_t dst);
extern uint16_t g_hmiDev;
extern uint16_t g_hmiSrc;
void onE5Periodic(const nbt::most::View& m, void*);
}  // namespace knob
