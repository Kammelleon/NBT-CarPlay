/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: names the microphone files of CarPlay share */

/* Copyright (C) 2026 Valentin Radu */
#ifndef PLUGINS_CARPLAY_AUDIO_CAPTURE_H
#define PLUGINS_CARPLAY_AUDIO_CAPTURE_H

#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/calls/a2i/a2i.h"
#include "plugins/carplay/calls/callshm/callshm.h"
#include "plugins/carplay/airplay/crypto/crypto.h"
#include "plugins/carplay/calls/calls.h"
#include "core/contract/ram3_audio.h"

#define MIC_FLAG RAM3_MIC
extern volatile int mic_closing;
extern struct net_addr mic_to;
extern unsigned char mic_key[32];
extern int mic_rate, mic_channels, mic_frames, mic_codec;
extern int mic_payload_type;
extern int mic_call;
extern volatile int mic_capturing;
#define SIRI_MIC_WANT RAM3_CP_SIRI_MIC_WANT   /* to nbt_knob: Siri's microphone is open */
#define SIRI_MIC_OK RAM3_CP_SIRI_MIC_OK       /* from nbt_knob: the scenario runs */
#define SIRI_MIC_ENDPOINT "/output_mono_MIC_Prepro"      /* natp's noise-reduced microphone, 44.1 kHz mono */
/* the packet maker: samples in (any rate, channels 0 and 1 averaged), RTP packets out */
struct mic {
    int s, gain;
    unsigned per_packet, n, pos, seq, ts;
    int prev;
    short* pkt;
    unsigned char* wire;
    unsigned char opus[1500];
    struct encoder* enc;
    unsigned long long counter, sent;
};
void mic_samples(struct mic* m, const short* sm, size_t count, unsigned ch, unsigned rate);
void* mic_thread(void* arg);

#endif
