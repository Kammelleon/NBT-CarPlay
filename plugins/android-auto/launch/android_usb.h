/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* an Android phone on USB: its answer to the accessory switch and the USB reset */
#ifndef NBT_SUPERVISOR_ANDROID_USB_H
#define NBT_SUPERVISOR_ANDROID_USB_H

int android_log_has(const char* path, const char* token);
void reset_phone(int bus, int device, int type, int n);

#endif
