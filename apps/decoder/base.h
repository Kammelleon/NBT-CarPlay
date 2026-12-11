/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */

/* the clock, the log and small files */
#ifndef DECODER_BASE_H
#define DECODER_BASE_H

#include <stddef.h>
#include <signal.h>
#include <stdint.h>

#define RT_DIR "/var/opt/hmi/data/rw/NbtAndroidAutoRT"

extern volatile sig_atomic_t g_quit;
long long decoder_now_us(void);
long long decoder_now_ms(void);
void decoder_say(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
long decoder_read_number(const char* path, long fallback);
void truncate_or_create_marker(const char* path);

#endif
