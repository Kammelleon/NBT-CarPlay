// SPDX-License-Identifier: GPL-3.0-only
// host checks for the loader's mark with older plugins, loaders and installers

static void markId(char slot, char *id)
{
    char path[128], text[SLOT_ID_SIZE + 2];
    slotPath(path, slot, SLOT_MARK);
    int n = readSmall(path, text, sizeof(text));
    assert(n > 1 && text[n - 1] == '\n' && slotIdParse(text, n - 1, id));
}

static void olderProof(char slot)
{
    char path[128];
    slotPath(path, slot, SLOT_MARK);
    assert(unlink(path) == 0);
}

static void failedBoot(const char *failing)
{
    fresh();
    pid_t pid = fork();
    assert(pid >= 0);
    if (!pid) {
        failOpen = failing;
        assert(pluginAppInfo.create(&appMarker, "test", 0, 0) == 0 && opens == 0 && creates == 0);
        _exit(0);
    }
    int status;
    assert(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
}

static void emptyMark(void)
{
    writeSlot('a', SLOT_MARK, "");
    writeSlot('a', SLOT_PROVEN, "");
    boot(0, 0);
    assert(!has('a', SLOT_STATE));
}

static void staleMark(void)
{
    writeSlot('a', SLOT_STATE, "1-2 0 1 0\n");
    writeSlot('a', SLOT_MARK, "123-456\n");
    writeSlot('a', SLOT_KEYOFF, "123-456\n");
    cold(0);
    checkSlotText('a', SLOT_STATE, "1-2 0 1 0\n");
    writeSlot('a', SLOT_STATE, "- 0 0 0\n");
    cold('a');
    checkState('a', 0, 1, 0);
}

static void attemptMark(void)
{
    char id[SLOT_ID_SIZE], marked[SLOT_ID_SIZE];
    boot('a', 0);
    markId('a', marked);
    assert(loadedId(id) == 'a' && slotIdEqual(id, marked));
    assert(slotIdEqual(checkState('a', 0, 1, 0).id, id));
}

static void interruptedForgiveness(void)
{
    boot('a', 0);
    keyOff('a');
    failedBoot(RT "slot-a/" SLOT_MARK ".tmp");
    checkState('a', 0, 0, 1);
    cold('a');
    checkState('a', 0, 1, 1);
}

static void olderPlugin(void)
{
    char id[SLOT_ID_SIZE];
    boot('a', 0);
    assert(loadedId(id) == 'a');
    olderProof('a');
    cold('a');
    assert(!slotIdEqual(checkState('a', 0, 1, 0).id, id) && has('a', SLOT_MARK));
}

static void lockedAtLoad(void)
{
    lockAtLink = 1;
    failedBoot(0);
    lockAtLink = 0;
    assert(!has('a', SLOT_STATE) && !exists(RAM3_LOADED));
    char text[48];
    assert(matches(text, readSmall(RAM3_SLOT_INFO, text, sizeof(text)), "running=none\nselected=a\n"));
}

static void olderSameBoot(void)
{
    char id[SLOT_ID_SIZE];
    boot('a', 0);
    assert(loadedId(id) == 'a');
    olderProof('a');
    readOnlySlots = 1;
    boot(0, 0);
    boot(0, 0);
    readOnlySlots = 0;
    cold('a');
    assert(!slotIdEqual(checkState('a', 0, 1, 0).id, id) && has('a', SLOT_MARK));
}
