/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: receives, reorders and decodes the audio packets of a stream */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/audio/engine.h"

/* one frame at the stream's rate in: frames at the mix rate out (linear interpolation; at the stream's own rate the
 * frame before this one, unchanged). The call ring is always fed at CALLSHM_RATE, the shim's rate. */
static void resample(struct stream* s, struct queue* q, int l, int r)
{
    const int ring = s->call && g_cs;
    while (s->pos < (unsigned)RATE) {
        const int ol = s->prev_l + (int)((long long)(l - s->prev_l) * s->pos / RATE);
        const int orr = s->prev_r + (int)((long long)(r - s->prev_r) * s->pos / RATE);
        q_push(q, ol, orr);
        if (ring && RATE == (int)CALLSHM_RATE)
            callshm_put((ol + orr) / 2);
        s->pos += (unsigned)s->rate;
    }
    s->pos -= RATE;
    if (ring && RATE != (int)CALLSHM_RATE) {   /* the same sums as above, at the ring's rate */
        while (s->call_pos < CALLSHM_RATE) {
            const int ol = s->prev_l + (int)((long long)(l - s->prev_l) * s->call_pos / (int)CALLSHM_RATE);
            const int orr = s->prev_r + (int)((long long)(r - s->prev_r) * s->call_pos / (int)CALLSHM_RATE);
            callshm_put((ol + orr) / 2);
            s->call_pos += (unsigned)s->rate;
        }
        s->call_pos -= CALLSHM_RATE;
    }
    s->prev_l = l;
    s->prev_r = r;
}

void raise_priority_to(int prio)
{
    struct sched_param p;
    int policy;
    pthread_getschedparam(pthread_self(), &policy, &p);
    p.sched_priority = prio;
    pthread_setschedparam(pthread_self(), SCHED_RR, &p);
}

#define REORDER_N 64

#define REORDER_MAX_PKT 2048

#define REORDER_WAIT_MS 200

struct reorder_slot {
    int have;
    unsigned short seq;
    unsigned ts;
    int marker;
    unsigned len;
    long long rx_ms;
    unsigned char data[REORDER_MAX_PKT];
};

static int seq_diff(unsigned a, unsigned b)
{
    return (int)(int16_t)((a - b) & 0xffffu);
}

/* wireless: lost packets and timestamp jumps (a jump ends the quiet after next / previous) */
static void track_sequence(struct stream* s, unsigned ts, unsigned seq, int marker)
{
    if (s->have_last) {
        const unsigned step = (seq - s->last_seq) & 0xffffu;
        const int d = (int)(ts - s->last_ts);
        if (step > 1 && step < 100 && s->last_delta && d == s->last_delta * (int)step) {
            if (s->jumps_logged++ < 200)
                say("audio %d: %u packet(s) lost", s->type, step - 1);
        } else if ((s->last_delta && d != s->last_delta * (int)step) || marker) {
            if (s->jumps_logged++ < 200)
                say("audio %d: timestamp %u -> %u (%+d, usual %+d), sequence %u -> %u%s", s->type, s->last_ts, ts,
                    d, s->last_delta, s->last_seq, seq, marker ? ", marker" : "");
            if (s->queue == Q_MEDIA && s->last_delta && d != s->last_delta * (int)step && step < 32768u) {
                pthread_mutex_lock(&g_m);
                if (g_quiet.on == QUIET_SKIP)
                    quiet_end("timestamp jump (the new track)");
                pthread_mutex_unlock(&g_m);
            }
        } else if (!s->last_delta && step == 1 && d > 0)
            s->last_delta = d;
    }
    s->last_ts = ts;
    s->last_seq = seq;
    s->have_last = 1;
}

/* the packet to native-endian samples in place, or decoded into dec; -1: nothing to play */
static int decode_packet(struct stream* s, short* dec, unsigned char* pcm, unsigned* m, unsigned* frames)
{
    unsigned i;
    if (s->dec) {
        const int k = decoder_run(s->dec, pcm, *m, dec, 5760);
        if (k <= 0) {
            if (k < 0 && !s->bad++)
                say("audio %d: %s packet not decoded", s->type, codec_name(s->codec));
            return -1;
        }
        s->rate = decoder_rate(s->dec);
        s->channels = decoder_channels(s->dec);
        *frames = (unsigned)k;
        *m = *frames * 2u * (unsigned)s->channels;
    } else {
        for (i = 0; i + 1 < *m; i += 2) {   /* big-endian samples */
            const unsigned char t = pcm[i];
            pcm[i] = pcm[i + 1];
            pcm[i + 1] = t;
        }
        *frames = *m / (2u * (unsigned)s->channels);
    }
    return 0;
}

