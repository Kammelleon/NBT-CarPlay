/* the log guard's limits: the size of a log, of one copy, and how often the logs are looked at */
#ifndef NBT_SUPERVISOR_LOG_CUT_H
#define NBT_SUPERVISOR_LOG_CUT_H

/* every log in the runtime directory is written with O_APPEND and cut when over 128 KB (see README.md, Log guard) */
#define GUARD_MAX_BYTES 131072
#define GUARD_COPY_BYTES (4 * GUARD_MAX_BYTES)
#define GUARD_SLOW_MS 50
#define GUARD_SAID 8
#ifndef GUARD_EVERY_MS /* a host test looks without waiting */
#define GUARD_EVERY_MS 5000
#endif

#endif
