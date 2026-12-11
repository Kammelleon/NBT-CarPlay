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
#include "apps/hmi-loader/test_loader_limits.inc"
#include "apps/hmi-loader/test_loader_older.inc"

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
        {"2. proven slot survives one early crash and clears strikes at proof", proven},
        {"3. proven slot falls back after two crashes", provenFallback},
        {"4. unproven slot falls back after one crash", fallback},
        {"5. both unproven slots crash", bothCrash},
        {"6. only one key-off allowance", repeatedKeyOff},
        {"7. proof restores the allowance", provenRetry},
        {"8. same-boot restart charges once and removes key-off", sameBoot},
        {"9. create repeats in one process", repeatCreate},
        {"10. install in progress", installing},
        {"11. empty mark is a veto", emptyMark},
        {"12. corrupt state", corrupt},
        {"13. unreadable state", unreadable},
        {"14. unwritable state", unwritable},
        {"15. USB disable file", usbDisabled},
        {"16. planned reboot refunds only its own charge", refund},
        {"17. both proven: 4 bad boots", bothProven},
        {"18. both proven with key-off: 6 bad boots", bothProvenKeyoff},
        {"19. proven and unproven: 3 bad boots", mixed},
        {"20. proven and unproven with key-off: 5 bad boots", mixedKeyoff},
        {"21. every attempt is marked before its charge", attemptMark},
        {"22. a mark of another attempt neither vetoes nor proves", staleMark},
        {"23. older plugin proves by removing the mark", olderPlugin},
        {"24. same-boot restart after an older plugin's proof", olderSameBoot},
        {"25. a proof read from an older plugin survives failed writes", interruptedProof},
        {"26. an older plugin's proof survives a failed same-boot charge", interruptedCharge},
        {"27. an install lock taken during the load stops it", lockedAtLoad},
    };
    int failed = 0;
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
        failed |= runCase(cases[i].name, cases[i].scenario);
    reset();
    assert(rmdir(RT "slot-a") == 0 && rmdir(RT "slot-b") == 0 && rmdir("rt") == 0);
    assert(chdir("..") == 0 && rmdir(folder) == 0);
    return failed;
}
