// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the volume popup

#pragma once
#include "core/knob/knob.hpp"

namespace knob {
void onWheelVolume(const nbt::most::View& m);
void onVolKnob(const nbt::most::View& m, void*);
void onVolume(const nbt::most::View& m, void*);
}  // namespace knob
