/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the wireless relay connection and the wireless start. */

/* Copyright (C) 2026 Valentin Radu
 * (license and the section 7 permission for the head unit's libraries: NOTICE.md, "GPLv3 parts") */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/program.h"

#define RELAY_PORT 7100

struct relay_state g_relay = {-1, {0}, 0};

static int relay_write(void* ctx, const unsigned char* b, unsigned n)
{
    (void)ctx;
    return net_send(g_relay.s, b, (int)n) ? -1 : 0;
}

static int relay_read(void* ctx, unsigned char* b, unsigned n, unsigned ms)
{
    int r;
    (void)ctx;
    if (g_relay.pren) {
        r = (int)(g_relay.pren < n ? g_relay.pren : n);
        memcpy(b, g_relay.pre, (unsigned)r);
        memmove(g_relay.pre, g_relay.pre + r, g_relay.pren - (unsigned)r);
        g_relay.pren -= (unsigned)r;
        return r;
    }
    r = net_recv(g_relay.s, b, (int)n, (int)ms);
    return r == -2 ? 0 : r <= 0 ? -1 : r;
}

static const struct iap2_io RELAY_IO = {relay_write, relay_read, 0};

/* one text line from the relay, without its end; timeout_ms < 0: no limit. -1 = ended, too long, timed out */
static int relay_line(char* out, unsigned size, int timeout_ms)
{
    const long long until = ms_now() + timeout_ms;
    for (;;) {
        const unsigned char* nl = (const unsigned char*)memchr(g_relay.pre, '\n', g_relay.pren);
        int r;
        if (nl) {
            unsigned k = (unsigned)(nl - g_relay.pre);
            if (k >= size)
                return -1;
            memcpy(out, g_relay.pre, k);
            out[k] = 0;
            if (k && out[k - 1] == '\r')
                out[k - 1] = 0;
            memmove(g_relay.pre, nl + 1, g_relay.pren - k - 1);
            g_relay.pren -= k + 1;
            return 0;
        }
        if (g_relay.pren == sizeof(g_relay.pre) || g_stop || usb_gone() || (timeout_ms >= 0 && ms_now() > until))
            return -1;
        r = net_recv(g_relay.s, g_relay.pre + g_relay.pren, (int)(sizeof(g_relay.pre) - g_relay.pren), 1000);
        if (r == -2)
            continue;
        if (r <= 0)
            return -1;
        g_relay.pren += (unsigned)r;
    }
}

