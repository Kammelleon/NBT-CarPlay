/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the AirPlay receiver, the /info answer. */

/* Copyright (C) 2026 Valentin Radu */
#include <string.h>
#include <unistd.h>
#include "plugins/carplay/calls/calls.h"
#include "plugins/carplay/airplay/session.h"
#include "core/contract/ram3_phone.h"

static struct bp* resource(int id)
{
    struct bp* r = bp_dict();
    bp_set(r, "resourceID", bp_int(id));
    bp_set(r, "transferType", bp_int(1));
    bp_set(r, "transferPriority", bp_int(100));
    bp_set(r, "takeConstraint", bp_int(100));
    bp_set(r, "borrowConstraint", bp_int(100));
    bp_set(r, "unborrowConstraint", bp_int(100));
    return r;
}

static struct bp* app_state(int id, const char* key, long long v, int boolean)
{
    struct bp* a = bp_dict();
    bp_set(a, "appStateID", bp_int(id));
    bp_set(a, key, boolean ? bp_bool((int)v) : bp_int(v));
    return a;
}

static void latency(struct bp* list, int type, const char* audio_type)
{
    struct bp* e = bp_add(list, bp_dict());
    bp_set(e, "type", bp_int(type));
    if (audio_type)
        bp_set(e, "audioType", bp_str(audio_type));
    bp_set(e, "inputLatencyMicros", bp_int(0));
    bp_set(e, "outputLatencyMicros", bp_int(0));
}

static void format(struct bp* list, int type, const char* audio_type, unsigned long long out, unsigned long long in)
{
    struct bp* e = bp_add(list, bp_dict());
    bp_set(e, "type", bp_int(type));
    bp_set(e, "audioType", bp_str(audio_type));
    bp_set(e, "audioOutputFormats", bp_uint(out));
    if (in)
        bp_set(e, "audioInputFormats", bp_uint(in));
}

#define F_ASSISTANT 0x4540ULL
#define F_NAVIGATION 0xcc00ULL
#define F_PHONE 0x54ULL
#define F_MEDIA 0x8800ULL
#define F_MIC 0x14ULL
#define F_8K_MONO 0x04ULL    /* the CarPlay-only call mode: telephony at the NAD links' rate (calls/calls.c) */
#define F_16K_MONO 0x10ULL
#define F_W_ASSISTANT 0x60000000ULL
#define F_W_NAVIGATION 0x40000000ULL
#define F_W_PHONE 0x70000000ULL
#define F_W_MIC 0x10000000ULL
#define F_W_MEDIA_AAC 0xc00000ULL

struct audio_formats {
    unsigned long long mic, assistant, navigation, phone, phone_mic;
};

static void audio_formats(struct audio_formats* f, int w)
{
    int nad;
    unsigned long long nad_fmt;
    f->mic = !g_opt.mic ? 0 : w ? F_W_MIC : F_MIC;
    f->assistant = w ? F_W_ASSISTANT : F_ASSISTANT;
    f->navigation = w ? F_W_NAVIGATION : F_NAVIGATION;
    nad = !w && tel_mode();
    nad_fmt = tel_nad_rate() == 16000 ? F_16K_MONO : F_8K_MONO;
    f->phone = w ? F_W_PHONE : nad ? nad_fmt : F_PHONE;
    f->phone_mic = !g_opt.mic ? 0 : nad ? nad_fmt : f->mic;
}

static void bluetooth_ids(struct bp* d)
{
    struct bp* list = bp_set(d, "bluetoothIDs", bp_array());
    char own[24];
    int use, n;
    bp_add(list, bp_str(BT_ID));
    use = tel_mode() && access("/var/opt/hmi/data/rw/NbtAndroidAutoRT/carplay.no-car-btid", F_OK) != 0;
    n = use ? file_read(RAM3_BT_OWN_ADDR, own, sizeof(own) - 1) : 0;
    if (use && n < 17)  /* not read yet this boot: the one kept before */
        n = file_read("/var/opt/hmi/data/rw/NbtAndroidAutoRT/bt-own-addr", own, sizeof(own) - 1);
    if (n >= 17) {
        own[17] = 0;
        if (strcmp(own, BT_ID)) {
            bp_add(list, bp_str(own));
            say("airplay: /info bluetoothIDs: %s and the car's own %s (Maintain Bluetooth off)", BT_ID, own);
        }
    } else if (tel_mode())
        say("airplay: /info bluetoothIDs: %s only (the car's own address not read yet)", BT_ID);
}

static void app_modes(struct bp* d)
{
    struct bp* modes = bp_set(d, "modes", bp_dict());
    struct bp* list = bp_set(modes, "resources", bp_array());
    bp_add(list, resource(1));
    bp_add(list, resource(2));
    list = bp_set(modes, "appStates", bp_array());
    bp_add(list, app_state(2, "state", 0, 1));
    bp_add(list, app_state(1, "speechMode", -1, 0));
    bp_add(list, app_state(3, "state", 0, 1));
}

static void audio_lists(struct bp* d, const struct audio_formats* f, int w)
{
    struct bp* list = bp_set(d, "audioLatencies", bp_array());
    latency(list, 100, 0);
    latency(list, 100, "default");
    latency(list, 100, "media");
    latency(list, 100, "telephony");
    latency(list, 100, "speechRecognition");
    latency(list, 100, "alert");
    latency(list, 101, 0);
    latency(list, 101, "default");
    if (w)
        latency(list, 102, "default");
    list = bp_set(d, "audioFormats", bp_array());
    format(list, 100, "compatibility", f->assistant, f->mic);
    format(list, 101, "compatibility", f->navigation, 0);
    format(list, 100, "default", f->assistant, f->mic);
    format(list, 100, "alert", f->navigation, 0);
    format(list, 100, "media", F_MEDIA, 0);
    format(list, 100, "telephony", f->phone, f->phone_mic);
    format(list, 100, "speechRecognition", f->assistant, f->mic);
    format(list, 101, "default", f->navigation, 0);
    if (w)
        format(list, 102, "media", F_W_MEDIA_AAC, 0);
}

struct bp* info_plist(void)
{
    struct bp* d = bp_dict();
    struct bp* list;
    const int w = g_opt.wireless;
    struct audio_formats f;
    audio_formats(&f, w);
    bp_set(d, "sourceVersion", bp_str(SOURCE_VERSION));
    bp_set(d, "features", bp_uint(FEATURES));
    bp_set(d, "statusFlags", bp_int(4));
    bp_set(d, "model", bp_str("NBT"));
    bp_set(d, "manufacturer", bp_str("BMW"));
    bp_set(d, "deviceID", bp_str(DEVICE_ID));
    bluetooth_ids(d);
    bp_set(d, "name", bp_str("BMW NBT"));
    bp_set(d, "rightHandDrive", bp_bool(g_opt.right_hand_drive));  /* the dock on the driver's side */
    bp_set(d, "keepAliveLowPower", bp_bool(0));
    bp_set(d, "keepAliveSendStatsAsBody", bp_bool(0));
    app_modes(d);
    if (g_opt.audio)
        audio_lists(d, &f, w);
    list = bp_set(d, "extendedFeatures", bp_array());
    bp_add(list, bp_str("vocoderInfo"));
    bp_add(list, bp_str("enhancedRequestCarUI"));
    info_display(d);
    info_hid_devices(d);
    oem_icon(d);
    return d;
}
