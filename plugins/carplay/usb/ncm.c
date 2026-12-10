/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the iPhone on the car's USB port: bulk pipes and the NCM function's interfaces. */

/* Copyright (C) 2026 Valentin Radu */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/util/util.h"
#include "plugins/carplay/usb/usb.h"
#include "plugins/carplay/usb/stack.h"

/* the bulk endpoints of an interface's alternate setting into p_in / p_out */
int open_bulk(struct usbd_device* dev, unsigned cfg, unsigned ifc, unsigned alt, struct usb_pipe* p_in,
                     struct usb_pipe* p_out, unsigned size)
{
    struct usbd_desc_node *in_node, *ep_node;
    usbd_descriptors_t *e, *bin = 0, *bout = 0;
    int k, rc;
    if (!usbd_interface_descriptor(dev, (unsigned char)cfg, (unsigned char)ifc, (unsigned char)alt, &in_node)) {
        say("usb: interface %u alternate %u: no descriptor", ifc, alt);
        return -1;
    }
    for (k = 0; (e = usbd_parse_descriptors(dev, in_node, USB_DESC_ENDPOINT, k, &ep_node)) != 0; ++k)
        if ((e->endpoint.bmAttributes & 3) == 2) {
            if (e->endpoint.bEndpointAddress & 0x80)
                bin = e;
            else
                bout = e;
        }
    if (!bin || !bout) {
        say("usb: interface %u alternate %u has no bulk pipes", ifc, alt);
        return -1;
    }
    rc = usbd_open_pipe(dev, bin, &p_in->pipe);
    if (rc == EOK)
        rc = usbd_open_pipe(dev, bout, &p_out->pipe);
    say("usb: interface %u pipes %02x in / %02x out: %s", ifc, bin->endpoint.bEndpointAddress,
        bout->endpoint.bEndpointAddress, rc == EOK ? "open" : strerror(rc));
    if (rc != EOK)
        return -1;
    p_in->in = 1;
    p_out->in = 0;
    p_in->size = p_out->size = size;
    p_in->urb = usbd_alloc_urb(0);
    p_out->urb = usbd_alloc_urb(0);
    p_in->buf = (unsigned char*)usbd_alloc(size);
    p_out->buf = (unsigned char*)usbd_alloc(size);
    pthread_mutex_init(&p_in->m, 0);
    cond_init_mono(&p_in->c);   /* wait_done waits on CLOCK_MONOTONIC */
    pthread_mutex_init(&p_out->m, 0);
    cond_init_mono(&p_out->c);
    if (!(p_in->urb && p_out->urb && p_in->buf && p_out->buf)) {
        say("usb: interface %u: no memory for its transfers (%u bytes each)", ifc, size);
        return -1;
    }
    return 0;
}

/* a class request to the NCM control interface (bmRequestType a1 in / 21 out) on the default pipe: bytes moved, -1 */
static int ncm_request(struct usbd_device* dev, int in, unsigned request, unsigned value, unsigned index,
                       unsigned char* data, unsigned n)
{
    struct usbd_desc_node* node;
    usbd_descriptors_t* d = usbd_parse_descriptors(dev, 0, USB_DESC_DEVICE, 0, &node);
    struct usbd_pipe* pipe = 0;
    struct usbd_urb* urb = usbd_alloc_urb(0);
    unsigned char* buf = (unsigned char*)usbd_alloc(n ? n : 1);
    _Uint32t status = 0, actual = 0;
    int rc = -1;
    if (!d || !urb || !buf || usbd_open_pipe(dev, d, &pipe) != EOK)
        goto out;
    if (!in && n)
        memcpy(buf, data, n);
    usbd_setup_vendor(urb, in ? URB_DIR_IN | URB_SHORT_XFER_OK : URB_DIR_OUT, (unsigned short)request,
                      in ? 0xa1 : 0x21, (unsigned short)value, (unsigned short)index, buf, n);
    rc = usbd_io(urb, pipe, 0, 0, 1000);
    usbd_urb_status(urb, &status, &actual);
    if (rc == EOK) {
        if (in)
            memcpy(data, buf, actual);
        rc = (int)actual;
    } else {
        say("usb: NCM request %02x: %s, status %08x", request, strerror(rc), (unsigned)status);
        rc = -1;
    }
out:
    if (pipe)
        usbd_close_pipe(pipe);
    if (urb)
        usbd_free_urb(urb);
    if (buf)
        usbd_free(buf);
    return rc;
}

