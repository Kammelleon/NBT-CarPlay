/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* the programs' logs: where each goes, the line it starts with and the limit of the persistent folder */
#include <sys/types.h>
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "core/supervisor/program_logs.h"

/* the programs' logs: each starts with a line saying what wrote it; with persistent logging the session logs go to
 * NBT_AA_LOG_DIR (see apps/supervisor/README.md, Logs of the programs) */
#define LOG_LIMIT (20LL * 1024 * 1024)
static const char* const LOG_KINDS[] = {"carplay-", "nbt_decoder-", "capture-", "decoder-", "hwvideo-"};
#define LOG_KIND_COUNT ((int)(sizeof(LOG_KINDS) / sizeof(LOG_KINDS[0])))
const char* g_log_dir;                 /* NBT_AA_LOG_DIR, or 0: every log in RAM (the runtime directory) */
static char g_log_newest[LOG_KIND_COUNT][48]; /* the newest log of each kind, kept by log_trim */

int log_kind(const char* name)
{
    int k;
    for (k = 0; name && k < LOG_KIND_COUNT; ++k)
        if (!strncmp(name, LOG_KINDS[k], strlen(LOG_KINDS[k])) && strstr(name, ".log"))
            return k;
    return -1;
}

/* the size of the regular files in a folder, and its oldest session log that may go (name into oldest, its time) */
static long long log_scan(const char* dir, int prev, char* oldest, size_t size, time_t* when)
{
    long long total = 0;
    DIR* d = opendir(dir);
    struct dirent* e;
    char path[320];
    struct stat st;
    while (d && (e = readdir(d))) {
        int k = log_kind(e->d_name);
        snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
        if (stat(path, &st) || !S_ISREG(st.st_mode))
            continue;
        total += st.st_size;
        if (k < 0 || (!prev && !strcmp(e->d_name, g_log_newest[k])))
            continue;
        if (!oldest[0] || st.st_mtime < *when) {
            snprintf(oldest, size, "%s", path);
            *when = st.st_mtime;
        }
    }
    if (d)
        closedir(d);
    return total;
}

static void log_trim(void)
{
    char prev[200];
    snprintf(prev, sizeof(prev), "%s.prev", g_log_dir);
    for (;;) {
        char oldest[320] = "";
        time_t when = 0;
        long long total = log_scan(prev, 1, oldest, sizeof(oldest), &when);
        if (!oldest[0])   /* the folder before goes first */
            total += log_scan(g_log_dir, 0, oldest, sizeof(oldest), &when);
        else {
            char unused[320] = "";
            time_t t = 0;
            total += log_scan(g_log_dir, 0, unused, sizeof(unused), &t);
        }
        if (total <= LOG_LIMIT)
            return;
        if (!oldest[0]) {
            printf("[native] logs: %lld bytes, over the limit, but only the newest session logs are left\n", total);
            return;
        }
        printf("[native] logs: %lld bytes, over the limit: %s removed\n", total, oldest);
        if (unlink(oldest))
            return;
    }
}

/* where log goes (RAM, or the persistent folder for a session log) and the line it starts with */
const char* log_place(char* const args[], const char* log, char* path, size_t size, char* head, size_t hsize)
{
    const int k = log_kind(log);
    const char* version = getenv("NBT_AA_VERSION");
    const char* slot = getenv("NBT_AA_SLOT");
    time_t now = time(0);
    char date[32] = "";
    size_t n;
    int i;
    snprintf(path, size, "%s", log);
    if (g_log_dir && k >= 0) {
        snprintf(g_log_newest[k], sizeof(g_log_newest[k]), "%s", log);
        log_trim();
        snprintf(path, size, "%s/%s", g_log_dir, log);
    }
    strftime(date, sizeof(date), "%Y-%m-%d %H:%M:%S", gmtime(&now));
    n = (size_t)snprintf(head, hsize, "=== %s %s UTC, version %s (%s)%s:", log, date, version ? version : "unknown",
                         slot ? slot : "no slot", g_log_dir && k >= 0 ? ", persistent" : "");
    for (i = 0; args[i] && n < hsize; ++i)
        n += (size_t)snprintf(head + n, hsize - n, " %s", args[i]);
    if (n < hsize)
        snprintf(head + n, hsize - n, "\n");
    else
        head[hsize - 2] = '\n';
    return path;
}
