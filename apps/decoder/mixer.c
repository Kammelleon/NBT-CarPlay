/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */

/* the stream's video mixer replaced by one with a layer */
#include <dlfcn.h>
#include <stdint.h>
#include "apps/decoder/base.h"
#include "apps/decoder/car.h"
#include "apps/decoder/overlay.h"

/* the mixer made by OnVideoConfigure has no room for a layer: right after VideoConfigure it is replaced by one with
 * 1 layer (see README.md, Info overlay) */
enum { NV_DEVICE_AT = 0x1e0, CVIDEO_MIXER_AT = 0x60 };
typedef void* (*nvva_mixer_create_fn)(void*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
typedef void (*nvva_destroy_fn)(void*);
int g_sub_mixer;   /* the stream has our mixer with a layer */

void sub_mixer(int w, int h, int buf_w, int out_h)
{
    g_sub_mixer = 0;
    if (!panel_possible(buf_w, out_h))
        return;
    nvva_mixer_create_fn create = (nvva_mixer_create_fn)dlsym(g_car.lib, "NVVAVideoMixerCreate");
    nvva_destroy_fn destroy = (nvva_destroy_fn)dlsym(g_car.lib, "NVVADeviceObjectDestroy");
    void* const device = *(void* const*)((const uint8_t*)g_car.nv + NV_DEVICE_AT);
    void** const slot = (void**)((uint8_t*)g_car.stream + CVIDEO_MIXER_AT);
    void* const old = *slot;
    if (!create || !destroy || !device || !old) {
        decoder_say("panel: no mixer with a layer (%s), no box",
                    !create || !destroy ? "symbols" : "no device or mixer");
        return;
    }
    void* const mixer = create(device, 0, (uint32_t)w, (uint32_t)h, 0, 1);
    if (!mixer) {
        decoder_say("panel: NVVAVideoMixerCreate with 1 layer failed, no box");
        return;
    }
    *slot = mixer;
    destroy(old);
    g_sub_mixer = 1;
    decoder_say("panel: the stream's mixer %p replaced by %p (1 layer, %dx%d)", old, mixer, w, h);
}