static int relay_printf(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static int relay_printf(const char* fmt, ...)
{
    char b[512];
    va_list a;
    int n;
    va_start(a, fmt);
    n = vsnprintf(b, sizeof(b), fmt, a);
    va_end(a);
    return n < 0 || n >= (int)sizeof(b) ? -1 : net_send(g_relay.s, b, n);
}

static int parse_mac(const char* s, unsigned char m[6])
{
    unsigned v[6], i;
    if (sscanf(s, "%x:%x:%x:%x:%x:%x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6)
        return -1;
    for (i = 0; i < 6; ++i)
        m[i] = (unsigned char)v[i];
    return 0;
}

static char board_ssid[64], board_psk[80], relay_text[256];   /* cp keeps pointers to the first two */

/* the relay's connection and its greeting: 0 = there, 1 = not */
static int relay_accept(void)
{
    struct net_addr peer;
    char text[80];
    int ls, c = -1;
    unsigned short bound = 0;
    ls = net_tcp_listen(RELAY_PORT, &bound);
    if (ls < 0) {
        say("wireless: port %u not available", RELAY_PORT);
        cp_fail(CP_R_RELAY_FAIL);
        return 1;
    }
    say("wireless: waiting for the bridge board's relay on port %u", bound);
    cp_step(STEP_BOARD, "Wireless: waiting for the bridge board");
    while (!g_stop && !usb_gone()) {
        c = net_accept(ls, &peer, 1000);
        if (c >= 0)
            break;
        if (c == -1)
            sleep_ms(500);
    }
    net_close(ls);
    if (c < 0)
        return 1;
    g_relay.s = c;
    say("wireless: relay from %s", net_text(&peer, text, sizeof(text)));
    if (relay_line(relay_text, sizeof(relay_text), 10000) || strncmp(relay_text, "nbt-bridge 1", 12)) {
        say("wireless: not the relay");
        cp_fail(CP_R_RELAY_FAIL);
        return 1;
    }
    return 0;
}

/* the board's lines up to "end": 0 = complete, 1 = not */
static int read_board(struct iap2_carplay* cp, unsigned char bt[6])
{
    unsigned char check[6];
    int have_bt = 0;
    char* line = relay_text;
    cp->channel = 36;
    cp->security = 2;
    while (!relay_line(line, sizeof(relay_text), 10000) && strcmp(line, "end")) {
        const char* v = strchr(line, ' ');
        if (!v)
            continue;
        ++v;
        if (!strncmp(line, "bt ", 3) && !parse_mac(v, bt)) {
            have_bt = 1;
            snprintf(g_opt.bt_id, sizeof(g_opt.bt_id), "%s", v);
        } else if (!strncmp(line, "bssid ", 6) && !parse_mac(v, check))
            snprintf(g_opt.device_id, sizeof(g_opt.device_id), "%s", v);
        else if (!strncmp(line, "ssid ", 5))
            snprintf(board_ssid, sizeof(board_ssid), "%s", v);
        else if (!strncmp(line, "psk ", 4))
            snprintf(board_psk, sizeof(board_psk), "%s", v);
        else if (!strncmp(line, "channel ", 8))
            cp->channel = (unsigned)atoi(v);
        else if (!strncmp(line, "security ", 9))
            cp->security = (unsigned)atoi(v);
    }
    if (strcmp(line, "end") || !have_bt || !board_ssid[0] || !g_opt.device_id[0]) {
        say("wireless: the relay's lines are incomplete");
        cp_fail(CP_R_RELAY_FAIL);
        return 1;
    }
    return 0;
}

static void use_board(struct iap2_carplay* cp, const unsigned char bt[6])
{
    memcpy(cp->bt_mac, bt, 6);
    cp->wireless = 1;
    cp->ssid = board_ssid;
    cp->passphrase = board_psk;
    cp->mac = g_opt.device_id;
    airplay_wireless(cp);
    cp_step(STEP_BOARD_READY, "Wireless: bridge board ready (Wi-Fi \"%s\")", board_ssid);
    cp_step(STEP_WAIT_PHONE, "Wireless: waiting for the iPhone over Bluetooth");
    say("wireless: board Bluetooth %s, Wi-Fi \"%s\" (%s), channel %u", g_opt.bt_id, board_ssid, g_opt.device_id,
        cp->channel);
}

/* our lines to the relay, then the wait for its "iap2" line, which is logged: 0 = an iPhone came, 1 = not */
static int announce_and_wait(const struct iap2_carplay* cp, unsigned long long f)
{
    if (relay_printf("deviceid %s\nfeatures 0x%x,0x%x\npk %s\npi %s\nsrcvers %s\nmodel NBT\nname BMW NBT\n"
                     "address %s\nport %u\nend\n",
                     g_opt.device_id, (unsigned)(f & 0xffffffffu), (unsigned)(f >> 32), cp->public_key,
                     airplay_pairing_id(), cp->source_version, cp->address, cp->port)) {
        say("wireless: our lines could not be sent to the relay");
        cp_fail(CP_R_RELAY_FAIL);
        return 1;
    }
    g_relay_up = 1;
    do {
        if (relay_line(relay_text, sizeof(relay_text), -1)) {
            say("wireless: the relay ended before an iPhone came");
            cp_fail(CP_R_RELAY_ENDED);
            return 1;
        }
    } while (strncmp(relay_text, "iap2", 4));
    say("wireless: iPhone %s over Bluetooth", relay_text + 4);
    return 0;
}

/* iAP2 over the relay, then the AirPlay session over Wi-Fi until the end: 0 = it came */
static int run_phone(struct iap2_carplay* cp)
{
    long long until;
    cp_step(STEP_PHONE_BT, "Wireless: iPhone on Bluetooth");
    if (iap2_run(&RELAY_IO, cp, IAP2_BLUETOOTH) && !airplay_sessions()) {
        cp_fail(CP_R_IAP2_BT_FAIL);
        return 1;
    }
    until = ms_now() + 30000;   /* the iPhone on its way over Wi-Fi */
    while (!g_stop && !usb_gone() && !airplay_sessions() && ms_now() < until)
        sleep_ms(200);
    if (!airplay_sessions()) {
        say("wireless: the iPhone did not come over Wi-Fi");
        cp_fail(CP_R_AIRPLAY_NO_CONNECTION);
        return 1;
    }
    while (!g_stop && !usb_gone())   /* watch() ends us after the AirPlay session */
        sleep_ms(200);
    return 0;
}

int wireless(struct iap2_carplay* cp)
{
    unsigned char bt[6];
    const unsigned long long f = airplay_features();
    if (relay_accept() || read_board(cp, bt))
        return 1;
    use_board(cp, bt);
    if (announce_and_wait(cp, f))
        return 1;
    return run_phone(cp);
}
