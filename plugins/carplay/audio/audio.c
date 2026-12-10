/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: CarPlay sound into the car, start and stop of the outputs */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/audio/engine.h"

int g_rate = 48000;

#define RESAMPLE_FILE "/var/opt/hmi/data/rw/NbtAndroidAutoRT/audio-resample"

int a2i_load(struct a2i* a)
{
    void* lib = dlopen("/opt/sys/lib/liba2i_client.so", RTLD_NOW);
    if (!lib)
        lib = dlopen("liba2i_client.so", RTLD_NOW);
    if (!lib)
        return -1;
    a->open = (int (*)(void**, const struct a2i_config*))dlsym(lib, "A2I_Client_Open");
    a->close = (int (*)(void**))dlsym(lib, "A2I_Client_Close");
    a->start = (int (*)(void*))dlsym(lib, "A2I_Client_Start");
    a->stop = (int (*)(void*))dlsym(lib, "A2I_Client_Stop");
    a->notification = (int (*)(void*))dlsym(lib, "A2I_Client_GetNotification");
    a->buffer = (int (*)(void*, void**, size_t*))dlsym(lib, "A2I_Client_GetBuffer");
    a->write = (int (*)(void*, const void*, size_t, uint32_t))dlsym(lib, "A2I_Client_Out_Write");
    a->error = (const char* (*)(int))dlsym(lib, "A2I_Client_GetErrorDescription");
    return a->open && a->close && a->notification && a->buffer && a->write && a->start && a->stop ? 0 : -1;
}

int audio_start(void)
{
    if (g_running)
        return 0;
    g_rate = STEREO_RATE;
    if (g_opt.media_out && strstr(g_opt.media_out, "multich") && access(RESAMPLE_FILE, F_OK) != 0)
        g_rate = MULTI_RATE;   /* before the queues, whose sizes are times at this rate */
    say("audio: the mix at %d Hz%s", RATE,
        RATE == MULTI_RATE ? " (the main output's rate: 44.1 kHz sound is not resampled)" : "");
    q_init(&g_q[Q_MEDIA], "media", RATE * 4, g_opt.wireless ? RATE / 4 : RATE / 10);
    g_q[Q_MEDIA].max_q = RATE * 6 / 5;
    g_q[Q_MEDIA].cut_to = RATE * 9 / 20;
    q_init(&g_q[Q_PROMPT], "prompts", RATE * 3, RATE / 20);
    callshm_open();
    if (a2i_load(&g_a2i)) {
        say("audio: no liba2i_client.so: the streams are taken but not played");
        return -1;
    }
    if (!g_opt.media_out || !g_opt.media_out[0]) {
        say("audio: no media output");
        return -1;
    }
    snprintf(g_main.endpoint, sizeof(g_main.endpoint), "%s", g_opt.media_out);
    g_main.multich = strstr(g_main.endpoint, "multich") != 0;
    if (g_main.multich) {
        flag_clear(OUT_OPEN_FLAG);   /* main_thread opens input_multich_0 on demand for f3 */
    } else {
        if (out_open(&g_main))
            return -1;
        flag_set(OUT_OPEN_FLAG, g_main.endpoint);
    }
    g_audio_stop = 0;
    if (pthread_create(&g_main_thread, 0, main_thread, 0)) {
        out_close(&g_main);
        return -1;
    }
    if (g_opt.prompt_out && g_opt.prompt_out[0]) {
        snprintf(g_prompt.endpoint, sizeof(g_prompt.endpoint), "%s", g_opt.prompt_out);
        flag_clear(PROMPT_REQUEST);
        g_prompt_on = !pthread_create(&g_prompt_thread, 0, prompt_thread, 0);
    }
    g_running = 1;
    return 0;
}

void audio_stop(void)
{
    audio_stream_close(-1);
    if (!g_running)
        return;
    g_audio_stop = 1;
    pthread_join(g_main_thread, 0);
    if (g_prompt_on)
        pthread_join(g_prompt_thread, 0);
    out_close(&g_main);
    flag_clear(OUT_OPEN_FLAG);
    g_running = 0;
}
