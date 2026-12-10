/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the AirPlay receiver, the /info answer. */

/* Copyright (C) 2026 Valentin Radu */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "plugins/carplay/calls/calls.h"
#include "plugins/carplay/airplay/session.h"
#include "core/contract/ram3_phone.h"

static struct bp* hid_device(unsigned uid, const char* name, const unsigned char* descriptor, unsigned n)
{
    struct bp* d = bp_dict();
    char id[16];
    snprintf(id, sizeof(id), "%x", uid);
    bp_set(d, "hidProductID", bp_int(1));
    bp_set(d, "hidVendorID", bp_int(2));
    bp_set(d, "hidCountryCode", bp_int(0));
    bp_set(d, "uuid", bp_str(id));
    bp_set(d, "name", bp_str(name));
    bp_set(d, "displayUUID", bp_str(MAIN_UUID));
    bp_set(d, "hidDescriptor", bp_data(descriptor, n));
    return d;
}

/* HID report descriptors as xcertplay's (AirPlayHid.kt): knob {buttons select / home / back, x, y, wheel}; media
 * (one byte: 1 play, 2 pause, 3 play/pause, 4 next, 5 previous, 6 ...); telephony (one byte) */
static const unsigned char KNOB_DESCRIPTOR[] = {
    0x05, 0x01, 0x09, 0x08, 0xa1, 0x01, 0x05, 0x09, 0x09, 0x01, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81,
    0x02, 0x05, 0x0c, 0x0a, 0x23, 0x02, 0x0a, 0x24, 0x02, 0x95, 0x02, 0x81, 0x02, 0x95, 0x05, 0x81, 0x01, 0x05, 0x01,
    0x09, 0x01, 0xa1, 0x00, 0x09, 0x30, 0x09, 0x31, 0x15, 0x81, 0x25, 0x7f, 0x75, 0x08, 0x95, 0x02, 0x81, 0x02, 0xc0,
    0x09, 0x38, 0x15, 0x81, 0x25, 0x7f, 0x75, 0x08, 0x95, 0x01, 0x81, 0x06, 0xc0};
static const unsigned char MEDIA_DESCRIPTOR[] = {
    0x05, 0x0c, 0x09, 0x01, 0xa1, 0x01, 0x15, 0x00, 0x25, 0x06, 0x05, 0x0c, 0x0a, 0x00, 0x00, 0x0a, 0xb0, 0x00, 0x0a,
    0xb1, 0x00, 0x0a, 0xcd, 0x00, 0x0a, 0xb5, 0x00, 0x0a, 0xb6, 0x00, 0x0a, 0x9e, 0x02, 0x75, 0x08, 0x95, 0x01, 0x81,
    0x00, 0xc0};
static const unsigned char PHONE_DESCRIPTOR[] = {
    0x05, 0x0b, 0x09, 0x07, 0xa1, 0x01, 0x15, 0x00, 0x25, 0x11, 0x05, 0x0b, 0x09, 0x00, 0x09, 0x20, 0x09, 0x21,
    0x09, 0x26, 0x09, 0x2f, 0x09, 0xb0, 0x09, 0xb1, 0x09, 0xb2, 0x09, 0xb3, 0x09, 0xb4, 0x09, 0xb5, 0x09, 0xb6,
    0x09, 0xb7, 0x09, 0xb8, 0x09, 0xb9, 0x09, 0xba, 0x09, 0xbb, 0x05, 0x07, 0x09, 0x2a, 0x75, 0x08, 0x95, 0x01,
    0x81, 0x00, 0xc0};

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

