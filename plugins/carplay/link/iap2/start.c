/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: iAP2: identification, control start-up and the CarPlay start. */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/link/iap2/session.h"

static const unsigned short PHONE_SENT[] = {0x4170, 0x4172, 0x415a, 0x415c};
#define PHONE_TAKEN 0x4171

/* parameters 6 and 7: the message IDs we send and those we take */
static unsigned message_lists(const struct link* l, int wl, unsigned char* b, unsigned at)
{
    static const unsigned short sent[] = {0x5000, 0x5002, 0x5200, 0x5203, 0xae00, 0xae02, 0x4157, 0x4159,
                                          0x4154, 0x4156, 0xae03, 0x4301, 0x6800, 0x6802, 0x6803};
    static const unsigned short sent_wireless[] = {0x5000, 0x5002, 0x5200, 0x5203, 0xae00, 0xae02, 0x4157, 0x4159,
                                                   0x4154, 0x4156, 0x4301, 0x6800, 0x6802, 0x6803, 0x5703};
    /* 5204 = lanes; Keep the 3 wireless-only messages (4e0d, 4e0e, 5702) at the end for the "!wl" slice below */
    static const unsigned short taken[] = {0xea00, 0xea01, 0x5001, 0x5201, 0x5202, 0x5204, 0xae01, 0x4158, 0x4155,
                                           0x4300, 0x6801, 0x4e0d, 0x4e0e, 0x5702};
    unsigned short s[40], t[40];
    unsigned sn = 0, tn = 0, i;
    const unsigned short* base = wl ? sent_wireless : sent;
    const unsigned bn = wl ? sizeof(sent_wireless) / sizeof(sent_wireless[0]) : sizeof(sent) / sizeof(sent[0]);
    for (i = 0; i < bn; ++i)
        s[sn++] = base[i];
    for (i = 0; i < sizeof(taken) / sizeof(taken[0]) - (wl ? 0 : 3); ++i)
        t[tn++] = taken[i];
    if (!l->basic) {
        for (i = 0; i < sizeof(PHONE_SENT) / sizeof(PHONE_SENT[0]); ++i)
            s[sn++] = PHONE_SENT[i];
        t[tn++] = PHONE_TAKEN;
    }
    at = prm_u16s(b, at, 6, s, sn);
    at = prm_u16s(b, at, 7, t, tn);
    return at;
}

/* parameter 16 (USB host transport) or 17 (Bluetooth transport); g: the caller's group buffer */
static unsigned transport_component(const struct iap2_carplay* cp, int wl, unsigned char* b, unsigned at,
                                    unsigned char* g)
{
    unsigned gn;
    if (!wl) {
        gn = prm_u16(g, 0, 0, 0);
        gn = prm_str(g, gn, 1, "USBHostTransport");
        gn = prm(g, gn, 2, 0, 0);
        gn = prm_u8(g, gn, 3, cp->ncm_interface);
        gn = prm(g, gn, 4, 0, 0);
        at = prm(b, at, 16, g, gn);
    } else {
        gn = prm_u16(g, 0, 0, 0);
        gn = prm_str(g, gn, 1, "blue");
        gn = prm(g, gn, 2, 0, 0);
        gn = prm(g, gn, 3, cp->bt_mac, 6);
        gn = prm_str(g, gn, 4, "blue");
        gn = prm(g, gn, 5, 0, 0);
        at = prm(b, at, 17, g, gn);
    }
    return at;
}

/* parameter 30: the route guidance display component */
static unsigned cluster_component(const struct iap2_carplay* cp, unsigned char* b, unsigned at, unsigned char* g)
{
    unsigned gn;
    gn = prm_u16(g, 0, 0, ROUTE_GUIDANCE_ID(cp));
    gn = prm_str(g, gn, 1, "Instrument Cluster");
    gn = prm_u16(g, gn, 2, 64);
    gn = prm_u16(g, gn, 3, 64);
    gn = prm_u16(g, gn, 4, 64);
    gn = prm_u16(g, gn, 5, 64);
    gn = prm_u16(g, gn, 6, 8);
    gn = prm_u16(g, gn, 7, 64);   /* lane guidance: description length, storage */
    gn = prm_u16(g, gn, 8, 8);
    return prm(b, at, 30, g, gn);
}

