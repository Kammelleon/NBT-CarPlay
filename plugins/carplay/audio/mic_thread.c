/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: captures the microphone and sends the packets */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/audio/capture.h"

/* natp's capture, copied by libnbt_a2i_shim.so (calls/callshm/callshm.h); 0 if there is none */
static struct micshm* mic_shared(void)
{
    static struct micshm* ms;
    static long long tried;
    if (!ms && ms_now() - tried >= 1000) {
        int fd;
        tried = ms_now();
        fd = shm_open(MICSHM_NAME, O_RDONLY, 0);
        if (fd >= 0) {
            void* p = mmap(0, sizeof(struct micshm), PROT_READ, MAP_SHARED, fd, 0);
            close(fd);
            if (p != MAP_FAILED)
                ms = (struct micshm*)p;
        }
    }
    return ms && ms->magic == MICSHM_MAGIC ? ms : 0;
}

void* mic_thread(void* arg)
{
    struct a2i a;
    struct a2i_config c;
    struct mic m;
    void* h = 0;
    const char* endpoint = getenv("NBT_MIC_ENDPOINT") ? getenv("NBT_MIC_ENDPOINT") : "/output_multich_0";
    const unsigned in_rate = getenv("NBT_MIC_RATE") ? (unsigned)atoi(getenv("NBT_MIC_RATE")) : 22050;
    const unsigned in_ch = getenv("NBT_MIC_CHANNELS") ? (unsigned)atoi(getenv("NBT_MIC_CHANNELS")) : 4;
    int r, reopens = 0, shared = 0, up = 0;
    long long last;
    unsigned long long buffers = 0, shared_frames = 0, up_frames = 0;
    uint32_t rpos = 0, upos = 0;
    const int hf_gain = getenv("NBT_MIC_HF_GAIN") ? atoi(getenv("NBT_MIC_HF_GAIN")) : 1;
    const int prepro_on = !getenv("NBT_MIC_PREPRO") || atoi(getenv("NBT_MIC_PREPRO")) != 0;
    const int prepro_gain = getenv("NBT_MIC_PREPRO_GAIN") ? atoi(getenv("NBT_MIC_PREPRO_GAIN")) : 1;
    const unsigned prepro_rate = getenv("NBT_MIC_PREPRO_RATE") ? (unsigned)atoi(getenv("NBT_MIC_PREPRO_RATE")) : 44100;
    int prepro = 0, base_gain, tel_up = 0;
    unsigned tel_pos = 0;
    long long tel_fed = 0;
    unsigned long long tel_frames = 0, tel_pads = 0;
    unsigned cur_rate = in_rate, cur_ch = in_ch;
    long long next_check = 0;
    short tmp[512 * MICSHM_CHANNELS];
    (void)arg;
    memset(&m, 0, sizeof(m));
    m.s = -1;
    m.gain = getenv("NBT_MIC_GAIN") ? atoi(getenv("NBT_MIC_GAIN")) : 4;
    base_gain = m.gain;
    m.per_packet = mic_frames > 0 && mic_codec != CODEC_OPUS ? (unsigned)mic_frames : (unsigned)mic_rate / 50;
    m.pkt = (short*)malloc(m.per_packet * 2 * (unsigned)mic_channels);
    m.wire = (unsigned char*)malloc(12 + m.per_packet * 2 * (unsigned)mic_channels + 16 + 8 + 1500);
    m.enc = mic_codec == CODEC_OPUS ? encoder_open(mic_rate, mic_channels) : 0;
    if (!m.pkt || !m.wire || in_ch < 1 || in_rate < 8000 || (mic_codec == CODEC_OPUS && !m.enc) || a2i_load(&a)) {
        say("mic: no microphone (A2I library or memory)");
        goto out;
    }
    m.s = net_udp(0, 0);
    if (m.s < 0)
        goto out;
    memset(&c, 0, sizeof(c));
    c.magic = 0x02000000;
    c.direction = 1;
    c.one = 1;
    c.buffers = 8;
    c.buffer_bytes = 2048;
    c.channels = in_ch;
    c.bytes_per_sample = 2;
    c.rate = in_rate;
    c.endpoint = endpoint;
    c.interleaved = in_ch > 1;
    c.cookie = 0x0ABABABA;
    c.timeout_ms = 2000;
    /* A call: natp first. So for a call our capture opens only after up to 1.5 s without natp's capture (a call only
     * over CarPlay: no natp). */
    if (mic_call && !tel_mode()) {   /* no shim in the CarPlay-only call mode: no natp capture to wait for */
        const long long t0 = ms_now();
        struct micshm* ms = 0;
        while (!mic_closing && !g_stop && ms_now() - t0 < 1500) {
            if ((ms = mic_shared()) && (uint32_t)ms_now() - ms->stamp_ms < 300)
                break;
            ms = 0;
            sleep_ms(20);
        }
        say("mic: a call: %s after %lld ms", ms ? "natp's capture runs" : "no capture by natp, ours opens",
            ms_now() - t0);
    }
    if (!mic_call && prepro_on && !tel_mic_held()) {
        const long long t0 = ms_now();
        flag_set(SIRI_MIC_WANT, 0);
        while (!mic_closing && !g_stop && ms_now() - t0 < 800 && access(SIRI_MIC_OK, F_OK))
            sleep_ms(20);
        if (!access(SIRI_MIC_OK, F_OK)) {
            prepro = 1;
            cur_rate = prepro_rate;
            cur_ch = 1;
            c.endpoint = SIRI_MIC_ENDPOINT;
            c.channels = 1;
            c.rate = prepro_rate;
            c.interleaved = 0;
            m.gain = prepro_gain;
        }
        say("mic: Siri: %s after %lld ms", prepro ? "natp's noise-reduced microphone" : "none from natp, raw microphones",
            ms_now() - t0);
    }
    if (tel_mic_held()) {   /* the call plan holds the microphone: nothing of ours opens (see the header) */
        say("mic: the call plan holds the microphone: natp's uplink from the call path, no capture of ours");
        r = 0;
        h = 0;
        goto opened;
    }
    r = a.open(&h, &c);
    if ((r || !h) && prepro) {
        say("mic: %s: open failed (%d), raw microphones", SIRI_MIC_ENDPOINT, r);
        prepro = 0;
        cur_rate = in_rate;
        cur_ch = in_ch;
        c.endpoint = endpoint;
        c.channels = in_ch;
        c.rate = in_rate;
        c.interleaved = in_ch > 1;
        m.gain = base_gain;
        h = 0;
        r = a.open(&h, &c);
    }
    if (r || !h) {
        say("mic: %s: open failed (%d)", c.endpoint, r);
        goto out;
    }
    r = a.start(h);
    if (r) {
        say("mic: start failed (%d)", r);
        a.close(&h);
        goto out;
    }
    mic_capturing = 1;
opened:
    flag_set(MIC_FLAG, 0);
    say("mic: %s %u Hz %u ch -> %s %d Hz %d ch, %u frames per packet, gain %d", c.endpoint, cur_rate, cur_ch,
        codec_name(mic_codec), mic_rate, mic_channels, m.per_packet, m.gain);
    last = ms_now();
    while (!mic_closing && !g_stop) {
        void* buf = 0;
        size_t size = 0;
        struct micshm* ms;
        if (tel_mic_held()) {   /* the CarPlay-only call mode's call: natp's uplink, or silence */
            unsigned rate = 0;
            int k;
            const long long now = ms_now();
            if (h) {
                a.stop(h);
                a.close(&h);
                h = 0;
                mic_capturing = 0;
                prepro = 0;
                flag_clear(SIRI_MIC_WANT);   /* nbt_knob removes Siri's scenario */
                say("mic: the call plan holds the microphone: our capture closed");
            }
            k = tel_uplink_read(&tel_pos, tmp, 512, &rate);
            if (k > 0) {
                const int gain = m.gain;
                if (!tel_up)
                    say("mic: natp's uplink from the call path (%u Hz), gain %d", rate, hf_gain);
                tel_up = 1;
                m.gain = hf_gain;
                mic_samples(&m, tmp, (size_t)k, 1, rate);
                m.gain = gain;
                tel_frames += (unsigned long long)k;
                tel_fed = now;
                continue;
            }
            if (now - tel_fed >= 40) {   /* nothing for 40 ms: 20 ms of silence at the iPhone's rate */
                const unsigned n = (unsigned)mic_rate / 50;
                unsigned i;
                for (i = 0; i < n && i < 512; ++i)
                    tmp[i] = 0;
                mic_samples(&m, tmp, i, 1, (unsigned)mic_rate);
                tel_fed = now - 20;
                ++tel_pads;
            }
            sleep_ms(5);
            continue;
        }
        if (!h) {   /* the call plan let go (the call is over, or its path failed): our capture again */
            cur_rate = in_rate;
            cur_ch = in_ch;
            c.endpoint = endpoint;
            c.channels = in_ch;
            c.rate = in_rate;
            c.interleaved = in_ch > 1;
            m.gain = base_gain;
            if (a.open(&h, &c) || !h || a.start(h)) {
                say("mic: open after the call plan failed");
                if (h)
                    a.close(&h);
                h = 0;
                break;
            }
            mic_capturing = 1;
            say("mic: the call plan let go: our capture (%s) again", c.endpoint);
            last = ms_now();
            continue;
        }
        if (prepro && ms_now() >= next_check) {   /* nbt_knob took the scenario back (a BMW call): raw microphones */
            next_check = ms_now() + 200;
            if (access(SIRI_MIC_OK, F_OK)) {
                say("mic: Siri: natp's noise-reduced microphone taken back, raw microphones");
                a.stop(h);
                a.close(&h);
                h = 0;
                prepro = 0;
                cur_rate = in_rate;
                cur_ch = in_ch;
                c.endpoint = endpoint;
                c.channels = in_ch;
                c.rate = in_rate;
                c.interleaved = in_ch > 1;
                m.gain = base_gain;
                if (a.open(&h, &c) || !h || a.start(h)) {
                    say("mic: open again failed");
                    if (h)
                        a.close(&h);
                    h = 0;
                    break;
                }
                last = ms_now();
                continue;
            }
        }
        ms = prepro ? 0 : mic_shared();   /* natp's capture during the scenario is the raw one: not taken */
        if (ms && ms->version >= 2 && ms->up_rate >= 8000 &&
            (uint32_t)ms_now() - ms->up_stamp_ms < 300) {   /* natp's uplink during a CarPlay call: preferred */
            const uint32_t w = ms->up_wpos;
            const unsigned rate = ms->up_rate;
            const int gain = m.gain;
            if (!up) {
                up = 1;
                shared = 1;
                upos = w - 2048;
                say("mic: natp's uplink (echo cancelled, noise reduced, %u Hz), gain %d", rate, hf_gain);
            }
            if ((int)(w - upos) < 0 || (int)(w - upos) > (int)UPSHM_FRAMES / 2)
                upos = w - 2048;
            m.gain = hf_gain;
            while ((int)(w - upos) > 0) {
                unsigned k = 0;
                while (k < 512 && (int)(w - upos) > 0)
                    tmp[k++] = ms->up_ring[upos++ & (UPSHM_FRAMES - 1)];
                mic_samples(&m, tmp, k, 1, rate);
                up_frames += k;
            }
            m.gain = gain;
            sleep_ms(5);
            continue;
        }
        if (up) {
            up = 0;
            say("mic: natp's uplink stopped (%llu frames taken)", up_frames);
        }
        if (ms) {   /* natp's capture, whenever it runs (only one of the two gets the bus) */
            const uint32_t w = ms->wpos, age = (uint32_t)ms_now() - ms->stamp_ms;
            const unsigned ch = ms->channels, rate = ms->rate;
            if (age < 300 && ch >= 1 && ch <= MICSHM_CHANNELS && rate >= 8000) {
                int lag;
                if (!shared) {
                    shared = 1;
                    rpos = w - 1024;
                    say("mic: taken from the car's hands-free capture (natp, %u Hz %u ch)", rate, ch);
                }
                lag = (int)(w - rpos);
                if (lag < 0 || lag > (int)MICSHM_FRAMES / 2)
                    rpos = w - 1024;
                while ((int)(w - rpos) > 0) {
                    unsigned k = 0, f;
                    while (k < 512 && (int)(w - rpos) > 0) {
                        const int16_t* src = ms->ring + (rpos & (MICSHM_FRAMES - 1)) * MICSHM_CHANNELS;
                        for (f = 0; f < ch; ++f)
                            tmp[k * ch + f] = src[f];
                        ++k;
                        ++rpos;
                    }
                    mic_samples(&m, tmp, k, ch, rate);
                    shared_frames += k;
                }
            } else if (shared) {
                shared = 0;
                say("mic: the hands-free capture stopped (%llu frames taken)", shared_frames);
            }
        }
        if (!shared && ms_now() - last > 1500) {   /* nothing: the microphone is held elsewhere; open it again */
            a.stop(h);
            a.close(&h);
            h = 0;
            sleep_ms(300);
            if (mic_closing || g_stop)
                break;
            ++reopens;
            if (a.open(&h, &c) || !h || a.start(h)) {
                say("mic: open again failed");
                if (h)
                    a.close(&h);
                h = 0;
                break;
            }
            if (reopens <= 3 || reopens % 20 == 0)
                say("mic: nothing for 1.5 s, opened again (%d)", reopens);
            last = ms_now();
            continue;
        }
        if (shared) {  /* ours gets nothing meanwhile; its GetNotification would wait 2 s */
            sleep_ms(5);
            continue;
        }
        if (a.notification(h)) {
            sleep_ms(1);
            continue;
        }
        if (a.buffer(h, &buf, &size) || !buf || !size)
            continue;
        if (!buffers++ || reopens)
            say("mic: %s buffer (%u bytes)%s", buffers == 1 ? "first" : "a", (unsigned)size,
                reopens ? " after opening again" : "");
        reopens = 0;
        last = ms_now();
        mic_samples(&m, (const short*)buf, size / (2 * cur_ch), cur_ch, cur_rate);
    }
    if (h) {
        a.stop(h);
        a.close(&h);
    }
    mic_capturing = 0;
    say("mic: closed after %llu packets (%llu buffers, %llu frames from the hands-free capture, %llu from its uplink)",
        m.sent, buffers, shared_frames, up_frames);
    if (tel_frames || tel_pads)
        say("mic: the call path: %llu samples of natp's uplink, %llu times 20 ms of silence", tel_frames, tel_pads);
out:
    encoder_close(m.enc);
    flag_clear(MIC_FLAG);
    flag_clear(SIRI_MIC_WANT);
    net_close(m.s);
    free(m.pkt);
    free(m.wire);
    return 0;
}