void ncm_parameters(struct usb* u, struct usbd_device* dev)
{
    unsigned char p[28], v[4];
    unsigned in_max = 0;
    const int n = ncm_request(dev, 1, 0x80, 0, u->ncm_ctrl, p, sizeof(p));
    u->ntb_in = 16384;
    if (n >= 28) {
        in_max = get32le(p + 4);
        say("usb: NCM formats %04x, in: max %u, divisor %u, remainder %u, alignment %u; out: max %u, divisor %u, "
            "remainder %u, alignment %u, %u datagrams",
            get16le(p + 2), in_max, get16le(p + 8), get16le(p + 10), get16le(p + 12), get32le(p + 16),
            get16le(p + 20), get16le(p + 22), get16le(p + 24), get16le(p + 26));
    } else
        say("usb: no NCM parameters (%d bytes)", n);
    if (n >= 28 && (get16le(p + 2) & 2))
        say("usb: NCM 16 bit format: %s", ncm_request(dev, 0, 0x84, 0, u->ncm_ctrl, v, 0) >= 0 ? "set" : "not set");
    if (in_max && in_max < u->ntb_in)
        u->ntb_in = in_max;
    put32le(v, u->ntb_in);
    say("usb: NCM input size %u: %s", u->ntb_in, ncm_request(dev, 0, 0x86, 0, u->ncm_ctrl, v, 4) >= 0 ? "set" : "not set");
}

/* the NCM control interface's interrupt endpoint (notifications), if it can be had: only read and logged */
void ncm_notifications(struct usb* u)
{
    struct usbd_desc_node *in_node, *ep_node;
    usbd_descriptors_t* e;
    int k, rc;
    if (!u->ncm_ctrl_dev)
        u->ncm_ctrl_dev = attach(u, 0, u->cfg, u->ncm_ctrl, 0);
    if (!u->ncm_ctrl_dev ||
        !usbd_interface_descriptor(u->ncm_ctrl_dev, (unsigned char)u->cfg, (unsigned char)u->ncm_ctrl, 0, &in_node))
        return;
    for (k = 0; (e = usbd_parse_descriptors(u->ncm_ctrl_dev, in_node, USB_DESC_ENDPOINT, k, &ep_node)) != 0; ++k)
        if ((e->endpoint.bmAttributes & 3) == 3 && (e->endpoint.bEndpointAddress & 0x80))
            break;
    if (!e)
        return;
    rc = usbd_open_pipe(u->ncm_ctrl_dev, e, &u->ncm_int.pipe);
    say("usb: NCM notifications %02x: %s", e->endpoint.bEndpointAddress, rc == EOK ? "open" : strerror(rc));
    if (rc != EOK)
        return;
    u->ncm_int.in = u->ncm_int.interrupt = 1;
    u->ncm_int.size = 64;
    u->ncm_int.urb = usbd_alloc_urb(0);
    u->ncm_int.buf = (unsigned char*)usbd_alloc(64);
    pthread_mutex_init(&u->ncm_int.m, 0);
    cond_init_mono(&u->ncm_int.c);
    u->have_int = u->ncm_int.urb && u->ncm_int.buf;
}

/* the NCM function's MAC address: the CDC Ethernet functional descriptor (24 / 0F) of its control interface names a
 * string of 12 hex digits */
void read_mac(struct usb* u, struct usbd_device* dev)
{
    struct usbd_desc_node *ifc_node, *node;
    usbd_descriptors_t* d;
    int k;
    if (!usbd_interface_descriptor(dev, (unsigned char)u->cfg, (unsigned char)u->ncm_ctrl, 0, &ifc_node))
        return;
    for (k = 0; (d = usbd_parse_descriptors(dev, ifc_node, 0x24, k, &node)) != 0; ++k) {
        const unsigned char* b = (const unsigned char*)d;
        const char* s;
        unsigned i, v;
        if (b[0] < 4 || b[2] != 0x0f || !b[3])
            continue;
        s = usbd_string(dev, b[3], 0);
        if (!s || strlen(s) < 12)
            break;
        for (i = 0; i < 6; ++i) {
            if (sscanf(s + 2 * i, "%2x", &v) != 1)
                return;
            u->mac[i] = (unsigned char)v;
        }
        u->have_mac = 1;
        say("usb: NCM MAC address %s", s);
        return;
    }
    say("usb: no NCM MAC address in the descriptors");
}

/* the NCM data interface's alternate setting 1 and its pipes, our MAC address; the device is ours from now on */
int ncm_open(struct usb* u)
{
    int rc;
    u->ncm_alt = 1;
    rc = usbd_select_interface(u->ncm_dev, (unsigned char)u->ncm_data, (unsigned char)u->ncm_alt);
    say("usb: NCM data interface %u alternate %u: %s", u->ncm_data, u->ncm_alt, rc == EOK ? "OK" : strerror(rc));
    if (rc != EOK ||
        open_bulk(u->ncm_dev, u->cfg, u->ncm_data, u->ncm_alt, &u->ncm_in, &u->ncm_out, u->ntb_in + 2048)) {
        cp_fail(CP_R_NCM_DOWN);
        return -1;
    }
    if (!u->have_mac) {   /* our own, locally administered */
        cp_random(u->mac, 6);
        u->mac[0] = (unsigned char)((u->mac[0] & 0xfe) | 0x02);
    }
    g_armed = 1;
    return 0;
}