/* parameter 24: the wireless CarPlay transport (the board's Wi-Fi) */
static unsigned wifi_component(const struct iap2_carplay* cp, unsigned char* b, unsigned at, unsigned char* g)
{
    unsigned gn;
    gn = prm_u16(g, 0, 0, 1);
    gn = prm_str(g, gn, 1, cp->ssid);
    gn = prm(g, gn, 2, 0, 0);
    gn = prm_u16(g, gn, 3, 1);
    gn = prm(g, gn, 4, 0, 0);
    gn = prm(g, gn, 5, 0, 0);
    return prm(b, at, 24, g, gn);
}

int send_identification(struct link* l)
{
    const struct iap2_carplay* cp = l->cp;
    const int wl = cp->wireless;
    unsigned char b[2048], g[256];
    unsigned at = 0, gn;
    at = prm_str(b, at, 0, "BMW NBT");
    at = prm_str(b, at, 1, "NBT");
    at = prm_str(b, at, 2, "BMW");
    at = prm_str(b, at, 3, "nbt-android-auto");
    at = prm_str(b, at, 4, "1.0");
    at = prm_str(b, at, 5, "1.0");
    at = message_lists(l, wl, b, at);
    at = prm_u8(b, at, 8, wl ? 0 : 2);
    at = prm_u16(b, at, 9, 20);
    gn = prm_u8(g, 0, 0, 1);
    gn = prm_str(g, gn, 1, "com.nbtaa.carplay");
    gn = prm_u8(g, gn, 2, 0);
    at = prm(b, at, 10, g, gn);
    at = prm_str(b, at, 12, "en");
    at = prm_str(b, at, 13, "en");
    at = transport_component(cp, wl, b, at, g);
    gn = prm_u16(g, 0, 0, 0);
    gn = prm_str(g, gn, 1, "Media Playback Remote");
    gn = prm_u8(g, gn, 2, 1);
    at = prm(b, at, 18, g, gn);
    at = cluster_component(cp, b, at, g);
    /* the car's own Bluetooth is not named here: the iPhone keeps it as a device of its own, apart from the CarPlay
     * car */
    if (wl)
        at = wifi_component(cp, b, at, g);
    return csm_send(l, 0x1d01, b, at);
}

static const unsigned char MEDIA_REMOTE[] = {0x05, 0x0c, 0x09, 0x01, 0xa1, 0x01, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01,
                                             0x95, 0x04, 0x09, 0xb0, 0x09, 0xb1, 0x09, 0xb5, 0x09, 0xb6, 0x81, 0x02,
                                             0x75, 0x04, 0x95, 0x01, 0x81, 0x03, 0xc0};

void start_lists(struct link* l)
{
    unsigned char b[160], g[64];
    unsigned at, gn, i;
    for (gn = 0, i = 0; i <= 9; ++i)
        gn = prm(g, gn, i, 0, 0);
    at = prm(b, 0, 1, g, gn);
    at = prm_u16(b, at, 3, 25);
    at = prm_u8(b, at, 4, 1);
    for (gn = 0, i = 0; i <= 5; ++i)
        gn = prm(g, gn, i, 0, 0);
    at = prm(b, at, 6, g, gn);
    at = prm_u16(b, at, 8, 0);
    csm_send(l, 0x4170, b, at);
}

