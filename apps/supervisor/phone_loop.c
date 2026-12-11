/* the loop over the phones: the gate, no phone, the USB reset, the switch to accessory mode */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include "apps/supervisor/phone_loop.h"
#include "plugins/android-auto/launch/android_session.h"
#include "plugins/android-auto/launch/android_usb.h"
#include "plugins/carplay/launch/carplay_session.h"
#include "core/supervisor/child.h"
#include "core/base/clock.h"
#include "core/supervisor/phone_ignored.h"
#include "core/supervisor/phone_usb.h"
#include "core/supervisor/runtime.h"
#include "core/supervisor/status.h"
#include "core/supervisor/stop.h"

/* optional HMI gate (gate.mode): the phone is only touched after the Android Auto page was opened, which
 * creates the request file (apps/hmi-plugin/aa_entry_plugin.cpp) */
static int handle_closed_gate(Service* s)
{
    if (!((s->gate || access(GATE_FILE, F_OK) == 0) && access(HMI_REQUEST_FILE, F_OK)))
        return 0;
    find_phone(&s->bus, &s->device);
    status_report("waiting_for_hmi", s->session);
    sleep(1);
    return 1;
}

/* no single phone: the counts of a phone that is really gone start again */
static void handle_no_single_phone(Service* s)
{
    s->attempts = 0;
    /* gone for more than 10 s: really unplugged (a USB reset of ours only makes it vanish for a moment) */
    if (!s->absent_since)
        s->absent_since = clock_ms();
    if (clock_ms() - s->absent_since > 10000) {
        s->resets = 0;
        /* manual connection: the press on "Use ..." was for that phone; the next one waits for another */
        if (access(GATE_FILE, F_OK) == 0 && unlink(HMI_REQUEST_FILE) == 0)
            printf("[native] phone gone: the HMI request is used up\n");
    }
    status_report(g_phone_present ? "several_devices" : "waiting_for_phone", s->session);
    sleep(1);
}

/* after a failed attempt the phone's USB port is reset (like pulling the cable) and tried again; "Reconnect
 * the phone" only after 3 resets in a row; a real unplug (> 10 s) or a good session restarts the count */
static void retry_phone(Service* s)
{
    if (s->resets >= 3) {
        status_report("replug_required", s->session);
        sleep(2);
        return;
    }
    ++s->resets;
    status_report("connecting", s->session);
    reset_phone(s->bus, s->device, s->type, s->resets);
    s->attempts = 0;
    sleep(3);
}

/* what the phone loop does after a step: go on with this phone, try again from the top, or stop */
enum { LOOP_ON, LOOP_NEXT, LOOP_STOP };

/* switch a normal-mode phone to accessory mode; it then reappears as 18d1:2d00/2d01 */
static int switch_to_accessory(Service* s)
{
    Child sw;
    char* args[] = {"./oneplus_native", "--switch-aa", s->bus_text, s->device_text, 0};
    char id[16];
    status_report("connecting", s->session);
    status_step("Android phone found: switching to Android Auto");
    snprintf(id, sizeof(id), "%04x:%04x", found_v, found_p);
    setenv("NBT_PHONE_ID", id, 1);
    snprintf(s->bus_text, sizeof(s->bus_text), "%d", s->bus);
    snprintf(s->device_text, sizeof(s->device_text), "%d", s->device);
    sw = child_spawn(args, 0, "switch.log");
    while (!stopping && child_alive(&sw))
        usleep(100000);
    child_end(&sw);
    if (stopping)
        return LOOP_STOP;
    /* no AOA answer: not an Android phone (USB stick, other device), left alone until it is unplugged */
    if (!android_log_has("switch.log", "AOA_PROTOCOL_OK")) {
        ignore_dev(s->bus, s->device, found_v, found_p);
        status_report("unsupported_device", s->session);
        sleep(1);
        return LOOP_NEXT;
    }
    sleep(1);
    if (find_phone(&s->bus, &s->device) != PHONE_ACCESSORY) {
        ++s->attempts;
        return LOOP_NEXT;
    }
    return LOOP_ON;
}

/* one phone after the other until the service is stopped or accessory_window ended */
void phone_loop(Service* s)
{
    while (!stopping && child_alive(&s->lease)) {
        if (handle_closed_gate(s))
            continue;
        s->type = find_phone(&s->bus, &s->device);
        if (!s->type) {
            handle_no_single_phone(s);
            continue;
        }
        s->absent_since = 0;
        if (s->type == PHONE_CARPLAY || s->type == PHONE_BRIDGE) {
            carplay_session(s);
            continue;
        }
        if (s->attempts > 0) {
            retry_phone(s);
            continue;
        }

        if (s->type == PHONE_NORMAL) {
            const int next = switch_to_accessory(s);
            if (next == LOOP_STOP)
                break;
            if (next == LOOP_NEXT)
                continue;
        }
        android_session(s);
    }
}
