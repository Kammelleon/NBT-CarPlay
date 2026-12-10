/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: condition variables that wait on CLOCK_MONOTONIC. */

/* Copyright (C) 2026 Valentin Radu */
#ifndef NBT_CARPLAY_CP_CLOCK_H
#define NBT_CARPLAY_CP_CLOCK_H

#include <pthread.h>
#include <time.h>

void cond_init_mono(pthread_cond_t* c);                /* in place of pthread_cond_init(c, 0) (util/util.c) */
void deadline_mono(struct timespec* t, unsigned ms);   /* now + ms on CLOCK_MONOTONIC, for pthread_cond_timedwait */

#endif