/* the CarPlay-only call mode: the ringtone / the voice to their paths (calls/calls.c); the frames left for the mix */
static unsigned to_call_paths(struct stream* s, const short* dec, const unsigned char* pcm, unsigned frames)
{
    const int route = tel_route(s->audio_type);
    const short* in = s->dec ? dec : (const short*)pcm;
    if (route == CP_ROUTE_RING)
        tel_ring_pcm(in, frames, (unsigned)s->channels, (unsigned)s->rate);
    else if (route == CP_ROUTE_CALL)
        tel_call_pcm(in, frames, (unsigned)s->channels, (unsigned)s->rate);
    if (route != CP_ROUTE_MIX)
        frames = 0;   /* on its path, or dropped while the path comes up: never in the media mix */
    return frames;
}

static void queue_frames(struct stream* s, const short* dec, const unsigned char* pcm, unsigned frames)
{
    unsigned i;
    pthread_mutex_lock(&g_m);
    if (s->queue == Q_MEDIA) {
        if (s->quiet_gen != g_quiet.gen) {
            s->quiet_gen = g_quiet.gen;
            s->pos = 0;
            s->call_pos = 0;
            s->prev_l = 0;
            s->prev_r = 0;
        }
        if (media_quiet())
            frames = 0;   /* sent around and after the pause */
    }
    for (i = 0; i < frames; ++i) {
        const short* f = s->dec ? dec + i * s->channels : (const short*)(pcm + i * 2 * s->channels);
        resample(s, &g_q[s->queue], f[0], s->channels > 1 ? f[1] : f[0]);
    }
    if (s->queue == Q_MEDIA)
        q_trim(&g_q[Q_MEDIA]);
    g_q[s->queue].last_in = ms_now();
    pthread_mutex_unlock(&g_m);
}

static void process_audio_packet(struct stream* s, short* dec, unsigned char* pcm, unsigned m, unsigned ts,
                                 unsigned seq, int marker, unsigned payload_type)
{
    unsigned frames;
    if (g_opt.wireless)
        track_sequence(s, ts, seq, marker);
    if (!s->started) {
        s->started = 1;
        s->first_sample = ts;
        s->origin_ms = ms_now();
        say("audio %d (%s): first packet, %s %u Hz %u channel(s), %u bytes, RTP payload type %u", s->type,
            s->audio_type, codec_name(s->codec), s->rate, s->channels, m, payload_type);
    }
    if (decode_packet(s, dec, pcm, &m, &frames))
        return;
    if (s->wav) {
        fwrite(s->dec ? (const void*)dec : (const void*)pcm, 1, m & ~1u, s->wav);
        s->wav_bytes += m & ~1u;
    }
    if (s->type == 100)
        frames = to_call_paths(s, dec, pcm, frames);
    queue_frames(s, dec, pcm, frames);
}

static long long ro_earliest(const struct reorder_slot* ro)
{
    int i;
    long long best = 0;
    for (i = 0; i < REORDER_N; ++i)
        if (ro[i].have && (!best || ro[i].rx_ms < best))
            best = ro[i].rx_ms;
    return best;
}

