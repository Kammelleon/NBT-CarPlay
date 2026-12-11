// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// file markers for page startup and proof
#ifndef PLUGINS_BOOST_AND_TORQUE_PAGE_GUARD_HPP
#define PLUGINS_BOOST_AND_TORQUE_PAGE_GUARD_HPP

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

namespace page_guard {
struct Paths {
    const char *directory, *armed, *attempt, *attempt_tmp, *disabled, *disabled_tmp;
    const char *loaded, *usb0, *usb1;
};

inline bool absent(const char* path) {
    return access(path, F_OK) == -1 && errno == ENOENT;
}

inline void sync_directory(const char* directory) {
    const int fd = open(directory, O_RDONLY);
    if (fd >= 0) {
        fsync(fd);
        close(fd);
    }
}

inline bool mark(const char* directory, const char* path, const char* temporary) {
    // a temporary left by a power cut must not block every later start
    unlink(temporary);
    const int fd = open(temporary, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return false;
    const bool written = write(fd, "1\n", 2) == 2 && fsync(fd) == 0;
    const bool closed = close(fd) == 0;
    if (written && closed && rename(temporary, path) == 0) {
        sync_directory(directory);
        // the final name must be on the flash too, not only the temporary's contents
        const int final_fd = open(path, O_WRONLY);
        if (final_fd >= 0) {
            const bool synced = fsync(final_fd) == 0;
            if (close(final_fd) == 0 && synced) return true;
        }
        return false;
    }
    unlink(temporary);
    return false;
}

inline bool allow(const Paths& paths, const char*& decision) {
    if (!absent(paths.usb0) || !absent(paths.usb1)) {
        decision = "skip: USB disable";
        return false;
    }
    if (!absent(paths.disabled)) {
        decision = "skip: disabled";
        return false;
    }
    const bool same_boot = !absent(paths.loaded);
    if (same_boot || !absent(paths.attempt)) {
        const bool disabled = mark(paths.directory, paths.disabled, paths.disabled_tmp);
        if (same_boot) decision = disabled ? "skip: same-boot restart; disabled" :
                                             "skip: same-boot restart; disabled write failed";
        else decision = disabled ? "skip: unproven attempt; disabled" :
                                  "skip: unproven attempt; disabled write failed";
    } else if (access(paths.armed, F_OK) != 0) decision = "skip: not armed";
    else if (!mark(paths.directory, paths.attempt, paths.attempt_tmp)) decision = "skip: attempt write failed";
    else {
        const int fd = open(paths.loaded, O_WRONLY | O_CREAT | O_EXCL, 0644);
        if (fd >= 0 && close(fd) == 0) {
            decision = "load: attempt recorded";
            return true;
        }
        decision = "skip: RAM mark write failed";
    }
    return false;
}

inline bool prove(const Paths& paths) {
    if (unlink(paths.attempt) != 0) return false;
    sync_directory(paths.directory);
    return true;
}
}
#endif
