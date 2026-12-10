/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the screen stream: start, stop and the counters. */

/* Copyright (C) 2026 Valentin Radu */
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/screen/stream_state.h"

pthread_mutex_t screen_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_t g_thread;
int g_on, g_listen = -1, g_conn = -1;
volatile int g_closing;
volatile long long g_last_message;
int g_paused, g_wait_key;
int g_silent;   /* read timeouts of 1 s in a row (diagnostic) */
long long g_hidden_since, g_hidden_check, g_key_asked;
unsigned char g_key[32];
int g_fifo = -1;
FILE* g_dump;
unsigned char g_params[4096];   /* SPS and PPS in Annex B */
unsigned g_params_n, g_nal_len = 4;
unsigned long long g_frames;
volatile unsigned g_frames_run;   /* of all screen streams of this run (the summary line) */

long long g_fifo_retry;

long long screen_last_message(void)
{
    return g_last_message;
}

unsigned screen_frames(void)
{
    return g_frames_run;
}

int screen_open(const unsigned char key[32], unsigned short* port)
{
    screen_close();
    memcpy(g_key, key, 32);
    g_listen = net_tcp_listen(0, port);
    if (g_listen < 0) {
        say("screen: no port");
        return -1;
    }
    if (g_opt.dump && !g_dump) {
        g_dump = fopen(g_opt.dump, "wb");
        if (!g_dump)
            say("screen: %s: %s", g_opt.dump, strerror(errno));
    }
    signal(SIGPIPE, SIG_IGN);
    g_closing = 0;
    g_paused = g_wait_key = 0;
    g_silent = 0;
    g_hidden_since = g_hidden_check = 0;
    g_frames = 0;
    g_last_message = 0;
    g_params_n = 0;
    g_nal_len = 4;
    if (pthread_create(&g_thread, 0, screen_thread, 0)) {
        net_close(g_listen);
        g_listen = -1;
        return -1;
    }
    g_on = 1;
    return 0;
}

void screen_close(void)
{
    if (!g_on)
        return;
    g_closing = 1;
    {   /* diagnostic: the stream's thread can sit in a write into the FIFO that g_closing does not end */
        const long long began = ms_now();
        say("screen: closing: waiting for the stream's thread");
        pthread_join(g_thread, 0);
        say("screen: closing: the stream's thread ended after %lld ms", ms_now() - began);
    }
    g_on = 0;
    g_last_message = 0;   /* no screen stream: nothing to watch */
    net_close(g_listen);
    g_listen = -1;
    if (g_fifo >= 0) {   /* nbt_decoder sees the end of this stream and waits for the next writer */
        close(g_fifo);
        g_fifo = -1;
    }
    if (g_dump)
        fflush(g_dump);
}
