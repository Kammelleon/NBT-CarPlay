/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the iPhone on the car's USB port (QNX usbdi). */

/* Copyright (C) 2026 Valentin Radu */
#include <errno.h>
#include <string.h>
#include <unistd.h>
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/usb/usb.h"
#include "plugins/carplay/usb/stack.h"

/* the result code of "nothing could be attached", from the kinds of failure counted by attach() */
static int attach_result(unsigned busy, unsigned gone)
{
    return busy ? CP_R_USB_HELD : gone ? CP_R_USB_GONE : CP_R_USB_ATTACH;
}

/* after the configuration change and a new connection to the USB stack nothing was reported; connect_stack has its
 * own line when it was the connection that failed */
static void not_reported(long long since)
{
    say("usb: no device on the new connection to the USB stack (%lld ms after the old one was left, %u reported)",
        ms_now() - since, count());
    cp_fail(CP_R_USB_NOT_REPORTED);
}

/* the bridge board's configuration, when another one is in use: -1 = not reported again; *dev = 0 after a new
 * connection to the USB stack */
static int bridge_select_config(struct usb* u, struct usbd_device** dev, const usbd_device_instance_t* used)
{
    unsigned before;
    int rc;
    if (used->config != u->cfg) {
        before = count();
        rc = usbd_select_config(*dev, (unsigned char)u->cfg);
        say("usb: select configuration %u: %s", u->cfg, rc == EOK ? "OK" : strerror(rc));
        if (wait_for(before, 3)) {
            const long long again = ms_now();
            usbd_disconnect(u->conn);
            *dev = 0;
            if (connect_stack(u) || wait_for(0, 5)) {
                not_reported(again);
                return -1;
            }
        }
    }
    return 0;
}

static int usb_open_bridge(struct usb* u, unsigned wait_s)
{
    struct usbd_device* dev = 0;
    usbd_device_instance_t used;
    unsigned tries;
    say("usb: waiting up to %u s for the bridge board", wait_s);
    if (wait_for(0, wait_s)) {
        say("usb: no bridge board");
        cp_fail(CP_R_NO_DEVICE);
        return -1;
    }
    cp_phase(PH_USB_DEVICE);
    for (tries = 0; tries < 30 && !g_stop && !(dev = attach(u, 0, ~0u, ~0u, &used)); ++tries)
        usleep(200000);
    if (!dev) {
        say("usb: every interface of the bridge board is held");
        cp_fail(attach_result(g_att_busy, g_att_gone));
        return -1;
    }
    cp_phase(PH_USB_ATTACHED);
    if (find_ncm(u, dev)) {
        say("usb: the bridge board has no NCM function");
        cp_fail(CP_R_NO_CARPLAY_CONFIG);
        return -1;
    }
    say("usb: bridge board: configuration %u, NCM interfaces %u / %u", u->cfg, u->ncm_ctrl, u->ncm_data);
    cp_phase(PH_CARPLAY_CONFIG);
    read_mac(u, dev);
    if (bridge_select_config(u, &dev, &used))
        return -1;
    if (dev && used.config == u->cfg && used.iface == u->ncm_data)
        u->ncm_dev = dev;
    else if (dev && used.config == u->cfg && used.iface == u->ncm_ctrl)
        u->ncm_ctrl_dev = dev;
    for (tries = 0; tries < 30 && !u->ncm_dev && !(u->ncm_dev = attach(u, 0, u->cfg, u->ncm_data, 0)); ++tries)
        usleep(200000);
    if (!u->ncm_dev) {
        say("usb: the NCM data interface %u is not there (held by another driver?)", u->ncm_data);
        cp_fail(CP_R_NCM_DOWN);
        return -1;
    }
    ncm_parameters(u, u->ncm_dev);
    ncm_notifications(u);
    return ncm_open(u);
}

/* the first attachment to the iPhone; tried again while it re-connects */
static struct usbd_device* attach_phone(struct usb* u, usbd_device_instance_t* used)
{
    struct usbd_device* dev;
    unsigned tries;
    g_att_busy = g_att_gone = g_att_other = 0;
    settle(2000, 15);   /* see g_removed: not while it still re-connects */
    g_busy = 0;
    /* nothing attached and nothing busy: the instances went away under us (it re-connected once more): again */
    for (tries = 0; tries < 3 && !g_stop && !(dev = attach(u, 0, ~0u, ~0u, used)) && !g_busy; ++tries) {
        say("usb: the iPhone went away while attaching: waiting for it again");
        settle(2000, 10);
    }
    return dev;
}

/* held by the car's iPod handlers (plugged in at boot): those of the device that said so; 0 = still nothing */
static struct usbd_device* attach_from_ipod_handlers(struct usb* u, usbd_device_instance_t* used)
{
    struct usbd_device* dev = 0;
    unsigned tries;
    const usbd_device_instance_t held = g_busy_inst;
    const unsigned busy = g_att_busy, gone = g_att_gone, other = g_att_other;   /* of the scans so far */
    int handlers;
    usb_quiet = 1;
    tries = 0;
    handlers = end_ipod_handlers(held.path, held.devno);
    if (handlers)
        for (tries = 0; tries < 50 && !g_stop && !(dev = attach(u, 0, ~0u, ~0u, used)); ++tries)
            usleep(100000);
    usb_quiet = 0;
    /* diagnostic: what this decision rested on (nothing above is changed by it) */
    say("usb: attach refused: %u busy, %u gone, %u other; device %u: %d handler(s) found, %u more scans, %s",
        busy, gone, other, (unsigned)held.devno, handlers, tries, dev ? "attached" : "not attached");
    if (dev)
        say("usb: interface %u free now", (unsigned)used->iface);
    return dev;
}

