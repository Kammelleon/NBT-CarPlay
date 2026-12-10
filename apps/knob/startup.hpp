// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the start, the main loop's steps and the end, called from main

#pragma once
#include "apps/knob/knob.hpp"

namespace knob {
unsigned wheelKey(const char* name, unsigned dflt);
void startupProcess(bool trace);
void startupRoutes(nbt::most::Client& most, bool trace);
void startupTelephone(nbt::most::Client& most, bool trace);
void startupBluetooth();
void startupClients(bool trace);
bool startupFiles(nbt::most::Client& most, bool trace);
void loopSends(nbt::most::Client& most, const std::vector<nbt::most::Msg>& sends);
void loopCounterAsk(nbt::most::Client& most, int& counterAsks, long long& nextCounterAsk);
void loopHmiKey(nbt::most::Client& most);
void loopChecks(nbt::most::Client& most, bool trace);
void loopReport(nbt::most::Client& most, long el, long& last_report);
void loopShutdown(nbt::most::Client& most, bool trace, bool subscribed);
}  // namespace knob
