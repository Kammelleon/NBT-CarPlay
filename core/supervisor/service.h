/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* what main keeps for the whole run: its programs, the counts of the phone loop and the mode switches */
#ifndef NBT_SUPERVISOR_SERVICE_H
#define NBT_SUPERVISOR_SERVICE_H

#include "core/supervisor/child.h"

typedef struct {
    Child lease;   /* accessory_window: keeps the stock USB stack from claiming the phone */
    Child http;    /* fifo_http (or nbt_live_file in the old shadow mode) */
    Child decoder; // decode_runner (NmeCmdLine)
    Child frames;  /* old modes only: native_frames (PNG) or nbt_wal_present */
    Child capture; /* oneplus_native --capture-video: the Android Auto session */
    Child knob;    // nbt_knob: iDrive controller to input.fifo
    Child hwv;     /* nbt_hwvideo: shows the video window in front of iDrive */
    Child ndec;    /* decoder mode: nbt_decoder, started once and kept across sessions */
    Child carplay; /* CarPlay mode: nbt_carplay, one per iPhone session */
    int carplay_failures;
    int kept; /* nbt_decoder left running for the next service run */
    int sess_bus, sess_device; /* the accessory-mode device of the last Android Auto session */
    int reconnect; /* the session ended for a new DPI (RECONNECT_FILE): the phone again, not a failed attempt */
    int guard, bus, device, type, attempts, resets;
    long long absent_since, capture_began;
    int live, wal, gate, hw, res720, center, ana, right, dmode; /* mode switches */
    int dmode_sharp, dmode_want60; /* decoder mode display shape and frame rate */
    unsigned session;
    char bus_text[16], device_text[16], shadow[200], walargs[160], *wargv[16], ndecargs[160], *ndargv[24];
} Service;

#endif
