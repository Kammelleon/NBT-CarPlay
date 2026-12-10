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
    int reaped;  /* status is its wait status and not in the journal yet: 1 = it ended by itself, 2 = end() ended it */
} Child;

int alive(Child* c);
void child_end(Child* c);
Child child_spawn(char* const args[], const char* input, const char* log);
Child spawn_with_libraries(const char* path, char* const args[], const char* log);

#endif
