// SPDX-License-Identifier: GPL-3.0-only
// host fixtures for loading slots in separate iDrive processes

static int links, unlinks, opens, creates;
static char linked;
static int appMarker;

static int pathmgr_symlink(const char *target, const char *path)
{
    assert(strcmp(path, RAM3_SLOT) == 0);
    assert(strcmp(target, RT "slot-a") == 0 || strcmp(target, RT "slot-b") == 0);
    linked = target[strlen(target) - 1];
    ++links;
    return 0;
}

static int pathmgr_unlink(const char *path)
{
    assert(strcmp(path, RAM3_SLOT) == 0);
    ++unlinks;
    return 0;
}

static void *fakeCreate(void *dispatcher, const char *name, const void *parameters, const void *configuration)
{
    assert(dispatcher == &appMarker && !strcmp(name, "test") && !parameters && !configuration);
    ++creates;
    return &appMarker;
}

static void *fakeDlopen(const char *path, int mode)
{
    assert(strcmp(path, linked == 'a' ? RT "slot-a/" MAIN : RT "slot-b/" MAIN) == 0);
    assert(mode == (RTLD_NOW | RTLD_LOCAL));
    ++opens;
    return &appMarker;
}

static void *fakeDlsym(void *handle, const char *symbol)
{
    static struct PluginAppInfo fake = {1, 0, "fake", "test", fakeCreate, 0};
    assert(handle == &appMarker && strcmp(symbol, "pluginAppInfo") == 0);
    return &fake;
}

static void fresh(void)
{
    unlink(RAM3_SLOT);
    unlink(RAM3_SLOT_INFO);
    unlink(RAM3_LOADED);
}

static void reset(void)
{
    const char *const files[] = {MAIN, MARK, "keyoff", "retry", "installing", "unproven.tmp", "retry.tmp"};
    char path[128];
    fresh();
    unlink(USB0_DISABLE);
    for (char slot = 'a'; slot <= 'b'; ++slot) {
        for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); ++i) {
            slotPath(path, slot, files[i]);
            unlink(path);
        }
    }
}

static void writeSlot(char slot, const char *name, const char *value)
{
    char path[128];
    slotPath(path, slot, name);
    assert(writeSmall(path, value, 0));
}

static int has(char slot, const char *name)
{
    char path[128];
    slotPath(path, slot, name);
    return exists(path);
}

static int markMatches(char slot, const char *expected)
{
    char path[128], actual[ATTEMPT_SIZE];
    slotPath(path, slot, MARK);
    return matches(actual, readSmall(path, actual, sizeof(actual)), expected);
}

static void recordId(char slot, char *out)
{
    char record[2 + ATTEMPT_SIZE];
    int n = readSmall(RAM3_LOADED, record, sizeof(record));
    assert(n > 2 && record[0] == slot && record[1] == ' ' && attemptValid(record + 2, n - 2));
    strcpy(out, record + 2);
}

static void keyOff(char slot)
{
    char id[ATTEMPT_SIZE];
    recordId(slot, id);
    writeSlot(slot, "keyoff", id);
}

static void prove(char slot)
{
    char id[ATTEMPT_SIZE], path[128];
    recordId(slot, id);
    assert(markMatches(slot, id));
    slotPath(path, slot, MARK);
    assert(unlink(path) == 0);
    slotPath(path, slot, "keyoff");
    unlink(path);
    slotPath(path, slot, "retry");
    unlink(path);
}

static void drive(char slot, int repeat)
{
    void *result = pluginAppInfo.create(&appMarker, "test", 0, 0);
    assert(result == (slot ? &appMarker : 0));
    if (repeat) {
        char before[ATTEMPT_SIZE], after[ATTEMPT_SIZE];
        recordId(slot, before);
        prove(slot);
        assert(pluginAppInfo.create(&appMarker, "test", 0, 0) == result);
        recordId(slot, after);
        assert(strcmp(before, after) == 0 && !has(slot, MARK));
    }
    assert(linked == slot && links == !!slot && unlinks == !!slot && opens == !!slot);
    assert(creates == !!slot + repeat);
}

static void boot(char slot, int repeat)
{
    pid_t pid = fork();
    assert(pid >= 0);
    if (!pid) {
        drive(slot, repeat);
        _exit(0);
    }
    int status;
    assert(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
}

static void cold(char slot)
{
    fresh();
    boot(slot, 0);
}
