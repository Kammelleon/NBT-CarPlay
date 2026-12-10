/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the program's state and the functions the parts of main share. */

/* Copyright (C) 2026 Valentin Radu
 * (license and the section 7 permission for the head unit's libraries: NOTICE.md, "GPLv3 parts") */
#ifndef NBT_CARPLAY_PROGRAM_H
#define NBT_CARPLAY_PROGRAM_H

#include "plugins/carplay/carplay.h"

struct relay_state {
    int s;
    unsigned char pre[4096];   /* read past the text lines */
    unsigned pren;
};

extern volatile int g_relay_up;
extern struct usb g_usb;
int ncm_send(void* ctx, const unsigned char* block, unsigned n);
void* ncm_rx(void* arg);
void* ncm_notify(void* arg);
extern struct relay_state g_relay;
int wireless(struct iap2_carplay* cp);

#endif
