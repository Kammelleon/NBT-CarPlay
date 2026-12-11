// SPDX-License-Identifier: GPL-3.0-only
// the reader's RAM files: want record, lock and boost record
#ifndef PLUGINS_BOOST_AND_TORQUE_READER_FILES_HPP
#define PLUGINS_BOOST_AND_TORQUE_READER_FILES_HPP

#include "core/contract/boost_and_torque.h"
#include "plugins/boost-and-torque/reader/schedule.hpp"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

namespace boost {

inline long long nowMs(long long* rounded_up_ms = NULL) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t) != 0) return -1;
    const long long ms = (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
    if (rounded_up_ms) *rounded_up_ms = ms + (t.tv_nsec % 1000000 != 0);
    return ms;
}

inline size_t readWant(const char* path, char (&line)[32]) {
    const int fd = open(path, O_RDONLY | O_NONBLOCK);
    if (fd < 0) return 0;
    const ssize_t n = read(fd, line, sizeof(line));
    const bool closed = close(fd) == 0;
    return closed && n > 0 && n < (ssize_t)sizeof(line) ? (size_t)n : 0;
}

inline unsigned readWantPeriod(unsigned override_ms) {
    char line[32];
    const size_t n = readWant(RAM3_BOOST_WANT, line);
    return wantPeriod(line, n, nowMs(), override_ms);
}

inline bool lockReader() {
    const int fd = open(RAM3_BOOST_LOCK, O_WRONLY | O_CREAT, 0644);
    if (fd < 0) return false;
    struct flock lock;
    memset(&lock, 0, sizeof(lock));
    lock.l_type = F_WRLCK;
    if (fcntl(fd, F_SETLK, &lock) != -1) return true;
    const int error = errno;
    close(fd);
    errno = error;
    return false;
}

inline bool removeFile(const char* path) {
    if (unlink(path) == 0 || errno == ENOENT) return true;
    perror(path);
    return false;
}

inline bool removeBoost() {
    const bool output = removeFile(RAM3_BOOST_V2);
    return removeFile(RAM3_BOOST_V2 ".new") && output;
}

struct Samples {
    unsigned long long seq;
    long long live_ms, ambient_ms;
    unsigned live, ambient;

    Samples() : seq(0), live_ms(0), ambient_ms(0), live(0), ambient(0) {}

    void accept(unsigned did, const Reply& reply) {
        ++seq;
        if (did == kLive) {
            live = reply.raw;
            live_ms = reply.at_ms;
        } else {
            ambient = reply.raw;
            ambient_ms = reply.at_ms;
        }
    }

    bool publish() const {
        char line[96];
        const int n = snprintf(line, sizeof(line), "%llu %lld %u %lld %u\n", seq, live_ms, live, ambient_ms, ambient);
        if (n < 0 || n >= (int)sizeof(line)) return false;
        const int fd = open(RAM3_BOOST_V2 ".new", O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd < 0) return false;
        const bool written = write(fd, line, n) == n;
        const bool closed = close(fd) == 0;
        return written && closed && rename(RAM3_BOOST_V2 ".new", RAM3_BOOST_V2) == 0;
    }
};

}

#endif