/* the vendor request for the CarPlay configurations when they are not offered yet: -1 = none after it */
static int request_carplay(struct usb* u, struct usbd_device** dev, usbd_device_instance_t* used)
{
    unsigned before;
    if (find_carplay(u, *dev)) {   /* not yet: the CarPlay configurations */
        before = count();
        carplay_request(*dev);
        usbd_detach(*dev);
        if (wait_for(before, 15) || !(*dev = attach(u, before, ~0u, ~0u, used)) || find_carplay(u, *dev)) {
            say("usb: no CarPlay configuration (multiplexor + NCM) after the request");
            cp_fail(CP_R_NO_CARPLAY_CONFIG);
            return -1;
        }
    }
    return 0;
}

/* the CarPlay configuration, when another one is in use: -1 = not reported again; *dev = 0 after a new
 * connection to the USB stack */
static int phone_select_config(struct usb* u, struct usbd_device** dev, const usbd_device_instance_t* used)
{
    unsigned before;
    int rc;
    if (used->config != u->cfg) {
        before = count();
        rc = usbd_select_config(*dev, (unsigned char)u->cfg);   /* dev stays attached, as in the probe */
        say("usb: select configuration %u: %s", u->cfg, rc == EOK ? "OK" : strerror(rc));
        if (wait_for(before, 3)) {   /* not reported to this connection: a new one */
            const long long again = ms_now();
            say("usb: the new interfaces were not reported: connecting to the USB stack again");
            usbd_disconnect(u->conn);
            *dev = 0;
            if (connect_stack(u) || wait_for(0, 5)) {
                not_reported(again);
                return -1;
            }
        }
    }
    return 0;
}

/* the multiplexor's and the NCM data interface's attachments and the multiplexor's pipes */
static int attach_mux_and_ncm(struct usb* u)
{
    unsigned tries;
    for (tries = 0; tries < 30 && !u->mux_dev && !(u->mux_dev = attach(u, 0, u->cfg, u->mux_ifc, 0)); ++tries)
        usleep(200000);
    if (!u->mux_dev) {
        say("usb: the multiplexor interface %u is not there", u->mux_ifc);
        cp_fail(CP_R_MUX_MISSING);
        return -1;
    }
    if (open_bulk(u->mux_dev, u->cfg, u->mux_ifc, 0, &u->mux_in, &u->mux_out, 16384)) {
        cp_fail(CP_R_MUX_MISSING);
        return -1;
    }
    for (tries = 0; tries < 30 && !u->ncm_dev && !(u->ncm_dev = attach(u, 0, u->cfg, u->ncm_data, 0)); ++tries)
        usleep(200000);
    if (!u->ncm_dev) {
        say("usb: the NCM data interface %u is not there (held by another driver?)", u->ncm_data);
        cp_fail(CP_R_NCM_DOWN);
        return -1;
    }
    return 0;
}

int usb_open(struct usb* u, unsigned wait_s)
{
    struct usbd_device* dev;
    usbd_device_instance_t used;
    memset(u, 0, sizeof(*u));
    if (connect_stack(u))
        return -1;
    cp_phase(PH_USB_STACK);
    if (g_opt.wireless)
        return usb_open_bridge(u, wait_s);
    say("usb: waiting up to %u s for an iPhone", wait_s);
    if (wait_for(0, wait_s)) {
        say("usb: no iPhone");
        cp_fail(CP_R_NO_DEVICE);
        return -1;
    }
    cp_phase(PH_USB_DEVICE);
    cp_step(STEP_USB_MODE, "CarPlay: switching the iPhone to CarPlay mode");
    dev = attach_phone(u, &used);
    if (!dev && g_busy)
        dev = attach_from_ipod_handlers(u, &used);
    if (!dev) {
        say(g_busy ? "usb: every interface of the iPhone is held" : "usb: the iPhone did not stay connected");
        cp_fail(attach_result(g_busy ? 1 : 0, g_att_gone));
        return -1;
    }
    cp_phase(PH_USB_ATTACHED);
    if (request_carplay(u, &dev, &used))
        return -1;
    say("usb: CarPlay configuration %u: multiplexor interface %u, NCM interfaces %u / %u", u->cfg, u->mux_ifc,
        u->ncm_ctrl, u->ncm_data);
    cp_phase(PH_CARPLAY_CONFIG);
    read_mac(u, dev);
    if (phone_select_config(u, &dev, &used))
        return -1;
    /* the first attachment is kept; if it is already one of the interfaces we need, it is used for it */
    if (dev && used.config == u->cfg && used.iface == u->mux_ifc)
        u->mux_dev = dev;
    else if (dev && used.config == u->cfg && used.iface == u->ncm_data)
        u->ncm_dev = dev;
    if (attach_mux_and_ncm(u))
        return -1;
    ncm_parameters(u, u->mux_dev);
    ncm_notifications(u);
    return ncm_open(u);
}
