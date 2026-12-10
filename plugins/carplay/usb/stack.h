/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the USB stack state and the functions the parts of the USB code share. */

/* Copyright (C) 2026 Valentin Radu */
#ifndef NBT_CARPLAY_USB_STACK_H
#define NBT_CARPLAY_USB_STACK_H

#include <sys/usbdi.h>
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/usb/usb.h"

extern volatile int g_gone;
extern volatile int g_armed;
extern int usb_quiet;
extern unsigned g_att_busy, g_att_gone, g_att_other;
extern int g_busy;
extern usbd_device_instance_t g_busy_inst;
unsigned count(void);
int connect_stack(struct usb* u);
int wait_for(unsigned after, unsigned seconds);
void settle(unsigned quiet_ms, unsigned max_s);
struct usbd_device* attach(struct usb* u, unsigned first, unsigned cfg, unsigned ifc, usbd_device_instance_t* used);
int end_ipod_handlers(unsigned bus, unsigned devno);
int carplay_request(struct usbd_device* dev);
int find_carplay(struct usb* u, struct usbd_device* dev);
int find_ncm(struct usb* u, struct usbd_device* dev);
int open_bulk(struct usbd_device* dev, unsigned cfg, unsigned ifc, unsigned alt, struct usb_pipe* p_in,
              struct usb_pipe* p_out, unsigned size);
void ncm_parameters(struct usb* u, struct usbd_device* dev);
void ncm_notifications(struct usb* u);
void read_mac(struct usb* u, struct usbd_device* dev);
int ncm_open(struct usb* u);

#endif
