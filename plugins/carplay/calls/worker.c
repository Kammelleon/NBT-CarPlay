/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the worker thread of the call mode */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/calls/telephony.h"

/* the controller's TEL key, or the PHONE key without a call (nbt_knob writes TEL_UI): CarPlay's Phone app instead of
 * iDrive's Telephone menu, which has no phone in this mode */
#define TEL_UI RAM3_CP_UI

#define TEL_URL_FILE "/var/opt/hmi/data/rw/NbtAndroidAutoRT/carplay.tel-url"

static void ui_if_asked(void)
{
    char url[96] = "mobilephone:";
    char b[96];
    int n;
    if (access(TEL_UI, F_OK) != 0)
        return;
    unlink(TEL_UI);
    n = file_read(TEL_URL_FILE, b, sizeof(b) - 1);
    if (n > 0) {
        b[n] = 0;
        b[strcspn(b, "\r\n")] = 0;
        if (b[0])
            snprintf(url, sizeof(url), "%s", b);
    }
    if (!airplay_connected()) {
        say("tel: Phone app asked, but no CarPlay session");
        return;
    }
    airplay_request_ui(url);
    say("tel: TEL / PHONE key: the iPhone asked for %s (requestUI; CAR-INPUT tel-key-url)", url);
}

void* calls_worker(void* arg)
{
    long long next_refresh = 0;
    (void)arg;
    int foreign = 0;
    while (!calls_quit) {
        int a;
        const int f = access(TEL_FOREIGN, F_OK) == 0;
        pthread_mutex_lock(&calls_mutex);
        if (f != foreign) {   /* the foreign guard: everything down at once, nothing up while it lasts */
            foreign = f;
            calls_add(callplan_foreign(&calls_plan, f), f ? "a foreign telephone connection" : "the foreign connection gone");
        }
        calls_add(callplan_tick(&calls_plan, tel_mic_down(), calls_now32()), "tick");
        a = calls_pending;
        calls_pending = 0;
        pthread_mutex_unlock(&calls_mutex);
        if (calls_call.dead && (calls_call.out || calls_call.in)) {   /* a NAD link died while up */
            calls_call.dead = 0;
            pthread_mutex_lock(&calls_mutex);
            calls_add(callplan_failed(&calls_plan, CP_PATH_CALL), "a NAD link is dead");
            a |= calls_pending;
            calls_pending = 0;
            pthread_mutex_unlock(&calls_mutex);
        }
        if (calls_ring.dead && calls_ring.h) {   /* the ring stream died while up */
            calls_ring.dead = 0;
            pthread_mutex_lock(&calls_mutex);
            calls_add(callplan_failed(&calls_plan, CP_PATH_RING), "ring stream dead");
            a |= calls_pending;
            calls_pending = 0;
            pthread_mutex_unlock(&calls_mutex);
        }
        if (a & CPA_SHOW) {   /* ringing: CarPlay on screen if it is hidden (the plugin's show request, no key to iDrive) */
            if (access(RAM3_HIDDEN, F_OK) == 0) {
                /* "call": the plugin goes back to the screen it came from once the call is over, unless the driver
                 * chose another one meanwhile */
                flag_set(RAM3_SHOW, "call\n");
                say("tel: ringing: CarPlay to the front (back to the screen before when the call is over)");
            }
        }
        if (a & CPA_RING_DOWN)
            calls_ring_down();
        if (a & CPA_CALL_DOWN)
            calls_down();
        if (a & CPA_RING_UP) {
            const int r = calls_ring_up();
            if (r < 0) {
                calls_ring_down();
                pthread_mutex_lock(&calls_mutex);
                calls_add(callplan_failed(&calls_plan, CP_PATH_RING), "ring path failed");
                pthread_mutex_unlock(&calls_mutex);
            }
        }
        if (a & CPA_CALL_UP) {
            const int r = calls_up();
            if (r < 0) {
                calls_down();
                pthread_mutex_lock(&calls_mutex);
                calls_add(callplan_failed(&calls_plan, CP_PATH_CALL), "call path failed");
                pthread_mutex_unlock(&calls_mutex);
            }
        }
        ui_if_asked();
        if (calls_want_text[0] && ms_now() >= next_refresh) {   /* the want stays fresh for nbt_knob */
            char w[sizeof(calls_want_text)];
            memcpy(w, calls_want_text, sizeof(w));
            next_refresh = ms_now() + 1000;
            calls_want_at = 0;
            calls_want(w);
        }
        sleep_ms(20);
    }
    return 0;
}
