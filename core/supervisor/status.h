/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* the service's state for the HMI (see apps/supervisor/README.md, Status) */
#ifndef NBT_SUPERVISOR_STATUS_H
#define NBT_SUPERVISOR_STATUS_H

#include "core/contract/ram3_screen.h"

#define HMI_STATE_FILE RAM3_STATE

extern int g_phone_present;
extern int g_phone_kind;
extern int g_reboot;

void status_report(const char* state, unsigned session);
void status_step(const char* what);
void keep_reported(unsigned session);

#endif
