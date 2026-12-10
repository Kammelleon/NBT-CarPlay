/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */

/* the info box (trip computer) */
#ifndef DECODER_PANEL_H
#define DECODER_PANEL_H

#include <stddef.h>
#include <stdint.h>
#include "apps/decoder/nbt_panel_font.h"
#include "core/contract/ram3_car.h"
#include "core/contract/ram3_screen.h"

/* the info box is a subpicture of libnmsdk, blended by our own stream's video mixer (see README.md, Info overlay) */
#define PANEL_OFF_FILE RAM3_PANEL_OFF

/* geometry of the info box (see README.md, Info overlay) */
enum { PANEL_PAD_X = 12, PANEL_PAD_Y = 8 };
enum { PANEL_LINE = PANEL_FONT_HEIGHT + 4 };   /* line pitch: 31 px at 22 px */
enum { PANEL_X = 875, PANEL_Y = 96, PANEL_W = 384, PANEL_H = 2 * 8 + 4 * PANEL_LINE + PANEL_FONT_HEIGHT, PANEL_BG = 24,
       PANEL_FG = 235, PANEL_RADIUS = 16 };
/* the small box: decoder.panelsize, two pages of a title and four lines (see README.md, Info overlay) */
#define PANEL_PAGE2_FILE RAM3_PANEL_PAGE2
enum { PANEL_PAGED_W = 256, PANEL_PAGED_H = PANEL_H, PANEL_H_MAX = PANEL_H };

struct panel_state {
    int ok, have;
    volatile int shown;
    int w, h, paged, pages, page;          /* size (PANEL_W x PANEL_H, or small), pages 1 or 2, page 1 or 2 */
    uint8_t draw[PANEL_W * PANEL_H_MAX];   /* coverage over PANEL_BG, rows of w */
    long long text_at;
};

/* our own icons (tools/build/gen_panel_font.py), characters 1..12 in the strings */
#define I_CLOCK "\x01"
#define I_STOPWATCH "\x02"
#define I_ROAD "\x03"
#define I_PUMP "\x04"
#define I_GAUGE "\x05"
#define I_RANGE "\x06"
#define I_CAN "\x07"
#define I_DROP "\x08"
#define I_THERMO "\x09"
#define I_COOLANT "\x0a"
#define I_OIL "\x0b"
#define I_BATTERY "\x0c"

extern struct panel_state g_panel;
int panel_read(const char* path, char* buf, size_t size);
int kombi_value(const char* text, const char* key, int* out);
int cds_value(const char* text, const char* name, const char* key, double* out);
void panel_files_at_start(void);

#endif
