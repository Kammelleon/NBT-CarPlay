/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the screen stream: the thread that reads, decrypts and converts the frames. */

/* Copyright (C) 2026 Valentin Radu */
#include <fcntl.h>
#include <pthread.h>
#include <stdlib.h>
#include <unistd.h>
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/screen/annexb.h"
#include "plugins/carplay/airplay/crypto/crypto.h"
#include "core/contract/ram3_screen.h"
#include "plugins/carplay/screen/stream_state.h"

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

void* screen_thread(void* arg)
{
    unsigned char head[128];
    unsigned char *body = 0, *plain = 0, *out = 0;
    unsigned cap = 0;
    unsigned long long counter = 0, bytes = 0, last_frames = 0;
    long long last = ms_now(), first = 0, last_frame = ms_now(), asked = 0;
    int heartbeats = 0;
    struct net_addr peer;
    int c = -1;
    static const unsigned char aud[6] = {0, 0, 0, 1, 0x09, 0xf0};
    (void)arg;
    while (!g_closing && !g_stop) {
        c = net_accept(g_listen, &peer, 1000);
        if (c >= 0 || c == -1)
            break;
    }
    if (c < 0)
        return 0;
    pthread_mutex_lock(&screen_mutex);
    g_conn = c;
    pthread_mutex_unlock(&screen_mutex);
    say("screen: the iPhone connected");
    g_last_message = ms_now();
    while (!g_closing && !g_stop) {
        unsigned size, op;
        if (read_all(c, head, sizeof(head)))
            break;
        size = get32le(head);
        op = head[4];
        g_last_message = ms_now();
        if (size > 8 * 1024 * 1024) {
            say("screen: message of %u bytes: stopping", size);
            break;
        }
        if (size + 64 > cap) {
            cap = size + 65536;
            free(body);
            free(plain);
            free(out);
            body = (unsigned char*)malloc(cap);
            plain = (unsigned char*)malloc(cap);
            out = (unsigned char*)malloc(cap * 2);
            if (!body || !plain || !out)
                break;
        }
        if (size && read_all(c, body, size))
            break;
        screen_paused();
        if (g_wait_key && ms_now() - g_key_asked >= 1000) {
            g_key_asked = ms_now();
            airplay_key_frame();
        }
        if (op != 0 && !g_paused && ms_now() - last_frame >= 3000 && ms_now() - asked >= 3000) {
            asked = ms_now();   /* a still screen: a key frame keeps nbt_decoder's window */
            airplay_key_frame();
        }
        if (op == 1) {
            config(body, size);
            continue;
        }
        if (op != 0) {
            if (op != 2 || !heartbeats++)
                say("screen: message type %u (%u bytes) ignored%s", op, size, op == 2 ? " (comes every second)" : "");
            continue;
        }
        last_frame = ms_now();
        if (g_paused) {   /* not decrypted: only the nonce counter goes on */
            if (size >= 16)
                ++counter;
            continue;
        }
        {
            unsigned char nonce[12];
            const unsigned char* frame = body;
            unsigned fn = size, on;
            int key;
            if (size >= 16) {
                nonce_counter(nonce, counter++);
                if (aead_open(g_key, nonce, head, sizeof(head), body, size, plain)) {
                    say("screen: frame %llu not authentic: stopping", counter - 1);
                    break;
                }
                frame = plain;
                fn = size - 16;
            }
            on = annexb_convert(frame, fn, g_nal_len, out, cap * 2, &key);   /* out has cap * 2 bytes */
            if (g_wait_key && !key)
                continue;
            if (g_wait_key) {
                g_wait_key = 0;
                say("screen: key frame: decoding again");
            }
            if (key && g_params_n)
                fifo_write(g_params, g_params_n);
            if (on)
                fifo_write(out, on);
            fifo_write(aud, sizeof(aud));
            ++g_frames;
            ++g_frames_run;
            bytes += on;
            if (!first) {
                first = ms_now();
                say("screen: first frame (%u bytes, %s)", on, key ? "key frame" : "not a key frame");
                cp_phase(PH_VIDEO);
                cp_step(STEP_READY, "ready");
            }
        }
        if (ms_now() - last >= 10000) {
            say("screen: %llu frames (%.1f/s), %.1f Mbit/s", g_frames,
                (double)(g_frames - last_frames) * 1000.0 / (double)(ms_now() - last),
                (double)bytes * 8 / 1000.0 / (double)(ms_now() - last));
            last = ms_now();
            last_frames = g_frames;
            bytes = 0;
        }
        if (g_opt.stop_after == STOP_VIDEO && g_frames >= 60)
            cp_reached(STOP_VIDEO);
    }
    /* diagnostic: by whom (nothing tells the supervisor when the stream ends by itself while the sound goes on) */
    say("screen: stream ended after %llu frames (%s)", g_frames,
        g_closing ? "closed by us" : g_stop ? "the program is ending" : "by itself: read error, end of data or a bad message");
    g_last_message = 0;
    free(body);
    free(plain);
    free(out);
    pthread_mutex_lock(&screen_mutex);
    g_conn = -1;
    pthread_mutex_unlock(&screen_mutex);
    net_close(c);
    return 0;
}
