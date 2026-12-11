// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// exercise page startup markers on a host filesystem
#include "plugins/boost-and-torque/page/guard.hpp"
#include <assert.h>
#include <stdlib.h>
#include <string>

namespace {
const char* const names[] = {
    "armed", "attempt", "attempt.tmp", "disabled", "disabled.tmp", "loaded", "usb0", "usb1"
};

class Fixture {
public:
    Fixture() {
        char scratch[] = "/tmp/boost-and-torque-XXXXXX";
        const char* created = mkdtemp(scratch);
        assert(created);
        directory = created;
        for (unsigned i = 0; i < sizeof names / sizeof names[0]; ++i) {
            files[i] = directory + "/" + names[i];
        }
        const page_guard::Paths fixture_paths = {
            directory.c_str(), files[0].c_str(), files[1].c_str(), files[2].c_str(), files[3].c_str(),
            files[4].c_str(), files[5].c_str(), files[6].c_str(), files[7].c_str()
        };
        paths = fixture_paths;
    }

    ~Fixture() {
        for (unsigned i = 0; i < sizeof names / sizeof names[0]; ++i) unlink(files[i].c_str());
        assert(rmdir(directory.c_str()) == 0);
    }

    void expect(bool allowed, const char* message) {
        const char* decision = 0;
        assert(page_guard::allow(paths, decision) == allowed);
        assert(std::string(decision) == message);
        puts(decision);
    }

    page_guard::Paths paths;

private:
    std::string directory;
    std::string files[sizeof names / sizeof names[0]];
};

void touch(const char* path) {
    const int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0644);
    assert(fd >= 0);
    assert(close(fd) == 0);
}

void first_start_and_proof() {
    Fixture f;
    f.expect(false, "skip: not armed");
    assert(page_guard::absent(f.paths.attempt));
    touch(f.paths.armed);
    f.expect(true, "load: attempt recorded");
    assert(!page_guard::absent(f.paths.attempt));
    assert(!page_guard::absent(f.paths.loaded));
    assert(page_guard::prove(f.paths));
    assert(page_guard::absent(f.paths.attempt));
    puts("proof: attempt removed");
    f.expect(false, "skip: same-boot restart; disabled");
    assert(!page_guard::absent(f.paths.disabled));
}

void leftover_attempt() {
    Fixture f;
    touch(f.paths.armed);
    touch(f.paths.attempt);
    f.expect(false, "skip: unproven attempt; disabled");
    assert(!page_guard::absent(f.paths.disabled));
    assert(page_guard::absent(f.paths.loaded));
}

void vetoes() {
    Fixture f;
    touch(f.paths.armed);
    touch(f.paths.usb0);
    f.expect(false, "skip: USB disable");
    assert(unlink(f.paths.usb0) == 0);
    touch(f.paths.usb1);
    f.expect(false, "skip: USB disable");
    assert(unlink(f.paths.usb1) == 0);
    touch(f.paths.disabled);
    f.expect(false, "skip: disabled");
    assert(page_guard::absent(f.paths.attempt));
    assert(page_guard::absent(f.paths.loaded));
}

void write_failures() {
    Fixture f;
    touch(f.paths.armed);
    const std::string missing = std::string(f.paths.directory) + "/missing/marker";
    f.paths.attempt_tmp = missing.c_str();
    f.expect(false, "skip: attempt write failed");
    assert(page_guard::absent(f.paths.loaded));
    assert(page_guard::absent(f.paths.attempt));
    touch(f.paths.attempt);
    f.paths.disabled_tmp = missing.c_str();
    f.expect(false, "skip: unproven attempt; disabled write failed");
    assert(!page_guard::absent(f.paths.attempt));
}

void ram_write_failure() {
    Fixture f;
    touch(f.paths.armed);
    const std::string missing = std::string(f.paths.directory) + "/missing/loaded";
    f.paths.loaded = missing.c_str();
    f.expect(false, "skip: RAM mark write failed");
    f.expect(false, "skip: unproven attempt; disabled");
    assert(!page_guard::absent(f.paths.disabled));
}
}

void leftover_temporary() {
    Fixture f;
    touch(f.paths.armed);
    touch(f.paths.attempt_tmp);
    f.expect(true, "load: attempt recorded");
    assert(!page_guard::absent(f.paths.attempt));
    assert(page_guard::absent(f.paths.attempt_tmp));
}

int main() {
    first_start_and_proof();
    leftover_attempt();
    vetoes();
    write_failures();
    ram_write_failure();
    leftover_temporary();
    puts("ALL OK");
}
