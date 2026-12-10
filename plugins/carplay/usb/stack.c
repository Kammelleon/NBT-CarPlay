/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the iPhone on the car's USB port: stack connection, instances and attaching. */

/* Copyright (C) 2026 Valentin Radu */
#include <errno.h>
#include <string.h>
#include <unistd.h>
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/usb/usb.h"
#include "plugins/carplay/usb/stack.h"

#define APPLE 0x05ac
#define BRIDGE_VENDOR 0x1d6b   /* the board's gadget (Linux Foundation, multifunction composite gadget) */
#define BRIDGE_PRODUCT 0x0104

static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;
static usbd_device_instance_t g_inst[64];
static unsigned char g_removed[64];   /* g_inst[i] was removed again: never attached to */
static unsigned g_count;
static long long g_changed_ms;        /* CLOCK_MONOTONIC ms of the last insertion or removal */
static unsigned g_devno = 0xffff, g_path = 0xffff;
static unsigned g_gen;         /* the generation of the instance last attached to (diagnostic) */
volatile int g_gone;
volatile int g_armed;   /* the iPhone is set up: from now on its removal is an unplug */
int usb_quiet;            /* attach failures not logged (while trying again) */
unsigned g_att_busy, g_att_gone, g_att_other;   /* attach failures by kind (diagnostic) */
int g_busy;             /* an attach was refused with EBUSY (another driver holds that interface) ... */
usbd_device_instance_t g_busy_inst;   /* ... by this instance */

static long long mono_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void inserted(struct usbd_connection* c, usbd_device_instance_t* d)
{
    int kept = 0;
    (void)c;
    pthread_mutex_lock(&g_m);
    if (g_count < sizeof(g_inst) / sizeof(g_inst[0])) {
        g_removed[g_count] = 0;
        g_inst[g_count++] = *d;
        kept = 1;
    }
    g_changed_ms = mono_ms();
    pthread_mutex_unlock(&g_m);
    /* diagnostic: the bus and the generation (a device number can come back for another connection of the iPhone;
     * the generation tells the two apart), and an arrival the full table did not take */
    say("usb: %04x:%04x device %u configuration %u interface %u, bus %u generation %u%s", (unsigned)d->ident.vendor,
        (unsigned)d->ident.device, (unsigned)d->devno, (unsigned)d->config, (unsigned)d->iface, (unsigned)d->path,
        (unsigned)d->generation, kept ? "" : " (not kept: the table is full)");
}

static void removed(struct usbd_connection* c, usbd_device_instance_t* d)
{
    unsigned i, exact = 0;
    (void)c;
    /* this instance; if none matches it exactly (a removal for the whole device), every instance of its device number
     * known so far (instances inserted after this, of a new configuration, stay) */
    pthread_mutex_lock(&g_m);
    for (i = 0; i < g_count; ++i)
        if (g_inst[i].path == d->path && g_inst[i].devno == d->devno && g_inst[i].config == d->config &&
            g_inst[i].iface == d->iface) {
            g_removed[i] = 1;
            exact = 1;
        }
    if (!exact)
        for (i = 0; i < g_count; ++i)
            if (g_inst[i].path == d->path && g_inst[i].devno == d->devno)
                g_removed[i] = 1;
    g_changed_ms = mono_ms();
    pthread_mutex_unlock(&g_m);
    /* not while setting it up: after the CarPlay request and the configuration change it re-connects */
    if (g_armed && d->devno == g_devno && d->path == g_path && !g_gone) {
        cp_fail(CP_R_UNPLUGGED);   /* before g_gone: what fails because of it comes second */
        g_gone = 1;
        say("usb: the iPhone was unplugged");
        /* diagnostic: a removal is matched by device number and bus only. One with another generation than the
         * instance we attached to is of an earlier connection of the iPhone: said, and taken all the same */
        if ((unsigned)d->generation != g_gen)
            say("usb: that removal has generation %u, the device in use has %u: taken as the unplug all the same",
                (unsigned)d->generation, g_gen);
    }
    /* diagnostic: every removal (the order of removals and arrivals while the iPhone re-connects) */
    say("usb: removed: device %u configuration %u interface %u, bus %u generation %u%s", (unsigned)d->devno,
        (unsigned)d->config, (unsigned)d->iface, (unsigned)d->path, (unsigned)d->generation,
        g_armed ? "" : " (not set up yet)");
}

