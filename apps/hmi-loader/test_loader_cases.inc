// SPDX-License-Identifier: GPL-3.0-only
// slot safety scenarios across head-unit and iDrive starts

static void cold(char slot)
{
    fresh();
    boot(slot, 0);
}

static void checkSlotText(char slot, const char *name, const char *expected)
{
    char path[128], actual[64];
    slotPath(path, slot, name);
    assert(matches(actual, readSmall(path, actual, sizeof(actual)), expected));
}

static void clean(void)
{
    writeSlot('a', SLOT_KEYOFF, "old\n");
    boot('a', 0);
    char id[SLOT_ID_SIZE];
    struct SlotRecord state = checkState('a', 0, 1, 0);
    assert(loadedId(id) == 'a' && slotIdEqual(state.id, id) && !has('a', SLOT_KEYOFF));
}

static void proven(void)
{
    const char *state = "1-2 1 0 0\n", *mark = "1-2\n";
    char before[SLOT_ID_SIZE] = "1-2", id[SLOT_ID_SIZE];
    writeSlot('a', SLOT_STATE, state);
    writeSlot('a', SLOT_MARK, mark);
    writeSlot('a', SLOT_KEYOFF, mark);
    readOnlySlots = 1;
    for (int i = 0; i < 8; ++i) {
        cold('a');
        assert(loadedId(id) == 'a' && !slotIdEqual(id, before));
        strcpy(before, id);
        for (int j = 0; j < 4; ++j) boot(0, 0);
        checkSlotText('a', SLOT_STATE, state);
        checkSlotText('a', SLOT_MARK, mark);
        checkSlotText('a', SLOT_KEYOFF, mark);
    }
}

static void provenFile(void)
{
    writeSlot('a', SLOT_PROVEN, "");
    readOnlySlots = 1;
    for (int i = 0; i < 4; ++i) {
        cold('a');
        boot(0, 0);
        assert(!has('a', SLOT_STATE) && !has('a', SLOT_MARK) && !has('a', SLOT_KEYOFF));
    }
}

static void fallback(void)
{
    boot('a', 0);
    cold(0);
    writeSlot('b', MAIN, "");
    cold('b');
}

static void bothCrash(void)
{
    writeSlot('b', MAIN, "");
    boot('a', 0);
    cold('b');
    cold(0);
    cold(0);
}

static void startRetry(void)
{
    boot('a', 0);
    keyOff('a');
    cold('a');
    checkState('a', 0, 1, 1);
    assert(!has('a', SLOT_KEYOFF));
}

static void repeatedKeyOff(void)
{
    startRetry();
    keyOff('a');
    cold(0);
    checkState('a', 0, 1, 1);
}

static void provenRetry(void)
{
    startRetry();
    keyOff('a');
    prove('a');
    checkState('a', 1, 0, 0);
    assert(!has('a', SLOT_KEYOFF));
    readOnlySlots = 1;
    boot(0, 0);
    cold('a');
    checkState('a', 1, 0, 0);
    assert(!has('a', SLOT_MARK));
}

static void sameBoot(void)
{
    char infoText[48], mark[SLOT_ID_SIZE + 1];
    boot('a', 0);
    struct SlotRecord before = checkState('a', 0, 1, 0);
    keyOff('a');
    boot(0, 0);
    struct SlotRecord after = checkState('a', 0, 1, 0);
    assert(slotIdEqual(before.id, after.id) && !has('a', SLOT_KEYOFF));
    boot(0, 0);
    checkState('a', 0, 1, 0);
    put(put(mark, before.id), "\n");
    checkSlotText('a', SLOT_MARK, mark);
    assert(matches(infoText, readSmall(RAM3_SLOT_INFO, infoText, sizeof(infoText)), "running=none\nselected=a\n"));
    cold(0);
}

static void repeatCreate(void) { boot('a', 1); }

static void installing(void)
{
    writeSlot('a', SLOT_INSTALLING, "");
    writeSlot('a', SLOT_PROVEN, "");
    writeSlot('b', MAIN, "");
    boot('b', 0);
    assert(has('a', SLOT_INSTALLING) && !has('a', SLOT_STATE));
}

static void corrupt(void)
{
    const char *const records[] = {"", "x-y 1 0 0\n", "1-2 2 0 0\n", "1-2 1 3 0\n", "1-2 1 0 2\n",
                                   "1-2 1 0 0", "1-2 1 0 0\nmore\n"};
    char actual[64];
    writeSlot('a', SLOT_PROVEN, "");
    for (size_t i = 0; i < sizeof(records) / sizeof(records[0]); ++i) {
        writeSlot('a', SLOT_STATE, records[i]);
        cold(0);
        assert(matches(actual, readSmall(RT "slot-a/" SLOT_STATE, actual, sizeof(actual)), records[i]));
    }
}
