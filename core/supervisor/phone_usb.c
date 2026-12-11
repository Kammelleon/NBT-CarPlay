/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* the phone on USB: the one candidate among the devices the usb tool lists */
#include <stdio.h>

#include "core/supervisor/phone_ignored.h"
#include "core/supervisor/phone_usb.h"
#include "core/supervisor/status.h"

/* CarPlay mode (docs/CARPLAY.md): with nbt_carplay in the runtime directory, decoder mode and no carplay.off, an
 * Apple device is a candidate too */
int g_carplay;

unsigned found_v, found_p; /* vendor/product of the last normal-mode candidate (for NBT_PHONE_ID) */
unsigned found_aoa;        /* product id of the last accessory-mode device (0x2d00 or 0x2d01) */

/* the devices in the output of the QNX "usb" tool, at most 16, and the device class of each */
static int usb_devices(FILE* f, UsbDev* dev, unsigned* cls)
{
    char line[256];
    int b = -1, n = 0;
    int have_cls[16];
    while (fgets(line, sizeof(line), f)) {
        int d;
        unsigned x;
        if (sscanf(line, "USB %d", &b) == 1)
            continue;
        if (sscanf(line, "Device Address : %d", &d) == 1) {
            if (n < 16 && b >= 0 && d > 0) {
                dev[n].bus = b;
                dev[n].addr = d;
                dev[n].v = dev[n].p = 0;
                cls[n] = 0;
                have_cls[n] = 0;
                ++n;
            }
            continue;
        }
        if (!n)
            continue;
        if (sscanf(line, "Vendor : 0x%x", &x) == 1)
            dev[n - 1].v = x;
        else if (sscanf(line, "Product : 0x%x", &x) == 1)
            dev[n - 1].p = x;
        else if (!have_cls[n - 1] && sscanf(line, "Class : 0x%x", &x) == 1) {
            cls[n - 1] = x; /* the first Class line is the device class */
            have_cls[n - 1] = 1;
        }
    }
    return n;
}

/* what a device with device class c is for the service; PHONE_NONE when it is no candidate */
static int phone_type(const UsbDev* u, unsigned c)
{
    int type = PHONE_NONE;
    if (!u->v || !u->p || u->v == USB_VENDOR_PEIKER || (u->v == USB_VENDOR_APPLE && !g_carplay))
        return PHONE_NONE;
    /* audio, communication, HID, mass storage, hub, video (not the bridge board, whatever its class) */
    if ((c == 0x01 || c == 0x02 || c == 0x03 || c == 0x08 || c == 0x09 || c == 0x0e) &&
        !(u->v == USB_VENDOR_LINUX && u->p == BRIDGE_PRODUCT))
        return PHONE_NONE;
    if (u->v == USB_VENDOR_APPLE) {
        if (!phone_is_ignored(u))
            type = PHONE_CARPLAY;
    } else if (u->v == USB_VENDOR_LINUX && u->p == BRIDGE_PRODUCT) {
        if (!g_carplay)
            return PHONE_NONE;
        type = PHONE_BRIDGE;
    } else if (u->v == USB_VENDOR_GOOGLE && (u->p == AOA_PRODUCT_ACCESSORY || u->p == AOA_PRODUCT_ACCESSORY_ADB))
        type = PHONE_ACCESSORY;
    else if (!phone_is_ignored(u))
        type = PHONE_NORMAL;
    return type;
}

/* Parses the output of the QNX "usb" tool. Returns PHONE_NORMAL / PHONE_ACCESSORY with *bus / *device set when exactly
 * one candidate is present, else PHONE_NONE. Also updates g_phone_present (any candidate seen). */
int find_phone(int* bus, int* device)
{
    FILE* f = popen("LD_LIBRARY_PATH=/lib:/usr/lib:/opt/sys/lib usb", "r");
    int result = 0, matches = 0, n, i;
    UsbDev dev[16];
    unsigned cls[16];
    if (!f)
        return 0;
    n = usb_devices(f, dev, cls);
    pclose(f);

    forget_gone(dev, n);

    g_phone_present = 0;
    for (i = 0; i < n; ++i) {
        UsbDev* u = &dev[i];
        const int type = phone_type(u, cls[i]);
        if (!type)
            continue;
        g_phone_present = 1;
        ++matches;
        *bus = u->bus;
        *device = u->addr;
        result = type;
        if (type == PHONE_NORMAL || type == PHONE_CARPLAY || type == PHONE_BRIDGE) {
            found_v = u->v;
            found_p = u->p;
        } else
            found_aoa = u->p;
    }
    g_phone_kind = matches != 1                                            ? 0
                   : result == PHONE_CARPLAY || result == PHONE_BRIDGE ? 2
                                                                       : 1;
    return matches == 1 ? result : 0;
}
