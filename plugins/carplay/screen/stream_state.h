/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the screen stream's state and the functions its parts share. */

/* Copyright (C) 2026 Valentin Radu */
#ifndef NBT_CARPLAY_SCREEN_STREAM_STATE_H
#define NBT_CARPLAY_SCREEN_STREAM_STATE_H

#include <pthread.h>
#include <stdio.h>
#include "plugins/carplay/carplay.h"

extern pthread_mutex_t screen_mutex;
extern int g_on, g_listen, g_conn;
extern volatile int g_closing;
extern volatile long long g_last_message;
extern int g_paused, g_wait_key;
extern int g_silent;
extern long long g_hidden_since, g_hidden_check, g_key_asked;
extern unsigned char g_key[32];
extern int g_fifo;
extern FILE* g_dump;
extern unsigned char g_params[4096];
extern unsigned g_params_n, g_nal_len;
extern unsigned long long g_frames;
extern volatile unsigned g_frames_run;
extern long long g_fifo_retry;
int fifo_write(const unsigned char* b, unsigned n);
int screen_paused(void);
void config(const unsigned char* b, unsigned n);
void* screen_thread(void* arg);

#endif
