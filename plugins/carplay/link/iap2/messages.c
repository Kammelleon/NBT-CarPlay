/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: iAP2: dispatch of the iPhone's control messages. */

/* Copyright (C) 2026 Valentin Radu */
#include <pthread.h>
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/link/iap2/session.h"

static pthread_mutex_t g_chip = PTHREAD_MUTEX_INITIALIZER;   /* one chip, several links */

static void identification_rejected(struct link* l, const unsigned char* p, unsigned n)
{
    unsigned a = 0;
    say("%s: identification REJECTED", l->name);
    while (a + 4 <= n) {
        const unsigned k = get16(p + a);
        say("%s:   parameter %u", l->name, get16(p + a + 2));
        if (k < 4)
            break;
        a += k;
    }
    if (!l->basic) {   /* once more without the cluster's messages: no cluster phone lists */
        l->basic = 1;
        say("%s: identification again without the recent calls / call control messages", l->name);
        send_identification(l);
        return;
    }
    l->failed = 1;
    end_reason(l, CP_R_IAP2_IDENT_REJECTED);
}

/* out: the caller's message buffer (1400 bytes) */
static void send_certificate(struct link* l, unsigned char* out)
{
    const unsigned char* cert;
    unsigned cn, at;
    int r;
    pthread_mutex_lock(&g_chip);
    r = acp_cert(&cert, &cn);
    pthread_mutex_unlock(&g_chip);
    if (r) {
        say("%s: authentication: no certificate from the chip: the link is given up", l->name);
        end_reason(l, CP_R_ACP_FAIL);
        l->failed = 1;
        return;
    }
    at = prm(out, 0, 0, cert, cn);
    csm_send(l, 0xaa01, out, at);
}

/* out, sig: the caller's buffers (1400 and 128 bytes) */
static void send_signature(struct link* l, const unsigned char* p, unsigned n, unsigned char* out, unsigned char* sig)
{
    unsigned at, len, sl;
    const unsigned char* v;
    int r = -1;
    v = prm_find(p, n, 0, &len);
    if (v) {
        pthread_mutex_lock(&g_chip);
        r = acp_sign(v, len, sig, &sl);
        pthread_mutex_unlock(&g_chip);
    }
    if (r) {
        say("%s: authentication: %s: the link is given up", l->name,
            v ? "no signature from the chip" : "the iPhone's request has no challenge");
        end_reason(l, CP_R_ACP_FAIL);
        l->failed = 1;
        return;
    }
    at = prm(out, 0, 0, sig, sl);
    csm_send(l, 0xaa03, out, at);
}

static void carplay_availability(struct link* l, const unsigned char* p, unsigned n)
{
    unsigned len, l2;
    const unsigned char *v, *a;
    if ((v = prm_find(p, n, 0, &len)) != 0 && (a = prm_find(v, len, 0, &l2)) != 0 && l2) {
        say("%s: CarPlay available over USB: %s", l->name, a[0] ? "yes" : "no");
        if (!a[0] && !l->cp->wireless)   /* diagnostic: the start is sent whatever the iPhone says here */
            say("%s: the iPhone says CarPlay is not available over USB: CarPlayStartSession is sent all the same",
                l->name);
    }
    if ((v = prm_find(p, n, 1, &len)) != 0 && (a = prm_find(v, len, 0, &l2)) != 0 && l2)
        say("%s: CarPlay available over Wi-Fi: %s", l->name, a[0] ? "yes" : "no");
    carplay_start(l);
}

/* every message other than identification and authentication (no check that authentication is done): CarPlay,
 * Wi-Fi, guidance, media, calls and lists */
static void on_session_message(struct link* l, unsigned id, const unsigned char* p, unsigned n)
{
    unsigned len;
    const unsigned char* v;
    switch (id) {
    case 0x5201:   /* route guidance for the instrument cluster (JayJay3071): nav.state for nbt_cluster */
        route_guidance(p, n);
        break;
    case 0x5202:
        manoeuvre(p, n);
        break;
    case 0x5204:
        lane_guidance(p, n);
        break;
    case 0x4300:
        carplay_availability(l, p, n);
        break;
    case 0x5702:   /* RequestAccessoryWiFiConfigurationInformation */
        if (!l->cp->wireless || l->wifi_sent >= 5)
            break;
        ++l->wifi_sent;
        wifi_configuration(l);
        break;
    case 0x4e0d:
        v = prm_find(p, n, 0, &len);
        say("%s: wireless CarPlay %savailable", l->name, v && len && v[0] ? "" : "not ");
        break;
    case 0x4e0e:   /* DeviceTransportIdentifierNotification: the Wi-Fi once more, as xcertplay */
        if (!l->cp->wireless || l->wifi_after >= 2)
            break;
        ++l->wifi_after;
        wifi_configuration(l);
        break;
    case 0x5001:
        now_playing(l, p, n);
        break;
    case 0x4155:
        call_state(l, p, n);
        break;
    case 0x4158:
        communications(l, p, n);
        break;
    case 0x4171:
        lists(l, p, n);
        break;
    default:
        break;
    }
}

void on_message(struct link* l, unsigned id, const unsigned char* p, unsigned n)
{
    unsigned char out[1400], sig[128];
    if (id != 0x5001 && id != 0xae01 && id != 0x5201 && id != 0x5202 && id != 0x5204)
        say("%s: <- %04x (%u bytes)", l->name, id, n + 6);
    switch (id) {
    case 0x1d00:
        send_identification(l);
        break;
    case 0x1d02:
        say("%s: identification accepted", l->name);
        l->identified = 1;
        cp_phase(PH_IAP2_IDENT);
        break;
    case 0x1d03:
        identification_rejected(l, p, n);
        break;
    case 0xaa00:
        send_certificate(l, out);
        break;
    case 0xaa02:
        send_signature(l, p, n, out, sig);
        break;
    case 0xaa04:
        say("%s: authentication FAILED", l->name);
        end_reason(l, CP_R_IAP2_AUTH_FAIL);
        l->failed = 1;
        break;
    case 0xaa05:
        say("%s: authentication succeeded", l->name);
        l->authenticated = 1;
        cp_phase(PH_IAP2_AUTH);
        if (!l->started)
            start_control(l);
        break;
    default:
        on_session_message(l, id, p, n);
        break;
    }
}