int usb_gone(void)
{
    return g_gone;
}

unsigned count(void)
{
    unsigned n;
    pthread_mutex_lock(&g_m);
    n = g_count;
    pthread_mutex_unlock(&g_m);
    return n;
}

int connect_stack(struct usb* u)
{
    usbd_connect_parm_t parm;
    static usbd_funcs_t funcs;
    static usbd_device_ident_t ident;
    int rc;
    memset(&parm, 0, sizeof(parm));
    memset(&funcs, 0, sizeof(funcs));
    ident.vendor = g_opt.wireless ? BRIDGE_VENDOR : APPLE;
    ident.device = ident.dclass = ident.subclass = ident.protocol = USBD_CONNECT_WILDCARD;
    if (g_opt.wireless)
        ident.device = BRIDGE_PRODUCT;
    funcs.nentries = _USBDI_NFUNCS;
    funcs.insertion = inserted;
    funcs.removal = removed;
    parm.vusb = USB_VERSION;
    parm.vusbd = USBD_VERSION;
    parm.ident = &ident;
    parm.funcs = &funcs;
    parm.connect_wait = 1;
    pthread_mutex_lock(&g_m);
    g_count = 0;
    g_changed_ms = mono_ms();
    pthread_mutex_unlock(&g_m);
    rc = usbd_connect(&parm, &u->conn);
    if (rc != EOK) {
        say("usb: connection to the USB stack failed: %s", strerror(rc));
        cp_fail(CP_R_USB_STACK);
        u->conn = 0;
        return -1;
    }
    return 0;
}

/* more than `after` instances within `seconds`, then 1 s for the rest */
int wait_for(unsigned after, unsigned seconds)
{
    unsigned t;
    for (t = 0; t < seconds * 10 && !g_stop; ++t) {
        if (count() > after) {
            sleep(1);
            return 0;
        }
        usleep(100000);
    }
    return -1;
}

/* until no instance was inserted or removed for quiet_ms (at most max_s seconds): an iPhone still re-connecting is
 * not attached to in between */
void settle(unsigned quiet_ms, unsigned max_s)
{
    unsigned t;
    for (t = 0; t < max_s * 10 && !g_stop; ++t) {
        long long changed;
        pthread_mutex_lock(&g_m);
        changed = g_changed_ms;
        pthread_mutex_unlock(&g_m);
        if (mono_ms() - changed >= quiet_ms)
            return;
        usleep(100000);
    }
    say("usb: the iPhone kept re-connecting for %u s", max_s);
}

/* the first instance (from `first` on) matching cfg / ifc (any: ~0u) we can attach to; removed ones are skipped. An
 * EBUSY refusal is noted in g_busy / g_busy_inst. */
struct usbd_device* attach(struct usb* u, unsigned first, unsigned cfg, unsigned ifc, usbd_device_instance_t* used)
{
    unsigned i;
    const unsigned n = count();
    for (i = first; i < n; ++i) {
        struct usbd_device* dev = 0;
        usbd_device_instance_t inst;
        int rc, removed_already;
        pthread_mutex_lock(&g_m);
        inst = g_inst[i];
        removed_already = g_removed[i];
        pthread_mutex_unlock(&g_m);
        if (removed_already || (cfg != ~0u && inst.config != cfg) || (ifc != ~0u && inst.iface != ifc))
            continue;
        rc = usbd_attach(u->conn, &inst, 0, &dev);
        if (rc == EOK) {
            if (used)
                *used = inst;
            g_devno = inst.devno;
            g_path = inst.path;
            g_gen = inst.generation;
            return dev;
        }
        /* diagnostic: what kind of failure (a device that is already gone also ends as "every interface of the
         * iPhone is held") */
        if (rc == EBUSY)
            ++g_att_busy;
        else if (rc == ENODEV)
            ++g_att_gone;
        else
            ++g_att_other;
        if (rc == EBUSY) {
            g_busy = 1;
            g_busy_inst = inst;
        }
        if (!usb_quiet)
            say("usb: attach to device %u configuration %u interface %u: %s (%d)", (unsigned)inst.devno,
                (unsigned)inst.config, (unsigned)inst.iface, strerror(rc), rc);
    }
    return 0;
}
