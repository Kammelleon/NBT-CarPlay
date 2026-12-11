/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */

/* the stream from the FIFO through FFmpeg to the display thread */
#ifndef DECODER_DECODE_H
#define DECODER_DECODE_H

#include <stddef.h>
#include <stdint.h>
#include <libavcodec/avcodec.h>

enum { INPUT_SIZE = 1 << 20, AU_SIZE = 1 << 20 };

void decoder_reset(void);
void boot_picture(void);
void decode_access_unit(uint8_t* data, size_t size);
void picture_out(const AVFrame* f);
/* FIFO bytes: read_session (read_loop.inc) fills and compacts them, feed_scan only reads them */
extern uint8_t g_input[INPUT_SIZE];
void feed_reset(void);
void feed_boot_picture(void);
long feed_scan(size_t fill, size_t scan, long start);
void feed_end(size_t fill, long start);

#endif
