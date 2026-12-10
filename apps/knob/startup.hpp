// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the start, the main loop's steps and the end, called from main

#pragma once
#include "apps/knob/knob.hpp"

namespace knob {
unsigned wheelKey(const char* name, unsigned dflt);
void startProcess(bool trace);
void startRoutes(nbt::most::Client& most, bool trace);
void startTelephone(nbt::most::Client& most, bool trace);
void startBluetooth();
void startClients(bool trace);
bool startFiles(nbt::most::Client& most, bool trace);
void runSends(nbt::most::Client& most, const std::vector<nbt::most::Msg>& sends);
void runCounterAsk(nbt::most::Client& most, int& counterAsks, long long& nextCounterAsk);
void runHmiKey(nbt::most::Client& most);
void runSteps(nbt::most::Client& most, bool trace);
void runReport(nbt::most::Client& most, long el, long& last_report);
void runEnd(nbt::most::Client& most, bool trace, bool subscribed);
}  // namespace knob
