/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* the phone on USB (see apps/supervisor/README.md, Phone detection) */
#ifndef NBT_SUPERVISOR_PHONE_USB_H
#define NBT_SUPERVISOR_PHONE_USB_H

/* phone detection: every USB device that is not the head unit's own, Apple, a hub or of another class, and not
 * refused by the AOA probe is a candidate; exactly one is required (see apps/supervisor/README.md, Phone detection) */
#define USB_VENDOR_PEIKER 0x2239
#define USB_VENDOR_APPLE 0x05ac
#define USB_VENDOR_GOOGLE 0x18d1
#define AOA_PRODUCT_ACCESSORY 0x2d00
#define AOA_PRODUCT_ACCESSORY_ADB 0x2d01
#define PHONE_NONE 0
#define PHONE_NORMAL 1    /* a candidate phone in its normal USB mode: has to be switched to accessory mode */
#define PHONE_ACCESSORY 2 /* already in Android Open Accessory mode: ready for the session */
#define PHONE_CARPLAY 3   /* an iPhone, CarPlay mode on: nbt_carplay takes it */
#define PHONE_BRIDGE 4    /* the wireless CarPlay bridge board (docs/WIRELESS-BRIDGE.md): nbt_carplay --wireless */
#define USB_VENDOR_LINUX 0x1d6b /* the board's USB gadget 1d6b:0104 */
#define BRIDGE_PRODUCT 0x0104

typedef struct {
    int bus, addr;
    unsigned v, p; /* USB vendor and product id */
} UsbDev;

extern unsigned found_v, found_p;
extern unsigned found_aoa;
extern int g_carplay;

int find_phone(int* bus, int* device);

#endif
