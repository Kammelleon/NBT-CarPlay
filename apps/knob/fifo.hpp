// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the FIFO to the phone session, the stop flag and the clock

#pragma once
#include "apps/knob/knob.hpp"

namespace knob {
extern volatile sig_atomic_t g_stop;
void onSignal(int);
extern const char* g_fifo;
extern pthread_mutex_t g_mx;
extern unsigned g_sent;
extern unsigned g_dropped;
void forward(const char* line, size_t n);
long long nowMs();
void wheelKeyLine(unsigned key, int down, const char* what);
}  // namespace knob
