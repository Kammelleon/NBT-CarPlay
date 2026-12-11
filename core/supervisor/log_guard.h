/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* the logs the size guard watches (see apps/supervisor/README.md, Log guard) */
#ifndef NBT_SUPERVISOR_LOG_GUARD_H
#define NBT_SUPERVISOR_LOG_GUARD_H

#include <sys/types.h>

typedef struct {
    char name[40];      /* in the runtime directory; "" = free entry */
    pid_t group;        /* process group of the program that writes it (child_spawn); 0 = this service (native.log) */
    size_t kind;        /* "<kind>-<N>.log": the length of "<kind>-"; 0 = a log for the whole run */
    unsigned session;   /* its N */
    int head;           /* <name>.head is written: the next copy goes to <name>.1 */
    int off;            /* never rotated again */
    long long cut_from; // size at the last cut, until looked at again; 0 = none
    int said;           // journal lines about its cuts, GUARD_SAID at most
} GuardLog;

extern GuardLog g_logs[32];
#define GUARD_LOGS ((int)(sizeof(g_logs) / sizeof(g_logs[0])))

void guard_add(const char* name, pid_t group);
void old_logs(unsigned session);
void own_log_appends(void);
void log_guard(void);

#endif
