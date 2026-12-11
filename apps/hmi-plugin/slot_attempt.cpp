// SPDX-License-Identifier: GPL-3.0-only
// the running slot's proof and ignition-off record
#include "apps/hmi-plugin/slot.hpp"
#include "apps/hmi-plugin/log.hpp"
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

namespace hmi_plugin {
namespace {
const size_t kAttemptSize = 48;
char g_attempt[kAttemptSize];
int g_accessory = -1;
int g_pending = -1;
bool g_workerStarted = false;
pthread_mutex_t g_stateLock = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t g_fileLock = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t g_request = PTHREAD_COND_INITIALIZER;

void readAttempt(const char* path, char (&attempt)[kAttemptSize]) {
    attempt[0] = 0;
    const int fd = open(path, O_RDONLY);
    if (fd < 0) return;
    const ssize_t n = read(fd, attempt, sizeof(attempt) - 1);
    const bool closed = close(fd) == 0;
    if (closed && n > 1 && n < (ssize_t)sizeof(attempt) - 1 && attempt[n - 1] == '\n' &&
        !memchr(attempt, '\0', n) && !memchr(attempt, '\n', n - 1) && !memchr(attempt, '\r', n)) {
        attempt[n] = 0;
    } else {
        attempt[0] = 0;
    }
}

// fsync of any file on the power-safe file system commits a snapshot: renames and unlinks before it are kept
bool commitNames(const char* name = kSlotMark) {
    char path[160];
    slotPath(name, path, sizeof(path));
    const int fd = open(path, O_WRONLY);
    if (fd < 0) return false;
    const bool synced = fsync(fd) == 0;
    return close(fd) == 0 && synced;
}

bool writeKeyoff(const char* path) {
    char tmp[168];
    slotPath("keyoff.tmp", tmp, sizeof(tmp));
    const int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return false;
    const ssize_t size = strlen(g_attempt);
    const bool written = write(fd, g_attempt, size) == size && fsync(fd) == 0;
    const bool closed = close(fd) == 0;
    if (written && closed && rename(tmp, path) == 0) return commitNames();
    unlink(tmp);
    return false;
}

void* keyoffWorker(void*) {
    for (;;) {
        pthread_mutex_lock(&g_stateLock);
        while (g_pending < 0) pthread_cond_wait(&g_request, &g_stateLock);
        pthread_mutex_unlock(&g_stateLock);

        pthread_mutex_lock(&g_fileLock);
        pthread_mutex_lock(&g_stateLock);
        const int present = g_pending;
        g_pending = -1;
        pthread_mutex_unlock(&g_stateLock);
        if (present >= 0) {
            char path[160];
            slotPath(kSlotKeyoff, path, sizeof(path));
            if (present) {
                plog("key off seen: keyoff written", writeKeyoff(path));
            } else {
                plog("key on again: keyoff removed", unlink(path) == 0 && commitNames());
            }
        }
        pthread_mutex_unlock(&g_fileLock);
    }
    return 0;
}

bool startWorker() {
    pthread_attr_t attr;
    pthread_t thread;
    if (pthread_attr_init(&attr) != 0) return false;
    const bool started = pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED) == 0 &&
                         pthread_create(&thread, &attr, keyoffWorker, 0) == 0;
    pthread_attr_destroy(&attr);
    return started;
}
}

void slotAttemptFind() {
    pthread_mutex_lock(&g_fileLock);
    slotFind();
    char path[160], attempt[kAttemptSize] = "";
    if (g_slot) {
        slotPath(kSlotMark, path, sizeof(path));
        readAttempt(path, attempt);
    }
    pthread_mutex_lock(&g_stateLock);
    strcpy(g_attempt, attempt);
    g_accessory = g_pending = -1;
    pthread_mutex_unlock(&g_stateLock);
    pthread_mutex_unlock(&g_fileLock);
}

void slotAccessory(int accessory) {
    pthread_mutex_lock(&g_stateLock);
    if (g_attempt[0] && (accessory == 1 || (accessory == 0 && g_accessory == 1))) {
        if (!g_workerStarted) g_workerStarted = startWorker();
        if (g_workerStarted) {
            g_pending = !accessory;
            pthread_cond_signal(&g_request);
        }
    }
    g_accessory = accessory;
    pthread_mutex_unlock(&g_stateLock);
}

void slotProve() {
    pthread_mutex_lock(&g_fileLock);
    char path[160], current[kAttemptSize];
    slotPath(kSlotMark, path, sizeof(path));
    readAttempt(path, current);
    // an install into this slot clears the marks itself, and an older loader honours only the mark meanwhile
    bool removed = !slotHas(g_slot, "installing") && strcmp(current, g_attempt) == 0 &&
                   (g_attempt[0] || slotLegacyMark(path)) && unlink(path) == 0;
    if (removed) {
        pthread_mutex_lock(&g_stateLock);
        g_attempt[0] = 0;
        g_pending = -1;
        pthread_mutex_unlock(&g_stateLock);
        slotPath(kSlotKeyoff, path, sizeof(path));
        unlink(path);
        slotPath(kSlotRetry, path, sizeof(path));
        unlink(path);
        removed = commitNames("version");
    }
    pthread_mutex_unlock(&g_fileLock);
    plog("slot ran 2 minutes, its mark removed", removed);
}
}
