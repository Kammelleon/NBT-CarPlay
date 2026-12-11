// SPDX-License-Identifier: GPL-3.0-only
// the running slot's proof and ignition-off record
#include "apps/hmi-plugin/slot.hpp"
#include "apps/hmi-plugin/log.hpp"
#include "platform/small-file/small-file.h"
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

namespace hmi_plugin {
namespace {
char g_attempt[SLOT_ID_SIZE];
int g_accessory = -1;
int g_pending = -1;
bool g_workerStarted = false;
pthread_mutex_t g_stateLock = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t g_fileLock = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t g_request = PTHREAD_COND_INITIALIZER;

bool commitSlotNames() {
    char path[160];
    slotPath("version", path, sizeof(path));
    return syncName(path);
}

bool writeKeyoff(const char* path) {
    char text[SLOT_ID_SIZE + 1];
    snprintf(text, sizeof(text), "%s\n", g_attempt);
    return writeFile(path, text, 1);
}

bool proveAttempt() {
    char path[160], text[SLOT_TEXT_SIZE + 1];
    SlotRecord state;
    slotPath(SLOT_STATE, path, sizeof(path));
    if (g_attempt[0] && slotRecordParse(text, readSmall(path, text, sizeof(text)), &state) &&
        slotIdEqual(state.id, g_attempt)) {
        state.proven = 1;
        state.strikes = state.spent = 0;
        slotRecordText(text, &state);
        if (!writeFile(path, text, 1)) return false;
        slotPath(SLOT_MARK, path, sizeof(path));
        unlink(path);
        return true;
    }
    slotPath(SLOT_MARK, path, sizeof(path));
    if (!slotLegacyMark(path) || unlink(path) != 0) return false;
    slotPath(SLOT_RETRY, path, sizeof(path));
    unlink(path);
    // an older loader sets its mark again at every start unless it finds the proven file
    slotPath(SLOT_PROVEN, path, sizeof(path));
    return writeFile(path, "", 1);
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
            slotPath(SLOT_KEYOFF, path, sizeof(path));
            if (present) {
                plog("key off seen: keyoff written", writeKeyoff(path));
            } else {
                plog("key on again: keyoff removed", unlink(path) == 0 && commitSlotNames());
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

bool slotAttemptFind() {
    pthread_mutex_lock(&g_fileLock);
    slotFind();
    char text[SLOT_LOADED_SIZE], attempt[SLOT_ID_SIZE] = "";
    if (!g_slot || slotLoadedParse(text, readSmall(RAM3_LOADED, text, sizeof(text)), attempt) != g_slot)
        attempt[0] = 0;
    const bool proven = slotProvenBefore(attempt);
    if (proven) attempt[0] = 0;
    pthread_mutex_lock(&g_stateLock);
    strcpy(g_attempt, attempt);
    g_accessory = g_pending = -1;
    pthread_mutex_unlock(&g_stateLock);
    pthread_mutex_unlock(&g_fileLock);
    if (proven) plog("slot proven before, not checked", 0);
    return g_slot && !proven;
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
    bool proved = g_slot && !slotHas(g_slot, SLOT_INSTALLING) && proveAttempt();
    if (proved) {
        pthread_mutex_lock(&g_stateLock);
        g_attempt[0] = 0;
        g_pending = -1;
        pthread_mutex_unlock(&g_stateLock);
        char path[160];
        slotPath(SLOT_KEYOFF, path, sizeof(path));
        unlink(path);
        proved = commitSlotNames();
    }
    pthread_mutex_unlock(&g_fileLock);
    plog("slot ran 2 minutes, proof committed", proved);
}
}
