/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the screen stream: the thread that reads, decrypts and converts the frames. */

/* Copyright (C) 2026 Valentin Radu */
#include <fcntl.h>
#include <pthread.h>
#include <stdlib.h>
#include <unistd.h>
#include "plugins/carplay/carplay.h"
#include "core/contract/ram3_screen.h"
#include "plugins/carplay/screen/stream_state.h"
#include "plugins/carplay/screen/stream_frame.h"

static int read_all(int s, unsigned char* b, unsigned n)
{
    while (n) {
        const int r = net_recv(s, b, (int)n, 1000);
        if (r == -2) {
            if (g_closing || g_stop)
                return -1;
            if (++g_silent == 3)
                say("screen: nothing from the iPhone for 3 s (frames %s, the page is %s)",
                    g_paused ? "not decoded" : "decoded",
                    access(RAM3_HIDDEN, F_OK) == 0 ? "hidden" : "on screen");
            continue;
        }
        if (r <= 0)
            return -1;
        if (g_silent >= 3)
            say("screen: the iPhone sends again after about %d s of nothing", g_silent);
        g_silent = 0;
        b += r;
        n -= (unsigned)r;
    }
    return 0;
}

static int wait_for_phone(void)
{
    struct net_addr peer;
    int c = -1;
    while (!g_closing && !g_stop) {
        c = net_accept(g_listen, &peer, 1000);
        if (c >= 0 || c == -1)
            break;
    }
    return c;
}

static void set_conn(int c)
{
    pthread_mutex_lock(&screen_mutex);
    g_conn = c;
    pthread_mutex_unlock(&screen_mutex);
}

static int grow_buffers(struct frame_buffers* fb, unsigned size)
{
    if (size + 64 > fb->cap) {
        fb->cap = size + 65536;
        free(fb->body);
        free(fb->plain);
        free(fb->out);
        fb->body = (unsigned char*)malloc(fb->cap);
        fb->plain = (unsigned char*)malloc(fb->cap);
        fb->out = (unsigned char*)malloc(fb->cap * 2);
        if (!fb->body || !fb->plain || !fb->out)
            return -1;
    }
    return 0;
}

static void ask_key_frames(struct stream_stats* st, unsigned op)
{
    if (g_wait_key && ms_now() - g_key_asked >= 1000) {
        g_key_asked = ms_now();
        airplay_key_frame();
    }
    if (op != 0 && !g_paused && ms_now() - st->last_frame >= 3000 && ms_now() - st->asked >= 3000) {
        st->asked = ms_now();   /* a still screen: a key frame keeps nbt_decoder's window */
        airplay_key_frame();
    }
}

static void other_message(unsigned op, const unsigned char* body, unsigned size, int* heartbeats)
{
    if (op == 1)
        config(body, size);
    else if (op != 2 || !(*heartbeats)++)
        say("screen: message type %u (%u bytes) ignored%s", op, size, op == 2 ? " (comes every second)" : "");
}

/* -1: the stream ends */
static int read_message(int c, unsigned char* head, unsigned head_n, struct frame_buffers* fb, unsigned* size,
                        unsigned* op)
{
    if (read_all(c, head, head_n))
        return -1;
    *size = get32le(head);
    *op = head[4];
    g_last_message = ms_now();
    if (*size > 8 * 1024 * 1024) {
        say("screen: message of %u bytes: stopping", *size);
        return -1;
    }
    if (grow_buffers(fb, *size))
        return -1;
    if (*size && read_all(c, fb->body, *size))
        return -1;
    return 0;
}

static void stream_frames(int c, struct frame_buffers* fb, struct stream_stats* st)
{
    unsigned char head[128];
    while (!g_closing && !g_stop) {
        unsigned size, op;
        enum frame_step step;
        if (read_message(c, head, sizeof(head), fb, &size, &op))
            break;
        screen_paused();
        ask_key_frames(st, op);
        if (op != 0) {
            other_message(op, fb->body, size, &st->heartbeats);
            continue;
        }
        st->last_frame = ms_now();
        if (g_paused) {   /* not decrypted: only the nonce counter goes on */
            if (size >= 16)
                ++st->counter;
            continue;
        }
        step = stream_frame(head, sizeof(head), size, fb, st);
        if (step == FRAME_STOP)
            break;
        if (step == FRAME_SKIP)
            continue;
        stream_rate(st);
        if (g_opt.stop_after == STOP_VIDEO && g_frames >= 60)
            cp_reached(STOP_VIDEO);
    }
}

void* screen_thread(void* arg)
{
    struct frame_buffers fb = {0, 0, 0, 0};
    struct stream_stats st = {0, 0, 0, 0, 0, 0, 0, 0};
    int c;
    (void)arg;
    st.last = ms_now();
    st.last_frame = ms_now();
    c = wait_for_phone();
    if (c < 0)
        return 0;
    set_conn(c);
    say("screen: the iPhone connected");
    g_last_message = ms_now();
    stream_frames(c, &fb, &st);
    /* diagnostic: by whom (nothing tells the supervisor when the stream ends by itself while the sound goes on) */
    say("screen: stream ended after %llu frames (%s)", g_frames,
        g_closing ? "closed by us" : g_stop ? "the program is ending" : "by itself: read error, end of data or a bad message");
    g_last_message = 0;
    free(fb.body);
    free(fb.plain);
    free(fb.out);
    set_conn(-1);
    net_close(c);
    return 0;
}
