// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the phone session's state

#pragma once
#include "apps/knob/knob.hpp"

namespace knob {
bool aaActive();
bool sessionRunning();
bool carPlaySession();
int mediaState();
}  // namespace knob
