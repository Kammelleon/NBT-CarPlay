// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: calls: the pause over the phone's music, the car's telephone, the source for a call over CarPlay

#pragma once
#include "apps/knob/knob.hpp"

namespace knob {
extern const char* const kPhoneCall;
bool noPlayInCall(const char* what);
bool telCallNow();
bool telModeOn();
extern const char* const kTelToCp;
extern bool g_callPause;
bool isCallConnection(unsigned id);
void callState(int call, bool other);
extern volatile int g_telLive[3];
bool carPhoneConnected(bool* known);
bool idriveTelephoneConnected();
void onTelephone(const nbt::most::View& m, void*);
void telStatusIfNeeded(nbt::most::Client& most);
void telAsk(nbt::most::Client& most);
int telCpOnly();
void callSourceIfNeeded(nbt::most::Client& most);
void callIfNeeded();
}  // namespace knob
