// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// page runtime paths and logging
#ifndef PLUGINS_BOOST_AND_TORQUE_PAGE_RUNTIME_HPP
#define PLUGINS_BOOST_AND_TORQUE_PAGE_RUNTIME_HPP

#include "core/contract/boost_and_torque.h"
#include "plugins/boost-and-torque/page/guard.hpp"
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

namespace page_runtime {
#define BOOST_AND_TORQUE_DIR "/var/opt/hmi/data/rw/Plugins/BoostAndTorque"
const page_guard::Paths guard_paths = {
    BOOST_AND_TORQUE_DIR, BOOST_AND_TORQUE_DIR "/armed", BOOST_AND_TORQUE_DIR "/attempt",
    BOOST_AND_TORQUE_DIR "/attempt.tmp", BOOST_AND_TORQUE_DIR "/disabled", BOOST_AND_TORQUE_DIR "/disabled.tmp",
    RAM3_BOOST_PAGE_LOADED, "/fs/usb0/disable_aacp.txt", "/fs/usb1/disable_aacp.txt"
};
const char speed_path[] = BOOST_AND_TORQUE_DIR "/speed";
const char reader_path[] = BOOST_AND_TORQUE_DIR "/nbt_boost";
#undef BOOST_AND_TORQUE_DIR
const char log_path[] = RAM3_BOOST_PAGE_LOG;
const off_t log_limit = 256 * 1024;

inline void log(const char* message) {
    char buffer[160];
    const int length = snprintf(buffer, sizeof buffer, "%s\n", message);
    if (length <= 0 || unsigned(length) >= sizeof buffer) return;
    const int fd = open(log_path, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd >= 0) {
        if (lseek(fd, 0, SEEK_END) > log_limit) ftruncate(fd, 0);
        write(fd, buffer, length);
        close(fd);
    }
}

inline bool allow() {
    const char* decision;
    const bool allowed = page_guard::allow(guard_paths, decision);
    log(decision);
    return allowed;
}

inline void prove() {
    log(page_guard::prove(guard_paths) ? "proof: attempt removed" : "proof: unlink failed");
}

inline uint64_t now_ms() {
    timespec now = {0, 0};
    clock_gettime(CLOCK_MONOTONIC, &now);
    return uint64_t(now.tv_sec) * 1000 + unsigned(now.tv_nsec) / 1000000;
}
}
#endif
