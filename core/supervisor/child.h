/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* the programs the supervisor starts */
#ifndef NBT_SUPERVISOR_CHILD_H
#define NBT_SUPERVISOR_CHILD_H

#include <sys/types.h>

#define CINEMO_LIBRARY_PATH "/opt/mm/lib/cinemo:/opt/mm/lib:/lib:/usr/lib"
#define SYSTEM_LIBRARY_PATH "/opt/sys/lib:/lib:/usr/lib"
#define DECODER_LIBRARY_PATH "/proc/boot:/lib:/usr/lib:/opt/sys/lib"

typedef struct {
    pid_t pid; /* 0 = not running */
    int status;
    int adopted; /* not our child: nbt_decoder kept from the previous service run (keep_decoder) */
    /* status is its wait status and not in the journal yet: 1 = it ended by itself, 2 = child_end() ended it */
    int reaped;
} Child;

int child_alive(Child* c);
void child_end(Child* c);
Child child_spawn(char* const args[], const char* input, const char* log);
void spawn_with_libraries(Child* c, const char* path, char* const args[], const char* log);

#endif
