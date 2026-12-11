/* SPDX-License-Identifier: GPL-3.0-only */

/* stability notice state and drawing */
/* Copyright (C) 2026 Valentin Radu */

#ifndef NBT_NOTICE_H
#define NBT_NOTICE_H

#include "core/contract/ram3_package.h"

#define NOTICE_FILE RAM3_NOTICE
#define NOTICE_FONT_FILE "nbt_notice.font"
enum { NOTICE_NONE, NOTICE_CHECKING, NOTICE_VALIDATED };
enum { NOTICE_TEXT = 0 };
enum { NOTICE_PAD_X = 32, NOTICE_PAD_Y = 14, NOTICE_GAP = 4, NOTICE_RADIUS = 16, NOTICE_BOTTOM = 20,
       NOTICE_W_MAX = 1240, NOTICE_ALPHA = 13, NOTICE_GLYPHS = 95, NOTICE_FONT_MAX = 1 << 20 };

static const unsigned char g_notice_rgb[3][3] = {{0, 0, 0}, {255, 64, 64}, {80, 224, 104}};

static const unsigned char g_notice_panel_rgb[3][3] = {{26, 29, 31}, {83, 86, 87}, {4, 8, 12}};

struct notice_glyph {
    int advance, left, width;
    unsigned offset;
};

static struct {
    int state;
    long end;
    long long read_at;
    int secs;
    int x, y, w, h;
    int drawn_state, drawn_secs, drawn_look;
    int vol_in;
    int on;
    const char* why;
    int font_h, box_h;
    struct notice_glyph glyph[NOTICE_GLYPHS];
    uint8_t* bits;
    uint8_t* ink;
    uint8_t* px;
    uint8_t* cover;
    uint8_t* inner;
    int panel_w;
} g_notice = {.drawn_state = -1};

#include "apps/decoder/notice_font.inc"
#include "apps/decoder/notice_text.inc"
#include "apps/decoder/notice_draw.inc"
#ifdef NOTICE_TO_FILE
#include "apps/decoder/notice_file.inc"
#endif
#endif
