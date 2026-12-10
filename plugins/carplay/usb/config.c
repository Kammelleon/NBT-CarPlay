/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the iPhone on the car's USB port: the CarPlay configuration and the NCM function. */

/* Copyright (C) 2026 Valentin Radu */
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/usb/usb.h"
#include "plugins/carplay/usb/stack.h"

/* the number after "key" in s (0 if not there) */
static int number_after(const char* s, const char* key, unsigned* v)
{
    const char* p = strstr(s, key);
    return p && sscanf(p + strlen(key), "%u", v) == 1;
}

/* end the car's iPod handlers of this bus / device: number of processes ended */
int end_ipod_handlers(unsigned bus, unsigned devno)
{
    FILE* f = popen("pidin arg", "r");
    char line[1024];
    pid_t pids[8];
    int n = 0, i, t;
    if (!f) {
        say("usb: pidin did not run");
        return 0;
    }
    while (fgets(line, sizeof(line), f) && n < 8) {
        unsigned pid, b, d;
        if (!strstr(line, "-dipod") || sscanf(line, "%u", &pid) != 1 || !number_after(line, "busno=", &b) ||
            !number_after(line, "devno=", &d) || b != bus || d != devno || (pid_t)pid == getpid())
            continue;
        line[strcspn(line, "\n")] = 0;
        say("usb: ending the car's iPod handler: %.160s", line);
        pids[n++] = (pid_t)pid;
        kill((pid_t)pid, SIGTERM);
    }
    pclose(f);
    for (t = 0; t < 30 && n; ++t) {   /* up to 3 s, then SIGKILL */
        int alive = 0;
        for (i = 0; i < n; ++i)
            alive |= kill(pids[i], 0) == 0;
        if (!alive)
            break;
        usleep(100000);
    }
    for (i = 0; i < n; ++i)
        if (kill(pids[i], 0) == 0) {
            say("usb: process %d still there: SIGKILL", (int)pids[i]);
            kill(pids[i], SIGKILL);
        }
    return n;
}

int carplay_request(struct usbd_device* dev)
{
    struct usbd_desc_node* node;
    usbd_descriptors_t* d = usbd_parse_descriptors(dev, 0, USB_DESC_DEVICE, 0, &node);
    struct usbd_pipe* pipe = 0;
    struct usbd_urb* urb = usbd_alloc_urb(0);
    unsigned char* buf = (unsigned char*)usbd_alloc(8);
    _Uint32t status = 0, actual = 0;
    int rc = -1;
    if (!d || !urb || !buf || usbd_open_pipe(dev, d, &pipe) != EOK) {
        say("usb: no control pipe");
        goto out;
    }
    memset(buf, 0, 8);
    usbd_setup_vendor(urb, URB_DIR_IN | URB_SHORT_XFER_OK, 0x52, USB_TYPE_VENDOR | USB_RECIPIENT_DEVICE | USB_DIRECTION_HOST,
                      0, 4, buf, 1);
    rc = usbd_io(urb, pipe, 0, 0, 1000);
    usbd_urb_status(urb, &status, &actual);
    say("usb: CarPlay request (vendor 0x52): result %d, %u byte(s) back", rc, (unsigned)actual);
out:
    if (pipe)
        usbd_close_pipe(pipe);
    if (urb)
        usbd_free_urb(urb);
    if (buf)
        usbd_free(buf);
    return rc;
}

/* the highest configuration with the multiplexor and NCM: its number, the multiplexor's interface, the first NCM
 * function's control and data interfaces */
int find_carplay(struct usb* u, struct usbd_device* dev)
{
    struct usbd_desc_node* node;
    unsigned cfg, ifc, found = 0;
    for (cfg = 1; cfg <= 16; ++cfg) {
        unsigned mux = 99, ctrl = 99, data = 99;
        if (!usbd_configuration_descriptor(dev, (unsigned char)cfg, &node))
            continue;
        for (ifc = 0; ifc < 16; ++ifc) {
            usbd_interface_descriptor_t* i = usbd_interface_descriptor(dev, (unsigned char)cfg, (unsigned char)ifc, 0, &node);
            if (!i)
                continue;
            if (i->bInterfaceClass == 0xff && i->bInterfaceSubClass == 0xfe && i->bInterfaceProtocol == 0x02)
                mux = ifc;
            if (i->bInterfaceClass == 0x02 && i->bInterfaceSubClass == 0x0d && ctrl == 99)
                ctrl = ifc;
            if (i->bInterfaceClass == 0x0a && ctrl != 99 && data == 99 && ifc == ctrl + 1)
                data = ifc;
        }
        if (mux != 99 && ctrl != 99 && data != 99) {
            u->cfg = cfg;
            u->mux_ifc = mux;
            u->ncm_ctrl = ctrl;
            u->ncm_data = data;
            found = 1;
        }
    }
    return found ? 0 : -1;
}

/* the bridge board: the first configuration with an NCM function, its control and data interfaces */
int find_ncm(struct usb* u, struct usbd_device* dev)
{
    struct usbd_desc_node* node;
    unsigned cfg, ifc;
    for (cfg = 1; cfg <= 4; ++cfg) {
        unsigned ctrl = 99, data = 99;
        if (!usbd_configuration_descriptor(dev, (unsigned char)cfg, &node))
            continue;
        for (ifc = 0; ifc < 8; ++ifc) {
            usbd_interface_descriptor_t* i = usbd_interface_descriptor(dev, (unsigned char)cfg, (unsigned char)ifc, 0, &node);
            if (!i)
                continue;
            if (i->bInterfaceClass == 0x02 && i->bInterfaceSubClass == 0x0d && ctrl == 99)
                ctrl = ifc;
            if (i->bInterfaceClass == 0x0a && ctrl != 99 && data == 99 && ifc == ctrl + 1)
                data = ifc;
        }
        if (ctrl != 99 && data != 99) {
            u->cfg = cfg;
            u->ncm_ctrl = ctrl;
            u->ncm_data = data;
            return 0;
        }
    }
    return -1;
}
