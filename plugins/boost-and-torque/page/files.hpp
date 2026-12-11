// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// read the source records and publish the page focus lease
#ifndef PLUGINS_BOOST_AND_TORQUE_PAGE_FILES_HPP
#define PLUGINS_BOOST_AND_TORQUE_PAGE_FILES_HPP

#include "core/contract/boost_and_torque.h"
#include "core/contract/ram3_car.h"
#include "plugins/boost-and-torque/page/values.hpp"
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace page_files {
const char boost_path[] = RAM3_BOOST_V2;
const char torque_path[] = RAM3_TORQUE;
const char want_path[] = RAM3_BOOST_WANT;
const char want_temp_path[] = RAM3_BOOST_WANT ".new";

inline void read_line(const char* path, page_values::Line& line) {
    line.size = 0;
    const int fd = open(path, O_RDONLY | O_NONBLOCK);
    if (fd < 0) return;
    struct stat status;
    const ssize_t length = fstat(fd, &status) == 0 && S_ISREG(status.st_mode)
        ? read(fd, line.bytes, sizeof line.bytes) : 0;
    close(fd);
    if (length > 0 && unsigned(length) < sizeof line.bytes) line.size = unsigned(length);
}

inline void publish_want(uint64_t now_ms, unsigned period_ms) {
    char line[32];
    const int length = page_values::want_line(line, sizeof line, now_ms, period_ms);
    if (length <= 0 || unsigned(length) >= sizeof line) return;
    const int fd = open(want_temp_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return;
    const bool complete = write(fd, line, length) == length;
    const bool closed = close(fd) == 0;
    if (!complete || !closed || rename(want_temp_path, want_path) != 0) unlink(want_temp_path);
}

inline void clear_want() { unlink(want_path); }
}
#endif
