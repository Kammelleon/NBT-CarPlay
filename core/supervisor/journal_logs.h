/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* the names of a session's logs and which of them are old (see apps/supervisor/README.md, Per-session log names) */
#ifndef NBT_JOURNAL_LOGS_H
#define NBT_JOURNAL_LOGS_H

#include <stddef.h>
#include <stdio.h>
#include <string.h>

/* The service names a session's logs "<kind>-<N>.log" (capture-, decoder-, hwvideo-, nbt_decoder-, carplay-).
 * For such a name: the length of "<kind>-", and *session = N. 0 for any other name (window.log, knob.log, ...). */
static size_t nj_session_log(const char* name, unsigned* session)
{
    const char* dash = strrchr(name, '-');
    const char* p;
    unsigned v = 0;
    if (!dash || dash == name)
        return 0;
    p = dash + 1;
    if (*p < '0' || *p > '9')
        return 0;
    while (*p >= '0' && *p <= '9')
        v = v * 10 + (unsigned)(*p++ - '0');
    if (strcmp(p, ".log"))
        return 0;
    *session = v;
    return (size_t)(dash - name) + 1;
}

/* 1 when a log of session log_session is older than the last two sessions before the one that starts now */
static int nj_old_session(unsigned log_session, unsigned now_session)
{
    return now_session >= 3 && log_session <= now_session - 3;
}

#endif
