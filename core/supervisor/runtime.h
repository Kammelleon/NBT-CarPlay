/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* the runtime directory, the plugin's request file and the switch of automatic connection */
#ifndef NBT_SUPERVISOR_RUNTIME_H
#define NBT_SUPERVISOR_RUNTIME_H

#include "core/contract/ram3_package.h"
#include "core/contract/ram3_screen.h"

#define RUNTIME_DIR RAM3_RUNTIME
#define HMI_REQUEST_FILE RAM3_REQUEST
/* the "Connect automatically" switch of iDrive's menu (aa_entry_plugin), read before every connection */
#define GATE_FILE "/var/opt/hmi/data/rw/NbtAndroidAutoRT/gate-on"

#endif
