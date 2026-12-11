/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* the driving side and the Android Auto DPI (see apps/supervisor/README.md, Driving side) */
#ifndef NBT_SUPERVISOR_CAR_CONFIG_H
#define NBT_SUPERVISOR_CAR_CONFIG_H

#include "core/contract/ram3_screen.h"

#define RECONNECT_FILE RAM3_RECONNECT

extern int g_side_env;
extern char g_dpi_env[16];

int side_word(const char* t);
void drive_side(void);
void interface_dpi(void);

#endif