/* after authentication: power (wired), subscriptions, the HID media remote (as xcertplay's control clients) */
void start_control(struct link* l)
{
    unsigned char b[512], g[64];
    unsigned at, gn;
    if (!l->cp->wireless) {
        at = prm_u16(b, 0, 0, 1000);   /* 1000 mA for the iPhone */
        at = prm_u8(b, at, 1, 1);      /* charging */
        csm_send(l, 0xae03, b, at);
    }
    gn = prm(g, 0, 1, 0, 0);       /* NowPlaying: title, duration, album, artist, artwork id */
    gn = prm(g, gn, 4, 0, 0);
    gn = prm(g, gn, 6, 0, 0);
    gn = prm(g, gn, 12, 0, 0);
    gn = prm(g, gn, 26, 0, 0);
    at = prm(b, 0, 0, g, gn);
    gn = prm(g, 0, 0, 0, 0);       /* playback: status, elapsed, queue index, queue count, app name */
    gn = prm(g, gn, 1, 0, 0);
    gn = prm(g, gn, 2, 0, 0);
    gn = prm(g, gn, 3, 0, 0);
    gn = prm(g, gn, 7, 0, 0);
    at = prm(b, at, 1, g, gn);
    csm_send(l, 0x5000, b, at);
    at = prm_u16(b, 0, 0, ROUTE_GUIDANCE_ID(l->cp));   /* route guidance for the display named in the identification */
    csm_send(l, 0x5200, b, at);
    at = prm(b, 0, 4, 0, 0);
    at = prm(b, at, 5, 0, 0);
    at = prm(b, at, 6, 0, 0);
    csm_send(l, 0xae00, b, at);
    at = prm(b, 0, 0, 0, 0);
    at = prm(b, at, 4, 0, 0);
    at = prm(b, at, 5, 0, 0);
    csm_send(l, 0x4157, b, at);
    at = prm(b, 0, 0, 0, 0);
    at = prm(b, at, 1, 0, 0);
    at = prm(b, at, 2, 0, 0);
    at = prm(b, at, 3, 0, 0);
    at = prm(b, at, 4, 0, 0);
    at = prm(b, at, 11, 0, 0);
    csm_send(l, 0x4154, b, at);
    if (!l->basic) {
        start_lists(l);
        l->lists_at = ms_now() + 10000;
    }
    at = prm_u16(b, 0, 0, 0);
    at = prm_u16(b, at, 1, 2);
    at = prm_u16(b, at, 2, 1);
    at = prm(b, at, 4, MEDIA_REMOTE, sizeof(MEDIA_REMOTE));
    csm_send(l, 0x6800, b, at);
    l->started = 1;
}

/* AccessoryWiFiConfigurationInformation (5703): SSID, passphrase, security, channel (no BSSID) */
void wifi_configuration(struct link* l)
{
    const struct iap2_carplay* cp = l->cp;
    unsigned char b[256];
    unsigned at = prm_str(b, 0, 1, cp->ssid);
    at = prm_str(b, at, 2, cp->passphrase);
    at = prm_u8(b, at, 3, cp->security);
    at = prm_u8(b, at, 4, cp->channel);
    say("%s: Wi-Fi \"%s\", channel %u, security %u", l->name, cp->ssid, cp->channel, cp->security);
    csm_send(l, 0x5703, b, at);
}

void carplay_start(struct link* l)
{
    unsigned char b[512], g[256];
    unsigned at, gn;
    const struct iap2_carplay* cp = l->cp;
    if (cp->wireless) {
        gn = prm_str(g, 0, 0, cp->ssid);
        gn = prm_str(g, gn, 1, cp->passphrase);
        gn = prm_u8(g, gn, 2, cp->channel);
        gn = prm_str(g, gn, 3, cp->address);
        gn = prm_u8(g, gn, 4, cp->security);
        at = prm(b, 0, 1, g, gn);
    } else {
        gn = prm_str(g, 0, 0, cp->address);
        at = prm(b, 0, 0, g, gn);
    }
    at = prm_u32(b, at, 2, cp->port);
    at = prm_str(b, at, 3, cp->mac);
    at = prm_str(b, at, 4, cp->public_key);
    at = prm_str(b, at, 5, cp->source_version);
    say("%s: CarPlayStartSession: [%s]:%u, %s%s", l->name, cp->address, cp->port, cp->mac,
        cp->wireless ? ", over Wi-Fi" : "");
    csm_send(l, 0x4301, b, at);
    l->carplay_sent++;
    cp_phase(PH_CARPLAY_START);
    cp_reached(STOP_IAP2);
    cp_step(STEP_WIFI, cp->wireless ? "Wireless: iPhone joining the Wi-Fi" : "CarPlay: waiting for the iPhone to connect");
}