void* stream_thread(void* arg)
{
    struct stream* s = (struct stream*)arg;
    unsigned char p[4096], pcm[4096], nonce[12];
    static short decoded[3][5760 * 2];   /* per stream type: up to 120 ms at 48 kHz, stereo */
    short* dec = decoded[s->type - 100];
    struct net_addr from;
    long long last_log = ms_now();
    struct reorder_slot* ro = 0;
    int ro_have = 0;
    unsigned ro_next = 0, ro_count = 0, ro_reordered = 0, ro_late = 0, last_pt = 0;
    long long ro_gap_since = 0;
    if (g_opt.wireless && s->queue == Q_MEDIA)
        ro = (struct reorder_slot*)calloc(REORDER_N, sizeof(*ro));
    raise_priority_to(18);   /* above normal apps / video bursts, below the 21 SCHED_RR A2I writers */
    while (!s->closing && !g_stop) {
        const int n = net_recvfrom(s->data, p, sizeof(p), ro && ro_count ? 20 : 500, &from);
        const long long now = ms_now();
        if (n >= 12 + 16 + 8) {
            unsigned m = (unsigned)n - 12 - 8;
            memset(nonce, 0, 4);
            memcpy(nonce + 4, p + n - 8, 8);
            if (aead_open(s->key, nonce, p + 4, 8, p + 12, m, pcm)) {
                if (!s->bad++)
                    say("audio %d: packet not authentic", s->type);
            } else {
                const unsigned ts = get32(p + 4), seq = get16(p + 2);
                const int marker = p[1] & 0x80;
                const unsigned pt = p[1] & 0x7fu;
                m -= 16;
                ++s->packets;
                last_pt = pt;
                if (!ro || m > REORDER_MAX_PKT) {
                    process_audio_packet(s, dec, pcm, m, ts, seq, marker, pt);
                } else {
                    int diff;
                    if (!ro_have) {
                        ro_next = seq;
                        ro_have = 1;
                    }
                    diff = seq_diff(seq, ro_next);
                    if (diff < -500 || diff > 500) {   /* stream sequence reset: drain buffered slots then re-sync */
                        unsigned k;
                        for (k = 0; k < REORDER_N && ro_count; ++k) {
                            struct reorder_slot* sl = &ro[(ro_next + k) & (REORDER_N - 1)];
                            if (sl->have) {
                                process_audio_packet(s, dec, sl->data, sl->len, sl->ts, sl->seq, sl->marker, last_pt);
                                sl->have = 0;
                                --ro_count;
                            }
                        }
                        ro_next = seq;
                        ro_gap_since = 0;
                        diff = 0;
                    }
                    if (diff < 0) {
                        ++ro_late;   /* late duplicate / already played: never feed backwards into FAAD2 */
                    } else {
                        struct reorder_slot* sl;
                        if (diff >= REORDER_N) {
                            const unsigned target = (seq - (REORDER_N - 1)) & 0xffffu;
                            while (seq_diff(ro_next, target) < 0) {
                                struct reorder_slot* old = &ro[ro_next & (REORDER_N - 1)];
                                if (old->have) {
                                    process_audio_packet(s, dec, old->data, old->len, old->ts, old->seq, old->marker,
                                                         last_pt);
                                    old->have = 0;
                                    --ro_count;
                                }
                                ro_next = (ro_next + 1) & 0xffffu;
                            }
                            ro_gap_since = ro_count ? ro_earliest(ro) : 0;
                        }
                        sl = &ro[seq & (REORDER_N - 1)];
                        if (!sl->have) {
                            sl->have = 1;
                            sl->seq = (unsigned short)seq;
                            sl->ts = ts;
                            sl->marker = marker;
                            sl->len = m;
                            sl->rx_ms = now;
                            memcpy(sl->data, pcm, m);
                            ++ro_count;
                            if (seq == ro_next && ro_count > 1)
                                ++ro_reordered;
                        }
                        if (ro_count && !ro[ro_next & (REORDER_N - 1)].have && !ro_gap_since)
                            ro_gap_since = now;
                    }
                }
            }
        } else if (n < 0 && n != -2) {
            break;
        }
        if (ro && ro_count) {
            while (ro[ro_next & (REORDER_N - 1)].have) {
                struct reorder_slot* sl = &ro[ro_next & (REORDER_N - 1)];
                process_audio_packet(s, dec, sl->data, sl->len, sl->ts, sl->seq, sl->marker, last_pt);
                sl->have = 0;
                --ro_count;
                ro_next = (ro_next + 1) & 0xffffu;
            }
            if (!ro_count) {
                ro_gap_since = 0;
            } else {
                unsigned q_cnt;
                int q_wait;
                pthread_mutex_lock(&g_m);
                q_cnt = g_q[Q_MEDIA].count;
                q_wait = g_q[Q_MEDIA].waiting;
                pthread_mutex_unlock(&g_m);
                if (!ro_gap_since)
                    ro_gap_since = ro_earliest(ro);
                if (now - ro_gap_since >= REORDER_WAIT_MS ||
                    (!q_wait && q_cnt < (unsigned)RATE / 8 && now - ro_gap_since >= 40)) {
                    while (ro_count && !ro[ro_next & (REORDER_N - 1)].have)
                        ro_next = (ro_next + 1) & 0xffffu;
                    while (ro[ro_next & (REORDER_N - 1)].have) {
                        struct reorder_slot* sl = &ro[ro_next & (REORDER_N - 1)];
                        process_audio_packet(s, dec, sl->data, sl->len, sl->ts, sl->seq, sl->marker, last_pt);
                        sl->have = 0;
                        --ro_count;
                        ro_next = (ro_next + 1) & 0xffffu;
                    }
                    ro_gap_since = ro_count ? ro_earliest(ro) : 0;
                }
            }
        }
        if (now - last_log > 30000) {
            last_log = now;
            if (ro)
                say("audio %d: %llu packets, %llu not authentic, %u reordered, %u late", s->type, s->packets, s->bad,
                    ro_reordered, ro_late);
            else
                say("audio %d: %llu packets, %llu not authentic", s->type, s->packets, s->bad);
        }
    }
    free(ro);
    return 0;
}
