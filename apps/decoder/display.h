/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */

/* the three-picture mailbox and the display thread */
#ifndef DECODER_DISPLAY_H
#define DECODER_DISPLAY_H

#include <pthread.h>
#include <stdint.h>
#include <time.h>
#include <libavcodec/avcodec.h>

/* three NV12 pictures: one being written, the newest finished one, one being shown; with --hw the decoded surface
 * instead (the frame is held so FFmpeg does not decode into its surface while it may still be shown) */
struct picture {
    uint8_t* y;
    uint8_t* uv;
    AVFrame* hw;
    void* surface;
    unsigned long number;
};
struct picture_box {
    struct picture pic[3];
    int writing, newest, showing, fresh;
    int pause_req, paused, clear_have;
    volatile int have;
    pthread_mutex_t lock;
    pthread_cond_t posted;
    pthread_cond_t state;
};

extern struct picture_box g_box;
extern clockid_t g_wait_clock;
extern unsigned long g_fps_shown;
extern int g_fps_w, g_fps_h;
void display_pause(void);
void display_resume(void);
void display_stop(void);
void* display_thread(void* arg);
void post_picture(int w, int h);

#endif
