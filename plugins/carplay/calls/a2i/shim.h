/* SPDX-License-Identifier: GPL-3.0-only
 * libnbt_a2i_shim.so: names the files of the shim share, hidden from natp */

/* Copyright (C) 2026 Valentin Radu */
#ifndef PLUGINS_CARPLAY_CALLS_A2I_SHIM_H
#define PLUGINS_CARPLAY_CALLS_A2I_SHIM_H

#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "plugins/carplay/calls/a2i/a2i.h"
#include "plugins/carplay/calls/callshm/callshm.h"
#include "core/contract/ram3_audio.h"

#pragma GCC visibility push(hidden)
#ifndef REAL_LIB
#define REAL_LIB "/opt/sys/lib/liba2i_client.so"
#define REAL_COPY RAM3_A2I_REAL_SO
#define LOG_FILE RAM3_A2I_SHIM_LOG
#endif
#define OLD_SONAME "liba2i_client.so"
#define NEW_SONAME "liba2i_nbtrea.so"   /* same length */
#define LEAD_FRAMES 1920                /* 40 ms at 48 kHz behind the newest sample */
#define MAX_LAG 9600                    /* 200 ms: further behind, catch up */
long long now_ms(void);
void lg(const char* fmt, ...);
typedef int (*open_fn)(void**, const struct a2i_config*);
typedef int (*close_fn)(void**);
typedef int (*write_fn)(void*, const void*, size_t, uint32_t);
typedef int (*buffer_fn)(void*, void**, size_t*);
typedef int (*handle_fn)(void*);
extern open_fn r_open;
extern close_fn r_close;
extern write_fn r_write;
extern buffer_fn r_buffer;
extern handle_fn r_notification, r_start, r_stop;
/* the other functions go on unchanged, whatever their arguments: a jump through the pointer (i386, PIC) */
#define TRAMP(n)                                                                                                     \
    void* r_##n __attribute__((visibility("hidden"), used));                                                         \
    __asm__(".text\n\t.globl " #n "\n\t.type " #n ", @function\n" #n ":\n\t"                                         \
            "call 1f\n1:\tpopl %eax\n\t"                                                                             \
            "addl $_GLOBAL_OFFSET_TABLE_+(.-1b), %eax\n\t"                                                           \
            "jmp *r_" #n "@GOTOFF(%eax)\n\t.size " #n ", .-" #n "\n");
extern const char* g_target;
struct out {
    void* h;
    unsigned rate, channels, bps;
    uint32_t rpos, last_w;
    unsigned acc;
    long long changed_ms, next_log;
    int injecting;
    unsigned long long writes, injected, underruns, resyncs;
    /* natp's calls on it: the buffer natp got last is filled at its next call, after natp wrote it and before the
     * library takes it */
    void* pending;
    size_t pending_size;
    unsigned long long buffers, notifications, starts, stops;
    long long natp_ms;   /* natp's last call on it */
    /* natp opens it for the call but writes nothing when the call's sound does not come over Bluetooth: then the
     * feeder thread plays it with natp's handle */
    int busy, closing, feeding, primed, we_started;
    long long last_feed;
    unsigned long long fed;
};
extern pthread_cond_t g_c;
extern int g_feeder;
extern struct out g_out[8];
extern pthread_mutex_t g_m;
struct callshm* callshm(void);
int fresh_at(uint32_t* last_w, long long* changed_ms, long long now);
int fresh(struct out* o, long long now);
short ring_next(const struct callshm* cs, uint32_t w, uint32_t* rpos, unsigned* acc, unsigned rate,
    unsigned long long* underruns, unsigned long long* resyncs);
int mic_raw(long long now);
void inject(struct out* o, void* buf, size_t size, int natp);
extern void* g_mic_h;
extern unsigned g_mic_ch, g_mic_rate, g_mic_bps;
extern unsigned long long g_mic_buffers;
void mic_copy(const void* buf, size_t size);
void up_copy(const short* s, unsigned frames, unsigned channels, unsigned rate, long long now);
struct ref_state {
    uint32_t rpos, last_w;
    unsigned acc;
    long long changed_ms;
    int on, writable;   /* writable: -1 not known yet, 0 no, 1 yes */
    unsigned long long frames, underruns, resyncs;
};
extern struct ref_state g_ref;
int writable(void* p);
void ref_put(void* buf, size_t size);
struct out* find(void* h);
void flush_pending(struct out* o);
void note(const char* what, unsigned long long n);
#pragma GCC visibility pop
int A2I_Client_Open(void** h, const struct a2i_config* c);

#endif
