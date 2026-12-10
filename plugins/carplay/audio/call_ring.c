/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the call audio ring in shared memory and the WAV dump */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/audio/engine.h"

void wav_header(FILE* f, int rate, int channels, unsigned bytes)
{
    unsigned char h[44];
    memcpy(h, "RIFF", 4);
    put32le(h + 4, 36 + bytes);
    memcpy(h + 8, "WAVEfmt ", 8);
    put32le(h + 16, 16);
    put16le(h + 20, 1);
    put16le(h + 22, (unsigned)channels);
    put32le(h + 24, (unsigned)rate);
    put32le(h + 28, (unsigned)(rate * channels * 2));
    put16le(h + 32, (unsigned)channels * 2);
    put16le(h + 34, 16);
    memcpy(h + 36, "data", 4);
    put32le(h + 40, bytes);
    fseek(f, 0, SEEK_SET);
    fwrite(h, 1, 44, f);
    fseek(f, 0, SEEK_END);
}

/* the call's sound for natp (calls/callshm/callshm.h): opened at the start, kept while nbt_carplay runs */
struct callshm* g_cs;

void callshm_open(void)
{
    int fd;
    if (g_cs)
        return;
    fd = shm_open(CALLSHM_NAME, O_RDWR | O_CREAT, 0666);
    if (fd < 0) {
        say("audio: shared memory %s not opened", CALLSHM_NAME);
        return;
    }
    if (ftruncate(fd, sizeof(struct callshm)) == 0) {
        void* m = mmap(0, sizeof(struct callshm), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (m != MAP_FAILED) {
            g_cs = (struct callshm*)m;
            g_cs->active = 0;
            g_cs->rate = CALLSHM_RATE;
            g_cs->frames = CALLSHM_FRAMES;
            g_cs->version = 1;
            g_cs->magic = CALLSHM_MAGIC;
        }
    }
    close(fd);
    if (!g_cs)
        say("audio: shared memory %s not mapped", CALLSHM_NAME);
}

void callshm_put(int v)
{
    const uint32_t w = g_cs->wpos;
    g_cs->ring[w & (CALLSHM_FRAMES - 1)] = (int16_t)v;
    __asm__ __volatile__("" ::: "memory");   /* the sample before the position (x86 keeps the store order) */
    g_cs->wpos = w + 1;
}
