// SPDX-License-Identifier: GPL-3.0-only
// torque subscription state and atomic RAM record publication
#include "apps/hmi-plugin/cds.hpp"
#include "apps/hmi-plugin/cds_torque.hpp"
#include "apps/hmi-plugin/log.hpp"
#include "core/contract/ram3_car.h"
#include <fcntl.h>
#include <pthread.h>
#include <unistd.h>

namespace hmi_plugin {
namespace {
pthread_mutex_t torqueLock = PTHREAD_MUTEX_INITIALIZER;
bmw::PluginApp* torqueApp;
unsigned long long torqueSeq;
unsigned torqueRejected;

void clearTorqueFile() {
    unlink(RAM3_TORQUE);
    unlink(RAM3_TORQUE ".new");
}

void writeTorque(unsigned long long seq, long long sampleMs, int nm) {
    char line[64];
    const int size = formatTorqueLine(line, sizeof(line), seq, sampleMs, nm);
    if (size <= 0 || static_cast<size_t>(size) >= sizeof(line))
        return;
    const int fd = open(RAM3_TORQUE ".new", O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0)
        return;
    const bool written = write(fd, line, size) == size;
    const bool closed = close(fd) == 0;
    if (!written || !closed || rename(RAM3_TORQUE ".new", RAM3_TORQUE) != 0)
        unlink(RAM3_TORQUE ".new");
}

void logRaw(const char* what, const bmw::BasicString<unsigned short>& v, int value) {
    char raw[192];
    cdsText(v, raw, sizeof(raw));
    char message[224];
    snprintf(message, sizeof(message), "CDS engine.torque %s='%s'", what, raw);
    plog(message, value);
}

void logTorque(unsigned long long seq, int nm, const bmw::BasicString<unsigned short>& v) {
    if (seq == 1)
        logRaw("raw", v, nm);
    else if (seq <= 41)
        plog("CDS engine.torque", nm);
}
}

void startTorque(bmw::PluginApp* app) {
    pthread_mutex_lock(&torqueLock);
    clearTorqueFile();
    torqueSeq = 0;
    torqueRejected = 0;
    torqueApp = app;
    pthread_mutex_unlock(&torqueLock);
}

void stopTorque() {
    pthread_mutex_lock(&torqueLock);
    torqueApp = 0;
    clearTorqueFile();
    pthread_mutex_unlock(&torqueLock);
}

bool onTorque(void* app, const bmw::BasicString<unsigned short>& v) {
    const long long sampleMs = now_ms();
    pthread_mutex_lock(&torqueLock);
    int nm;
    if (torqueApp && app == torqueApp) {
        if (parseTorque(cdsData(v), nm)) {
            ++torqueSeq;
            logTorque(torqueSeq, nm, v);
            writeTorque(torqueSeq, sampleMs, nm);
        } else if (torqueRejected < 3) {   // an unexpected format must show up in the first log
            ++torqueRejected;
            logRaw("rejected", v, 0);
        }
    }
    pthread_mutex_unlock(&torqueLock);
    return true;
}
}
