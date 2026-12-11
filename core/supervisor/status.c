/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* the service's state for the HMI: status.txt, the state file and the session's stage */
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>

#include "core/base/clock.h"
#include "core/supervisor/log_guard.h"
#include "core/supervisor/status.h"

#define HMI_STEP_FILE RAM3_STEP

/* status.txt (private) and a world-readable copy /fs/ram3/nbt-aa-state for the HMI plugin, rewritten at least every 2 s
 * while the service runs. A stale file means the service is down (states: see apps/supervisor/README.md, Status) */
int g_phone_present;
int g_phone_kind; /* the found phone: 0 none / several, 1 Android, 2 iPhone (or the CarPlay bridge board) */
int g_reboot; /* reboot.required: the picture comes back only after a reboot (decoder_ready) */
static long long g_last_report;
static char g_last_state[32];

void status_report(const char* state, unsigned session)
{
    FILE* f = fopen("status.tmp", "w");
    if (f) {
        fprintf(f, "pid=%d\nstate=%s\nsession=%u\nphone=%d\nreboot=%d\n", (int)getpid(), state, session,
                g_phone_present, g_reboot);
        fclose(f);
        rename("status.tmp", "status.txt");
    }
    f = fopen(HMI_STATE_FILE ".tmp", "w");
    if (f) {
        fprintf(f, "state=%s\nphone=%d\nsession=%u\nreboot=%d\nkind=%s\n", state, g_phone_present, session, g_reboot,
                g_phone_kind == 2 ? "carplay" : g_phone_kind == 1 ? "android" : "none");
        fclose(f);
        chmod(HMI_STATE_FILE ".tmp", 0644);
        rename(HMI_STATE_FILE ".tmp", HMI_STATE_FILE);
    }
    {
        /* the guard runs whenever a state is reported, not when it changes: around a change the service measures
         * time ("ended early" for nbt_carplay) and a cut must not be part of that */
        const int again = !strcmp(g_last_state, state);
        snprintf(g_last_state, sizeof(g_last_state), "%s", state);
        g_last_report = clock_ms();
        if (again)
            log_guard();
    }
    /* the session's stage (step below) belongs to a session: gone when there is none */
    if (strcmp(state, "connecting") && strcmp(state, "starting_decoder") && strcmp(state, "running"))
        unlink(HMI_STEP_FILE);
}

/* the session's stage for the HMI page: one line in /fs/ram3/nbt-aa-step, replaced at each stage; the session
 * programs write it, "ready" once the first picture arrived. Removed when the state leaves the session */
void status_step(const char* what)
{
    FILE* f = fopen(HMI_STEP_FILE ".tmp", "w");
    printf("[native] step: %s\n", what);
    if (!f)
        return;
    fprintf(f, "%s\n", what);
    fclose(f);
    chmod(HMI_STEP_FILE ".tmp", 0644);
    rename(HMI_STEP_FILE ".tmp", HMI_STEP_FILE);
}

void keep_reported(unsigned session)
{
    if (clock_ms() - g_last_report >= 2000)
        status_report(g_last_state, session);
}
