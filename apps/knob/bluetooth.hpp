// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: Bluetooth audio for the iPhone while CarPlay runs

#pragma once
#include "apps/knob/knob.hpp"

namespace knob {
extern const char* const kBtUser;
extern uint8_t g_btUserAddr[6];
extern unsigned g_btUserSel;
extern bool g_btUserNew;
extern long long g_btEnsureAt;
extern long long g_btEnsureAskMs;
extern const char* const kBtOff;
extern const char* const kBtRestore;
extern bool g_btAudio;
extern unsigned g_btSelOff;
extern unsigned g_btSelOn;
extern bool g_telMode;
bool telModeOff();
extern pthread_mutex_t g_btMx;
extern volatile unsigned g_btUnit;
extern volatile bool g_btUnitKnown;
extern unsigned g_btHandle;
extern int g_btResult;
extern bool g_btUnitSeen;
extern bool g_btOff;
extern uint8_t g_btOffAddr[6];
extern bool g_btOn;
extern long long g_btOnHoldUntil;
extern long long g_btHoldAskMs;
extern uint8_t g_btOnAddr[6];
extern uint8_t g_btReqAddr[6];
extern unsigned g_btReqSel;
extern bool g_btReqOff;
extern unsigned g_btOffSel;
extern unsigned g_btOnSel;
extern std::vector<uint8_t> g_btList;
extern int g_btFails;
extern long long g_btSentMs;
extern long long g_btNextMs;
extern unsigned g_btCdHandle;
extern int g_btCdResult;
extern bool g_btCdWant;
extern unsigned g_btCdFkt;
extern unsigned g_btCdMask;
extern uint8_t g_btCdAddr[6];
extern int g_btCdTries;
extern long long g_btCdSentMs;
extern long long g_btCdNextMs;
extern bool g_btDiscDone;
extern const char* const kBtOwn;
extern const char* const kBtOwnKept;
extern bool g_btOwnSeen;
extern int g_btOwnAsks;
extern long long g_btOwnNextMs;
unsigned btNextHandle();
bool readBtAddr(const char* path, uint8_t a[6], unsigned* sel = 0);
bool readBtUser(uint8_t a[6], unsigned* sel);
void writeBtUser(const uint8_t a[6], unsigned sel, const char* why);
unsigned btUserSelFor(const uint8_t a[6]);
unsigned btListSel(const uint8_t a[6]);
void btSend(nbt::most::Client& most, const uint8_t a[6], unsigned sel, bool off);
void onBtUnit(const nbt::most::View& m, void*);
void btOwnIfNeeded(nbt::most::Client& most);
void btCdQueue(const uint8_t a[6], bool connect, unsigned mask);
void btCdIfNeeded(nbt::most::Client& most);
void btWriteMarker(const uint8_t a[6], unsigned sel);
void btAudioIfNeeded(nbt::most::Client& most);
void btEnsureIfNeeded(nbt::most::Client& most);
}  // namespace knob
