/* SPDX-License-Identifier: GPL-3.0-only
 * send overlay bitmaps from the guest GL bridge */

/* Copyright (C) 2026 Valentin Radu */
#include "nbt_guest.h"

#include "core/contract/ram3_screen.h"

NBT_IMPORT int open(const char *path, int oflag, ...);

#define OVL_PATH RAM3_OVERLAY
#define OVL_MAGIC 0x4f54424eu
#define OVL_OP 200u
#define OVL_MAX_W 1280u
#define OVL_MAX_H 480u
#define OVL_POLL_US 15000u

static volatile int g_ovl_started;

static int read_full(int fd, void *dst, uint32_t n)
{
    uint8_t *p = (uint8_t *)dst;
    while (n) {
        int r = read(fd, p, n);
        if (r <= 0) return -1;
        p += r;
        n -= (uint32_t)r;
    }
    return 0;
}

static void send_overlay(uint32_t seq, uint32_t visible, int32_t x, int32_t y, uint32_t w, uint32_t h,
                         const uint8_t *px)
{
    nbt_thread *t = nbt_self();
    uint32_t n = w * h * 4u;
    nbt_rec_begin(t, OVL_OP, 24u + n);
    nbt_rec_u32(t, seq);
    nbt_rec_u32(t, visible);
    nbt_rec_i32(t, x);
    nbt_rec_i32(t, y);
    nbt_rec_u32(t, w);
    nbt_rec_u32(t, h);
    if (n) nbt_rec_bytes(t, px, n);
    nbt_rec_send(t);
    nbt_flush_if_ready();
}

static void *overlay_main(void *arg)
{
    (void)arg;
    uint8_t *px = 0;
    uint32_t cap = 0, last_seq = 0, sent = 0;
    int shown = 0;
    for (;;) {
        usleep(OVL_POLL_US);
        int fd = open(OVL_PATH, 0);
        if (fd < 0) {
            if (shown) {
                send_overlay(last_seq + 1u, 0, 0, 0, 0, 0, 0);
                shown = 0;
                NBT_LOG("NBT_OVERLAY hidden (no file)\n");
            }
            continue;
        }
        uint32_t h[8];
        if (read_full(fd, h, sizeof h) != 0 || h[0] != OVL_MAGIC || (shown && h[1] == last_seq) ||
            h[5] > OVL_MAX_W || h[6] > OVL_MAX_H) {
            close(fd);
            continue;
        }
        uint32_t n = h[5] * h[6] * 4u;
        if (n > cap) {
            uint8_t *nb = (uint8_t *)realloc(px, n);
            if (!nb) { close(fd); continue; }
            px = nb;
            cap = n;
        }
        int ok = n == 0 || read_full(fd, px, n) == 0;
        close(fd);
        if (!ok) continue;
        send_overlay(h[1], h[2], (int32_t)h[3], (int32_t)h[4], h[5], h[6], px);
        last_seq = h[1];
        shown = 1;
        if (++sent <= 3 || (sent & (sent - 1)) == 0)
            NBT_LOG("NBT_OVERLAY sent seq=%u visible=%u %ux%u at %d,%d (%u pictures)\n", h[1], h[2], h[5], h[6],
                    (int)h[3], (int)h[4], sent);
    }
    return 0;
}

void nbt_overlay_start(void)
{
    if (g_ovl_started || !__sync_bool_compare_and_swap(&g_ovl_started, 0, 1)) return;
    qnx_pthread_t thread;
    if (pthread_create(&thread, 0, overlay_main, 0) != 0) {
        NBT_LOG("NBT_OVERLAY thread failed\n");
        return;
    }
    NBT_LOG("NBT_OVERLAY thread started, watching %s\n", OVL_PATH);
}
