/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* an Android phone on USB: its answer to the accessory switch and the USB reset */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "plugins/android-auto/launch/android_usb.h"
#include "core/supervisor/child.h"
#include "core/base/clock.h"
#include "core/supervisor/phone_usb.h"

/* 1 if the file contains token on one of its lines */
int android_log_has(const char* path, const char* token)
{
    FILE* f = fopen(path, "r");
    char l[256];
    int hit = 0;
    if (!f)
        return 0;
    while (!hit && fgets(l, sizeof(l), f))
        hit = strstr(l, token) != 0;
    fclose(f);
    return hit;
}

/* USB reset of the phone through oneplus_native --reset (see oneplus_aoa.c); log of the last one in reset.log */
void reset_phone(int bus, int device, int type, int n)
{
    char bus_text[16], device_text[16];
    char* args[] = {"./oneplus_native", "--reset", bus_text, device_text, 0};
    Child c;
    long long limit;
    snprintf(bus_text, sizeof(bus_text), "%d", bus);
    snprintf(device_text, sizeof(device_text), "%d", device);
    if (type == PHONE_ACCESSORY)
        setenv("NBT_RESET_AOA", "1", 1);
    else {
        char id[16];
        snprintf(id, sizeof(id), "%04x:%04x", found_v, found_p);
        setenv("NBT_PHONE_ID", id, 1);
        unsetenv("NBT_RESET_AOA");
    }
    if (n)
        printf("native_service: failed attempt, USB reset %d of 3 (bus %d device %d)\n", n, bus, device);
    else   /* a new connection for a setting (reconnect) */
        printf("native_service: USB reset for a new connection (bus %d device %d)\n", bus, device);
    c = child_spawn(args, 0, "reset.log");
    limit = clock_ms() + 10000;
    while (child_alive(&c) && clock_ms() < limit)
        usleep(100000);
    child_end(&c);
    unsetenv("NBT_RESET_AOA");
}
