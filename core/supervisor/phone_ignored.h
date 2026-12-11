/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* devices left alone until they are unplugged */
#ifndef NBT_SUPERVISOR_PHONE_IGNORED_H
#define NBT_SUPERVISOR_PHONE_IGNORED_H

#include "core/supervisor/phone_usb.h"

int phone_is_ignored(const UsbDev* u);
void ignore_dev(int bus, int addr, unsigned v, unsigned p);
void forget_gone(const UsbDev* dev, int n);

#endif
