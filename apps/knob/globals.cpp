// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: every namespace-scope object with a constructor or destructor, in one file so their order stays fixed

#include "core/knob/knob.hpp"
#include "core/knob/bluetooth.hpp"
#include "apps/knob/cluster.hpp"
#include "core/knob/handsfree.hpp"
#include "plugins/carplay/knob/tel.hpp"

namespace knob {
std::vector<uint8_t> g_btList;        // under g_btMx: 204C's last device list (C10)
nbt::DsiClient g_hf;
nbt::DsiClient g_am;
std::string g_telLast;
namespace kl {
List g_cur;
Call g_call;
std::string g_title;
}  // namespace kl
}  // namespace knob
