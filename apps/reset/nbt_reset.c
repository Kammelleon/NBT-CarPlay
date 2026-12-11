/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu */

/* nbt_reset: reboots the head unit with UDS hardReset through its own diagnostic server, see README.md */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "apps/reset/hsfz.h"
#include "core/contract/ram3_package.h"
#include "core/contract/slot_record.h"
#include "platform/small-file/small-file.h"

static char g_refunded[SLOT_TEXT_SIZE + 1];

static int refundRunningSlot(void)
{
    const char *path = RAM3_SLOT "/" SLOT_STATE, *mark = RAM3_SLOT "/" SLOT_MARK;
    char text[SLOT_TEXT_SIZE + 1], id[SLOT_ID_SIZE];
    struct SlotRecord state;
    int running = slotRunningParse(text, readSmall(RAM3_SLOT_INFO, text, sizeof(text)));
    if (!running || exists(RAM3_SLOT "/" SLOT_INSTALLING)) return 0;
    /* an older loader's empty mark would veto the slot after this planned restart */
    if (readSmall(mark, text, sizeof(text)) == 0 && unlink(mark) == 0) syncName(RAM3_SLOT "/version");
    if (slotLoadedParse(text, readSmall(RAM3_LOADED, text, sizeof(text)), id) != running) return 0;
    if (!slotRecordParse(text, readSmall(path, text, sizeof(text)), &state)) return 0;
    strcpy(g_refunded, text);
    /* an older plugin's proof is a removed mark: committed here, nothing to refund */
    slotOlderProof(&state, exists(mark));
    if (state.strikes == 0 && !strcmp(state.id, id)) {
        int changed;
        slotRecordText(text, &state);
        changed = strcmp(text, g_refunded) != 0;
        g_refunded[0] = 0;
        return changed && !writeFile(path, text, 1) ? -1 : 0;
    }
    if (!slotRefund(&state, id)) { g_refunded[0] = 0; return 0; }
    slotRecordText(text, &state);
    if (!writeFile(path, text, 1)) { g_refunded[0] = 0; return -1; }
    puts("the running slot's attempt refunded");
    return 0;
}

/* a refused reset leaves the attempt running: its charge and its proof are its own again */
static void restoreRefund(void)
{
    if (g_refunded[0] && !writeFile(RAM3_SLOT "/" SLOT_STATE, g_refunded, 1))
        fprintf(stderr, "could not restore the running slot's record\n");
}

int main(int argc, char **argv)
{
    static const unsigned char req[2] = {0x11, 0x01};
    static unsigned char resp[1024];
    char err[96];
    int s, r, test = argc > 1 && strcmp(argv[1], "-n") == 0;

    s = hsfz_connect(HSFZ_HOST, HSFZ_PORT, 2000, err, sizeof(err));
    if (s < 0) {
        printf("diagnostic server %s:%d: %s\n", HSFZ_HOST, HSFZ_PORT, err);
        return 1;
    }
    printf("diagnostic server %s:%d: connected\n", HSFZ_HOST, HSFZ_PORT);
    fflush(stdout);
    if (test) { printf("no reset sent (-n)\n"); return 0; }
    if (refundRunningSlot() != 0) fprintf(stderr, "could not commit the running slot's refund\n");

    r = hsfz_request(s, req, sizeof(req), resp, sizeof(resp), 5000, stdout);
    if (r >= 2 && resp[0] == 0x51 && resp[1] == 0x01) { printf("reset accepted (51 01), rebooting\n"); return 0; }
    if (r >= 3 && resp[0] == 0x7F) {
        restoreRefund();
        printf("reset refused: 7F 11 %02X\n", resp[2]);
        return 2;
    }
    if (r > 0) { printf("unexpected answer, %d bytes\n", r); return 3; }
    printf("no answer: %s\n", hsfz_error(r));
    return 3;
}
