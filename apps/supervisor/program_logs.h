/* the programs' logs (see README.md, Logs of the programs) */
#ifndef NBT_SUPERVISOR_PROGRAM_LOGS_H
#define NBT_SUPERVISOR_PROGRAM_LOGS_H

#include <stddef.h>

extern const char* g_log_dir;

int log_kind(const char* name);
const char* log_place(char* const args[], const char* log, char* path, size_t size, char* head, size_t hsize);

#endif
