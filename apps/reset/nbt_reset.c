/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu */

/* nbt_reset: reboots the head unit with UDS hardReset through its own diagnostic server, see README.md */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "apps/reset/hsfz.h"
#include "core/contract/ram3_package.h"

/* a slot is running only when the loader says so; after an iDrive restart the link still names the failed slot */
static int slotRunning(void)
{
    char line[32] = "";
    FILE *f = fopen(RAM3_SLOT_INFO, "r");
    if (!f) return 0;
    if (!fgets(line, sizeof(line), f)) line[0] = 0;
    fclose(f);
    return strncmp(line, "running=a", 9) == 0 || strncmp(line, "running=b", 9) == 0;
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
    if (slotRunning() && unlink(RAM3_SLOT "/unproven") == 0) printf("the running slot's mark removed\n");

    r = hsfz_request(s, req, sizeof(req), resp, sizeof(resp), 5000, stdout);
    if (r >= 2 && resp[0] == 0x51 && resp[1] == 0x01) { printf("reset accepted (51 01), rebooting\n"); return 0; }
    if (r >= 3 && resp[0] == 0x7F) { printf("reset refused: 7F 11 %02X\n", resp[2]); return 2; }
    if (r > 0) { printf("unexpected answer, %d bytes\n", r); return 3; }
    printf("no answer: %s\n", hsfz_error(r));
    return 3;
}
