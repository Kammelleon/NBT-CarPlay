// SPDX-License-Identifier: GPL-3.0-only
// host fixtures for loading slots in separate iDrive processes

static int links, unlinks, opens, creates;
static char linked, lockAtLink;
static int appMarker;

static int pathmgr_symlink(const char *target, const char *path)
{
    assert(strcmp(path, RAM3_SLOT) == 0);
    assert(strcmp(target, RT "slot-a") == 0 || strcmp(target, RT "slot-b") == 0);
    linked = target[strlen(target) - 1];
    if (lockAtLink) assert(writeSmall(linked == 'a' ? RT "slot-a/installing" : RT "slot-b/installing", "", 0));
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
    const char *const files[] = {MAIN, SLOT_STATE, SLOT_MARK, SLOT_PROVEN, SLOT_KEYOFF, SLOT_INSTALLING,
                                 SLOT_STATE ".tmp", SLOT_MARK ".tmp"};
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

static char loadedId(char *id)
{
    char record[SLOT_LOADED_SIZE];
    return slotLoadedParse(record, readSmall(RAM3_LOADED, record, sizeof(record)), id);
}

static struct SlotRecord checkState(char slot, int proven, int strikes, int spent)
{
    char path[128];
    struct SlotRecord state;
    slotPath(path, slot, SLOT_STATE);
    assert(readState(path, &state));
    assert(state.proven == proven && state.strikes == strikes && state.spent == spent);
    return state;
}

static void keyOff(char slot)
{
    char id[SLOT_ID_SIZE], text[SLOT_ID_SIZE + 1];
    assert(loadedId(id) == slot);
    put(put(text, id), "\n");
    writeSlot(slot, SLOT_KEYOFF, text);
}

static void prove(char slot)
{
    struct SlotRecord state;
    char path[128], id[SLOT_ID_SIZE];
    assert(loadedId(id) == slot);
    slotPath(path, slot, SLOT_STATE);
    assert(readState(path, &state) && slotIdEqual(state.id, id));
    state.proven = 1;
    state.strikes = state.spent = 0;
    assert(writeState(path, &state));
    slotPath(path, slot, SLOT_MARK);
    assert(unlink(path) == 0);
    slotPath(path, slot, SLOT_KEYOFF);
    unlink(path);
}

static void drive(char slot, int repeat)
{
    void *result = pluginAppInfo.create(&appMarker, "test", 0, 0);
    assert(result == (slot ? &appMarker : 0));
    if (repeat) {
        char before[SLOT_ID_SIZE], after[SLOT_ID_SIZE];
        assert(loadedId(before) == slot);
        prove(slot);
        assert(pluginAppInfo.create(&appMarker, "test", 0, 0) == result);
        assert(loadedId(after) == slot && strcmp(before, after) == 0);
        checkState(slot, 1, 0, 0);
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
