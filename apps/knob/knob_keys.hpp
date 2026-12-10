// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the controller's keys, turns and tilts

#pragma once
#include "apps/knob/knob.hpp"

namespace knob {
void onKnob(const nbt::car::CcsEvent& ev, void*);
}  // namespace knob
