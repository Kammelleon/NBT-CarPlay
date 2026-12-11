// SPDX-License-Identifier: GPL-3.0-only
// host checks for loader failures, refunds and proven fallbacks

static void refund(void)
{
    char path[128], id[SLOT_ID_SIZE];
    cold('a');
    assert(loadedId(id) == 'a');
    struct SlotRecord state = checkState('a', 0, 1, 0);
    assert(!slotRefund(&state, "1-0"));
    state.proven = 1;
    assert(!slotRefund(&state, id));
    state.proven = 0;
    assert(slotRefund(&state, id));
    assert(!slotRefund(&state, id));
    slotPath(path, 'a', SLOT_STATE);
    assert(writeState(path, &state));
    checkState('a', 0, 0, 0);
    keyOff('a');
    cold('a');
    checkState('a', 0, 1, 0);
    cold(0);
}

static void unreadable(void)
{
    writeSlot('a', SLOT_STATE, "- 1 0 0\n");
    failOpen = RT "slot-a/" SLOT_STATE;
    cold(0);
    failOpen = 0;
    checkState('a', 1, 0, 0);
}

static void unwritable(void)
{
    failOpen = RT "slot-a/" SLOT_STATE ".tmp";
    assert(pluginAppInfo.create(&appMarker, "test", 0, 0) == 0);
    assert(links == 1 && unlinks == 1 && opens == 0 && creates == 0);
    assert(!has('a', SLOT_STATE) && !exists(RAM3_LOADED));
    char text[48];
    assert(matches(text, readSmall(RAM3_SLOT_INFO, text, sizeof(text)), "running=none\nselected=a\n"));
}

static void usbDisabled(void)
{
    assert(writeSmall(USB0_DISABLE, "", 0));
    boot(0, 0);
    assert(!exists(RAM3_LOADED) && !has('a', SLOT_STATE));
}

static void oldTwoStrike(void)
{
    writeSlot('a', SLOT_STATE, "1-2 1 2 0\n");
    writeSlot('a', SLOT_MARK, "1-2\n");
    readOnlySlots = 1;
    cold('a');
    boot(0, 0);
    checkSlotText('a', SLOT_STATE, "1-2 1 2 0\n");
    checkSlotText('a', SLOT_MARK, "1-2\n");
}

static void provenFallback(void)
{
    char text[48];
    writeSlot('a', SLOT_STATE, "1-2 0 1 0\n");
    writeSlot('a', SLOT_MARK, "1-2\n");
    writeSlot('b', MAIN, "");
    writeSlot('b', SLOT_PROVEN, "");
    readOnlySlots = 1;
    cold('b');
    assert(matches(text, readSmall(RAM3_SLOT_INFO, text, sizeof(text)), "running=b\nselected=a\n"));
    assert(!has('b', SLOT_STATE));
}

static void markerOverridesStrike(void)
{
    writeSlot('a', SLOT_PROVEN, "");
    writeSlot('a', SLOT_STATE, "1-2 0 1 0\n");
    writeSlot('a', SLOT_MARK, "1-2\n");
    readOnlySlots = 1;
    cold('a');
    boot(0, 0);
    checkSlotText('a', SLOT_STATE, "1-2 0 1 0\n");
    checkSlotText('a', SLOT_MARK, "1-2\n");
}
