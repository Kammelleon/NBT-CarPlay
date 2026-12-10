/* the files of the log guard: a log's copy and its first byte */
#ifndef NBT_SUPERVISOR_LOG_COPY_H
#define NBT_SUPERVISOR_LOG_COPY_H

long long guard_copy(const char* from, const char* to, long long skip, long long most);
int guard_gap(const char* name);

#endif
