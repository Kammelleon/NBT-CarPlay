// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the CarPlay-only call mode

#pragma once
#include "core/knob/knob.hpp"

namespace knob {
enum { AM_REG_HEADER, AM_REG_PAYLOAD, AM_REG_NONE };
struct TelFocus {
    const char* name;
    uint32_t source, sink;
    int step;                           // 0 down, 1 waiting for StartAudio, 2 for SetAudible, 3 up, 4 releasing
    long long at;                       // when the step began
    uint32_t regId;
    volatile bool ours;                 // its connection counts as ours
    volatile bool inTable;              // MOST thread: its connection is in 100E's table
    volatile int startAudio, setAudible, stopAudio, error;   // DSI thread: infos for this pair since the request
};
extern const char* const kTelWant;
extern const char* const kTelHave;
extern nbt::DsiClient g_am;
extern pthread_mutex_t g_amMx;
extern int g_amReg;
extern uint32_t g_amRegNext;
extern TelFocus g_telRing;
extern TelFocus g_telCall;
extern const char* const kTelHeld;
extern const char* const kTelForeign;
extern volatile unsigned g_telForeign;
void onAmAttached(nbt::DsiClient*, void*);
void onAmData(nbt::DsiClient*, uint32_t type, uint32_t id, uint32_t seq, const uint8_t* p, uint32_t len, void*);
bool amSend(uint32_t req, const TelFocus& f, bool withReg, const char* what);
extern bool g_nadHeld;
extern bool g_telBusy;
extern long long g_telBusyMs;
void telHeldWrite();
void telCleanupLoad();
bool telCleanupStep();
void telHave(const char* line);
bool telFocusUp(TelFocus& f);
void telFocusDown(TelFocus& f, const char* why);
int telFocusStep(TelFocus& f);
std::string telWant();
extern bool g_telFailed;
extern std::string g_telLast;
extern bool g_nadOk;
extern long long g_nadAskedMs;
void nadRemove(const char* why);
void telIfNeeded();
}  // namespace knob
