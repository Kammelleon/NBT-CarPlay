/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the log's and the phases' shared state. */

/* Copyright (C) 2026 Valentin Radu */
#ifndef NBT_CARPLAY_UTIL_LOG_STATE_H
#define NBT_CARPLAY_UTIL_LOG_STATE_H

#include <pthread.h>
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/util/util.h"

extern pthread_mutex_t g_log;
extern unsigned long long g_say_counted;
void say_last(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

#endif