struct bp* info_plist(void)
{
    struct bp* d = bp_dict();
    struct bp *modes, *list, *disp, *area, *safe;
    const int w = g_opt.wireless;
    const unsigned long long mic = !g_opt.mic ? 0 : w ? F_W_MIC : F_MIC;
    const unsigned long long assistant = w ? F_W_ASSISTANT : F_ASSISTANT, navigation = w ? F_W_NAVIGATION : F_NAVIGATION;
    const int nad = !w && tel_mode();
    const unsigned long long nad_fmt = tel_nad_rate() == 16000 ? F_16K_MONO : F_8K_MONO;
    const unsigned long long phone = w ? F_W_PHONE : nad ? nad_fmt : F_PHONE;
    const unsigned long long phone_mic = !g_opt.mic ? 0 : nad ? nad_fmt : mic;
    bp_set(d, "sourceVersion", bp_str(SOURCE_VERSION));
    bp_set(d, "features", bp_uint(FEATURES));
    bp_set(d, "statusFlags", bp_int(4));
    bp_set(d, "model", bp_str("NBT"));
    bp_set(d, "manufacturer", bp_str("BMW"));
    bp_set(d, "deviceID", bp_str(DEVICE_ID));
    list = bp_set(d, "bluetoothIDs", bp_array());
    bp_add(list, bp_str(BT_ID));
    {
        char own[24];
        const int use = tel_mode() && access("/var/opt/hmi/data/rw/NbtAndroidAutoRT/carplay.no-car-btid", F_OK) != 0;
        int n = use ? file_read(RAM3_BT_OWN_ADDR, own, sizeof(own) - 1) : 0;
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
    bp_set(d, "name", bp_str("BMW NBT"));
    bp_set(d, "rightHandDrive", bp_bool(g_opt.right_hand_drive));  /* the dock on the driver's side */
    bp_set(d, "keepAliveLowPower", bp_bool(0));
    bp_set(d, "keepAliveSendStatsAsBody", bp_bool(0));
    modes = bp_set(d, "modes", bp_dict());
    list = bp_set(modes, "resources", bp_array());
    bp_add(list, resource(1));
    bp_add(list, resource(2));
    list = bp_set(modes, "appStates", bp_array());
    bp_add(list, app_state(2, "state", 0, 1));
    bp_add(list, app_state(1, "speechMode", -1, 0));
    bp_add(list, app_state(3, "state", 0, 1));
    if (g_opt.audio) {
        list = bp_set(d, "audioLatencies", bp_array());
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
        format(list, 100, "compatibility", assistant, mic);
        format(list, 101, "compatibility", navigation, 0);
        format(list, 100, "default", assistant, mic);
        format(list, 100, "alert", navigation, 0);
        format(list, 100, "media", F_MEDIA, 0);
        format(list, 100, "telephony", phone, phone_mic);
        format(list, 100, "speechRecognition", assistant, mic);
        format(list, 101, "default", navigation, 0);
        if (w)
            format(list, 102, "media", F_W_MEDIA_AAC, 0);
    }
    list = bp_set(d, "extendedFeatures", bp_array());
    bp_add(list, bp_str("vocoderInfo"));
    bp_add(list, bp_str("enhancedRequestCarUI"));
    list = bp_set(d, "displays", bp_array());
    disp = bp_add(list, bp_dict());
    bp_set(disp, "uuid", bp_str(MAIN_UUID));
    bp_set(disp, "type", bp_int(110));
    bp_set(disp, "maxFPS", bp_int(g_opt.fps));
    bp_set(disp, "widthPixels", bp_int(g_opt.width));
    bp_set(disp, "heightPixels", bp_int(g_opt.height));
    bp_set(disp, "widthPixelsMax", bp_int(g_opt.width));
    bp_set(disp, "heightPixelsMax", bp_int(g_opt.height));
    bp_set(disp, "widthPhysical", bp_int(g_opt.width_mm));
    bp_set(disp, "heightPhysical", bp_int(g_opt.height_mm));
    /* features: knobs (0x02), no touch; primary input: the knob (3; 1 = touch screen, 2 = touch pad: a guess from
     * Apple's AirPlay constants, xcertplay only uses 1) */
    bp_set(disp, "features", bp_int(0x02));
    bp_set(disp, "primaryInputDevice", bp_int(3));
    /* the initial UI and map appearance: automatic (0), so the iPhone follows setNightMode (see airplay_night_poll);
     * the keys ChairPlay sends, written here again */
    bp_set(disp, "uiAppearanceMode", bp_int(0));
    bp_set(disp, "uiAppearanceSetting", bp_int(0));
    bp_set(disp, "mapAppearanceMode", bp_int(0));
    bp_set(disp, "mapAppearanceSetting", bp_int(0));
    list = bp_set(disp, "viewAreas", bp_array());
    area = bp_add(list, bp_dict());
    {
        const int vh = g_opt.view_height > 0 && g_opt.view_height <= g_opt.height ? g_opt.view_height : g_opt.height;
        bp_set(area, "viewAreaIndex", bp_int(0));
        bp_set(area, "widthPixels", bp_int(g_opt.width));
        bp_set(area, "heightPixels", bp_int(vh));
        bp_set(area, "originXPixels", bp_int(0));
        bp_set(area, "originYPixels", bp_int(0));
        bp_set(area, "viewAreaTransitionControl", bp_int(0));
        bp_set(area, "viewAreaStatusBarEdge", bp_int(0));
        bp_set(area, "viewAreaSupportsFocusTransfer", bp_bool(0));
        if (g_opt.rounded) {   /* rounded corners: safe area over the visible view area */
            safe = bp_set(area, "safeArea", bp_dict());
            bp_set(safe, "widthPixels", bp_int(g_opt.width));
            bp_set(safe, "heightPixels", bp_int(vh));
            bp_set(safe, "originXPixels", bp_int(0));
            bp_set(safe, "originYPixels", bp_int(0));
            /* drawUIOutsideSafeArea=0 when the view area is shorter than the stream canvas (1280x480 inside 1280x720)
             * so all four corners round cleanly to black without wallpaper bleeding behind the dock */
            bp_set(safe, "drawUIOutsideSafeArea", bp_bool(vh == g_opt.height ? 1 : 0));
        }
    }
    bp_set(disp, "initialViewArea", bp_int(0));
    bp_set(disp, "adjacentViewAreas", bp_array());
    if (!g_opt.rounded)   /* square corners: the screen masks its own (see above) */
        bp_set(disp, "cornerMasks", bp_bool(1));
    say("airplay: /info corners: %s", g_opt.rounded ? "rounded (Prefer rounded corners)" : "square (cornerMasks)");
    list = bp_set(d, "hidDevices", bp_array());
    bp_add(list, hid_device(HID_KNOB, "BMW iDrive Controller", KNOB_DESCRIPTOR, sizeof(KNOB_DESCRIPTOR)));
    bp_add(list, hid_device(HID_MEDIA, "BMW Media Keys", MEDIA_DESCRIPTOR, sizeof(MEDIA_DESCRIPTOR)));
    bp_add(list, hid_device(HID_PHONE, "BMW Telephony", PHONE_DESCRIPTOR, sizeof(PHONE_DESCRIPTOR)));
    oem_icon(d);
    return d;
}
