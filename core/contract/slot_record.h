// SPDX-License-Identifier: GPL-3.0-only
// the persistent slot record and the RAM record of the current attempt
#ifndef CORE_CONTRACT_SLOT_RECORD_H
#define CORE_CONTRACT_SLOT_RECORD_H

#define SLOT_STATE "state"
#define SLOT_MARK "unproven"
#define SLOT_PROVEN "proven"
#define SLOT_KEYOFF "keyoff"
#define SLOT_RETRY "retry"
#define SLOT_INSTALLING "installing"

#define SLOT_ID_SIZE 48
#define SLOT_TEXT_SIZE (SLOT_ID_SIZE + 7)
#define SLOT_LOADED_SIZE (SLOT_ID_SIZE + 4)

struct SlotRecord {
    char id[SLOT_ID_SIZE];
    int proven, strikes, spent;
};

static inline int slotIdPart(const char *text, int end, int pos)
{
    int start = pos;
    while (pos < end && text[pos] >= '0' && text[pos] <= '9') ++pos;
    return pos > start ? pos : -1;
}

static inline int slotIdParse(const char *text, int size, char *id)
{
    int i, dash;
    if (size < 3 || size >= SLOT_ID_SIZE) return 0;
    dash = slotIdPart(text, size, 0);
    if (dash < 0 || dash == size || text[dash] != '-' || slotIdPart(text, size, dash + 1) != size) return 0;
    for (i = 0; i < size; ++i) id[i] = text[i];
    id[size] = 0;
    return 1;
}

static inline int slotIdEqual(const char *a, const char *b)
{
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

static inline int slotLoadedParse(const char *text, int size, char *id)
{
    if (size < 6 || (text[0] != 'a' && text[0] != 'b') || text[1] != ' ' || text[size - 1] != '\n') return 0;
    return slotIdParse(text + 2, size - 3, id) ? text[0] : 0;
}

static inline int slotRunningParse(const char *text, int size)
{
    const char prefix[] = "running=";
    int i;
    if (size < 10 || text[9] != '\n' || (text[8] != 'a' && text[8] != 'b')) return 0;
    for (i = 0; i < 8; ++i)
        if (text[i] != prefix[i]) return 0;
    return text[8];
}

static inline int slotRecordParse(const char *text, int size, struct SlotRecord *state)
{
    int end = size - 7;
    if (size < 8 || text[end] != ' ' || text[end + 2] != ' ' || text[end + 4] != ' ' || text[end + 6] != '\n')
        return 0;
    if (text[end + 1] < '0' || text[end + 1] > '1' ||
        text[end + 3] < '0' || text[end + 3] > '2' || text[end + 5] < '0' || text[end + 5] > '1') return 0;
    if (end == 1 && text[0] == '-') {
        state->id[0] = '-';
        state->id[1] = 0;
    } else if (!slotIdParse(text, end, state->id)) {
        return 0;
    }
    state->proven = text[end + 1] - '0';
    state->strikes = text[end + 3] - '0';
    state->spent = text[end + 5] - '0';
    return 1;
}

static inline void slotRecordText(char *text, const struct SlotRecord *state)
{
    char *p = text;
    const char *id = state->id;
    while (*id) *p++ = *id++;
    *p++ = ' ';
    *p++ = '0' + state->proven;
    *p++ = ' ';
    *p++ = '0' + state->strikes;
    *p++ = ' ';
    *p++ = '0' + state->spent;
    *p++ = '\n';
    *p = 0;
}

static inline int slotRefund(struct SlotRecord *state, const char *id)
{
    if (state->proven || !state->strikes || !slotIdEqual(state->id, id)) return 0;
    --state->strikes;
    state->id[0] = '-';
    state->id[1] = 0;
    return 1;
}

static inline void slotForgiveKeyoff(struct SlotRecord *state, const char *text, int size)
{
    char id[SLOT_ID_SIZE];
    if (state->strikes && !state->spent && size > 1 && text[size - 1] == '\n' &&
        slotIdParse(text, size - 1, id) && slotIdEqual(state->id, id)) {
        --state->strikes;
        state->spent = 1;
    }
}

/* A plugin older than the record removes the loader's mark after two minutes and writes no proof: that clears the
 * charge, but only a proof in the record or a proven file makes the slot trusted. */
static inline void slotOlderProof(struct SlotRecord *state, int marked)
{
    if (state->strikes && state->id[0] != '-' && !marked && !state->proven) state->strikes = state->spent = 0;
}

static inline int slotHasRoom(const struct SlotRecord *state)
{
    return state->proven || state->strikes < 1;
}

#endif
