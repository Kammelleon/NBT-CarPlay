/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* journal lines for programs and sessions that ended */
#ifndef NBT_SUPERVISOR_ENDED_H
#define NBT_SUPERVISOR_ENDED_H

#include "core/supervisor/child.h"

void ended_noted(Child* c, const char* name);
void session_end_noted(unsigned session, const char* kind, long long ran_ms, Child* c, const char* log);

#endif
