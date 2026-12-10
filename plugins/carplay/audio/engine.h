/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: names the audio files of CarPlay share */

/* Copyright (C) 2026 Valentin Radu */
#ifndef PLUGINS_CARPLAY_AUDIO_ENGINE_H
#define PLUGINS_CARPLAY_AUDIO_ENGINE_H

#include <dlfcn.h>
#include <fcntl.h>
#include <math.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/calls/a2i/a2i.h"
#include "plugins/carplay/airplay/bplist/bplist.h"
#include "plugins/carplay/calls/callplan/callplan.h"
#include "plugins/carplay/calls/callshm/callshm.h"
#include "plugins/carplay/airplay/crypto/crypto.h"
#include "plugins/carplay/calls/calls.h"
#include "core/contract/ram3_audio.h"
#include "core/contract/ram3_package.h"

extern int g_rate;
#define RATE g_rate
#define STEREO_RATE 48000   /* input_stereo_1 / input_stereo_3 */
#define SOURCE_FILE RAM3_SOURCE
#define PROMPT_REQUEST RAM3_PROMPT
#define PROMPT_READY RAM3_PROMPT_READY
#define PROMPT_MUTE_FILE "/var/opt/hmi/data/rw/NbtAndroidAutoRT/prompts-mute"
struct queue {
    const char* name;
    short* buf;
    unsigned cap, rd, count, reserve, start_reserve, max_q, cut_to;
    int waiting;
    unsigned long long in, out, dry, dropped;
    long long last_in;
};
enum { Q_MEDIA, Q_PROMPT, Q_N };
extern struct queue g_q[Q_N];
extern pthread_mutex_t g_m;
extern int g_media_cut;
extern double g_m_fade, g_m_last_l, g_m_last_r, g_m_tail_l, g_m_tail_r;
void q_init(struct queue* q, const char* name, unsigned cap, unsigned reserve);
void q_push(struct queue* q, int l, int r);
void q_trim(struct queue* q);
int q_take(struct queue* q, int* l, int* r);
struct stream {
    int on, type, queue, rate, channels, codec, call;
    struct decoder* dec;
    char audio_type[32];
    unsigned long long format, connection;
    unsigned char key[32];
    int data, control;
    unsigned short data_port, control_port;
    pthread_t thread;
    volatile int closing;
    /* resampling */
    int prev_l, prev_r;
    unsigned pos, call_pos, quiet_gen;
    /* timestamps: the jumps mark a new track (and are logged) */
    unsigned last_ts, last_seq;
    int last_delta, have_last, jumps_logged, control_logged;
    /* feedback */
    int started;
    unsigned first_sample;
    long long origin_ms;
    unsigned long long packets, bad;
    FILE* wav;
    unsigned wav_bytes;
};
extern struct stream g_s[3];
extern volatile int g_calls;
extern volatile int audio_playing;
extern int g_call_on;
extern int g_call_played;
extern volatile unsigned g_call_gen;
enum { QUIET_PAUSE = 1, QUIET_SKIP };
struct quiet_state {
    int on, saw_paused;
    long long since;
    unsigned ignored, skip_ms, gen;
};
extern struct quiet_state g_quiet;
void quiet_end(const char* why);
int media_quiet(void);
void wav_header(FILE* f, int rate, int channels, unsigned bytes);
extern struct callshm* g_cs;
void callshm_open(void);
void callshm_put(int v);
void raise_priority_to(int prio);
void process_audio_packet(struct stream* s, short* dec, unsigned char* pcm, unsigned m, unsigned ts, unsigned seq,
                          int marker, unsigned payload_type);
void* stream_thread(void* arg);
void audio_stream_close(int type);
#define MULTI_RATE 44100
#define MULTI_CHANNELS 8
#define OUT_OPEN_FLAG RAM3_OUT_OPEN   /* the main output is open: nbt_knob asks for f3 after it */
#define OUT_WANT_FLAG RAM3_OUT_WANT   /* nbt_knob asks us to open input_multich_0 before switching to f3 */
#define AUX_SOURCE_FILE RAM3_AUXSOURCE
struct out {
    const char* name;
    char endpoint[48];
    void* h;
    unsigned primed;
    long long last_write, package_ms;
    int multich;                   /* input_multich_0 (f3): 8 channels at 44.1 kHz, else 2 at 48 kHz */
    unsigned rate, frame_bytes, buffers;
};
extern struct a2i g_a2i;
extern struct out g_main, g_prompt;
extern pthread_t g_main_thread, g_prompt_thread;
extern int g_running, g_prompt_on;
extern volatile int g_audio_stop;
extern int g_elsewhere, g_ready;
extern double g_duck;
int out_open(struct out* o);
void out_close(struct out* o);
void clamp(int* v);
extern volatile int g_gain_q12;
struct gain_lim {
    int inited;
    double ll1, ll2, lh1, lh2;
    double rl1, rl2, rh1, rh2;
    double env_l, env_h;
    double gain_smooth;
};
extern struct gain_lim g_main_lim, g_prompt_lim;
void lim_reset(struct gain_lim* lim, double init_gain);
void lim_process(struct gain_lim* lim, int* l, int* r, int gain_q12);
void mix_main(short* o, unsigned frames);
void mix_prompt(short* o, unsigned frames);
int pump(struct out* o, void (*fill)(short*, unsigned));
void raise_priority(void);
struct rate_step {
    double pos;
    int pl, pr, cl, cr, started;
    short blk[2 * 64];
    unsigned n, i;
};
extern struct rate_step g_rs, g_prompt_rs;
void fill_multi(short* o, unsigned frames);
void fill_prompt(short* o, unsigned frames);
void* main_thread(void* arg);
int car_source(void);   /* the car's main source from nbt_knob: -1 unknown, -2 none */
void* prompt_thread(void* arg);

#endif
