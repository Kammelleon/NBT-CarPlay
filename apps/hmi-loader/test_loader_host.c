// SPDX-License-Identifier: GPL-3.0-only
// host entry point for the loader's slot safety scenarios

#include <assert.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>

#define RT "rt/"
#define RAM3_SLOT "link"
#define RAM3_SLOT_INFO "info"
#define RAM3_LOADED "loaded"
#define USB0_DISABLE "usb0-disable"
#define USB1_DISABLE "usb1-disable"

static const char *failOpen;

static int fakeOpen(const char *path, int flags, ...)
{
    if (failOpen && strcmp(path, failOpen) == 0) return -1;
    if (!(flags & O_CREAT)) return open(path, flags);
    va_list args;
    va_start(args, flags);
    int mode = va_arg(args, int);
    va_end(args);
    return open(path, flags, mode);
}

static int pathmgr_symlink(const char *, const char *);
static int pathmgr_unlink(const char *);
static void *fakeDlopen(const char *, int);
static void *fakeDlsym(void *, const char *);

#include <dlfcn.h>
#define open fakeOpen
#define dlopen fakeDlopen
#define dlsym fakeDlsym
#include "apps/hmi-loader/aa_loader.c"
#undef open
#undef dlopen
#undef dlsym

#include "apps/hmi-loader/test_loader_fixtures.inc"
#include "apps/hmi-loader/test_loader_cases.inc"

static int runCase(const char *name, void (*scenario)(void))
{
    reset();
    writeSlot('a', MAIN, "");
    pid_t pid = fork();
    assert(pid >= 0);
    if (!pid) {
        scenario();
        _exit(0);
    }
    int status;
    assert(waitpid(pid, &status, 0) == pid);
    int ok = WIFEXITED(status) && WEXITSTATUS(status) == 0;
    printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    return !ok;
}

int main(void)
{
    const struct rlimit noCore = {0, 0};
    assert(setrlimit(RLIMIT_CORE, &noCore) == 0);
    char folder[] = "loader-host-XXXXXX";
    assert(mkdtemp(folder) && chdir(folder) == 0);
    assert(mkdir("rt", 0700) == 0 && mkdir(RT "slot-a", 0700) == 0 && mkdir(RT "slot-b", 0700) == 0);
    const struct {
        const char *name;
        void (*scenario)(void);
    } cases[] = {
        {"1. clean slot", clean},
        {"2. proven slot", proven},
        {"3. fallback after a crash", fallback},
        {"4. both slots crash", bothCrash},
        {"5. one ignition-off retry", retryOnce},
        {"6. repeated ignition-off", repeatedKeyOff},
        {"7. proof restores the retry", provenRetry},
        {"8. iDrive restarts in the same boot", sameBoot},
        {"9. create repeats in one process", repeatCreate},
        {"10. install in progress", installing},
        {"11. legacy empty mark", legacy},
        {"12. unwritable mark", unwritable},
        {"13. USB disable file", usbDisabled},
        {"14. worst-case load counts", worstCase},
    };
    int failed = 0;
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
        failed |= runCase(cases[i].name, cases[i].scenario);
    reset();
    assert(rmdir(RT "slot-a") == 0 && rmdir(RT "slot-b") == 0 && rmdir("rt") == 0);
    assert(chdir("..") == 0 && rmdir(folder) == 0);
    return failed;
}
