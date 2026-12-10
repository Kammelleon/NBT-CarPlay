/* the programs the supervisor starts */
#ifndef NBT_SUPERVISOR_CHILD_H
#define NBT_SUPERVISOR_CHILD_H

#include <sys/types.h>

typedef struct {
    pid_t pid; /* 0 = not running */
    int status;
    int adopted; /* not our child: nbt_decoder kept from the previous service run (keep_decoder) */
    int reaped;  /* status is its wait status and not in the journal yet: 1 = it ended by itself, 2 = end() ended it */
} Child;

int alive(Child* c);
void end(Child* c);
Child child_spawn(char* const args[], const char* input, const char* log);

#endif
