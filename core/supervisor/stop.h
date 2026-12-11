/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* the stop request: set by SIGTERM and SIGINT */
#ifndef NBT_SUPERVISOR_STOP_H
#define NBT_SUPERVISOR_STOP_H

#include <signal.h>

extern volatile sig_atomic_t stopping;

#endif
