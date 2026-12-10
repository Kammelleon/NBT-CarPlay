/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the AirPlay receiver, the car's icon for /info. */

/* Copyright (C) 2026 Valentin Radu */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "plugins/carplay/airplay/session.h"

#define OEM_DIR "/var/opt/hmi/data/rw/NbtAndroidAutoRT/"
/* a plain round icon */
static unsigned char* oem_icon_drawn(unsigned size, unsigned* out_n)
{
    unsigned char* px = (unsigned char*)malloc(4 * size * size);
    unsigned char* png;
    unsigned x, y;
    const double c = (size - 1) / 2.0, r = size / 2.0 - 1;
    if (!px)
        return 0;
    for (y = 0; y < size; ++y)
        for (x = 0; x < size; ++x) {
            unsigned char* p = px + 4 * (y * size + x);
            const double d = sqrt((x - c) * (x - c) + (y - c) * (y - c));
            double cover = r + 0.5 - d;   /* antialiased edge */
            const int ring = d > r - 5;
            cover = cover < 0 ? 0 : cover > 1 ? 1 : cover;
            p[0] = p[1] = p[2] = (unsigned char)(ring ? 200 : 32);
            p[3] = (unsigned char)(255 * cover);
        }
    png = png_rgba(size, px, out_n);
    free(px);
    return png;
}

static unsigned char* oem_icon_car(unsigned size, unsigned* out_n)
{
    static const char* const files[] = {"/fs/sda0/opt/mm/data/ipodlogo/bmw_310_168.logo",
                                        "/fs/sda0/opt/mm/data/ipodlogo/bmw_166_76.logo"};
    unsigned char* f = (unsigned char*)malloc(160 * 1024);
    unsigned char *px = 0, *png = 0;
    unsigned k, w = 0, h = 0, stride = 0, x, y;
    int n = -1, x0 = 1 << 30, y0 = 1 << 30, x1 = -1, y1 = -1;
    if (!f)
        return 0;
    for (k = 0; k < sizeof(files) / sizeof(files[0]); ++k) {
        n = file_read(files[k], f, 160 * 1024);
        if (n < 8)
            continue;
        w = get16le(f);
        h = get16le(f + 2);
        stride = get32le(f + 4);
        if (w >= 32 && h >= 32 && w <= 1024 && stride >= 2 * w && (unsigned)n >= 8 + stride * h)
            break;
        n = -1;
    }
    if (n < 0) {
        free(f);
        return 0;
    }
#define LOGO_PX(xx, yy) get16le(f + 8 + (yy) * stride + 2 * (xx))
    for (y = 0; y < h; ++y)   /* the dark outer ring's bounding box */
        for (x = 0; x < w; ++x) {
            const unsigned v = LOGO_PX(x, y);
            const unsigned luma = ((v >> 11) * 8 * 3 + ((v >> 5) & 63) * 4 * 6 + (v & 31) * 8) / 10;
            if (luma < 48) {
                if ((int)x < x0)
                    x0 = (int)x;
                if ((int)x > x1)
                    x1 = (int)x;
                if ((int)y < y0)
                    y0 = (int)y;
                if ((int)y > y1)
                    y1 = (int)y;
            }
        }
    if (x1 - x0 < 24 || y1 - y0 < 24 || !(px = (unsigned char*)malloc(4 * size * size))) {
        say("airplay: the car's logo %s: no round logo found in it", files[k]);
        free(f);
        return 0;
    }
    {
        const double cx = (x0 + x1 + 1) / 2.0, cy = (y0 + y1 + 1) / 2.0;
        const double r = ((x1 - x0 + 1) > (y1 - y0 + 1) ? (x1 - x0 + 1) : (y1 - y0 + 1)) / 2.0;
        const double scale = 2 * r / size;   /* source pixels per icon pixel */
        for (y = 0; y < size; ++y)
            for (x = 0; x < size; ++x) {
                unsigned sr = 0, sg = 0, sb = 0, in = 0, i, j;
                unsigned char* p = px + 4 * (y * size + x);
                for (j = 0; j < 4; ++j)
                    for (i = 0; i < 4; ++i) {
                        const double sx = cx - r + (x + (i + 0.5) / 4) * scale;
                        const double sy = cy - r + (y + (j + 0.5) / 4) * scale;
                        int ix = (int)sx, iy = (int)sy;
                        unsigned v;
                        if ((sx - cx) * (sx - cx) + (sy - cy) * (sy - cy) > r * r)
                            continue;   /* outside the circle: transparent */
                        ix = ix < 0 ? 0 : ix >= (int)w ? (int)w - 1 : ix;
                        iy = iy < 0 ? 0 : iy >= (int)h ? (int)h - 1 : iy;
                        v = LOGO_PX(ix, iy);
                        sr += (v >> 11) * 255 / 31;
                        sg += ((v >> 5) & 63) * 255 / 63;
                        sb += (v & 31) * 255 / 31;
                        ++in;
                    }
                p[0] = (unsigned char)(in ? sr / in : 0);
                p[1] = (unsigned char)(in ? sg / in : 0);
                p[2] = (unsigned char)(in ? sb / in : 0);
                p[3] = (unsigned char)(in * 255 / 16);
            }
        say("airplay: the car's logo from %s (%ux%u, its circle %.0f px across at %.0f,%.0f) as a %ux%u icon",
            files[k], w, h, 2 * r, cx, cy, size, size);
    }
#undef LOGO_PX
    png = png_rgba(size, px, out_n);
    free(px);
    free(f);
    return png;
}

void oem_icon(struct bp* d)
{
    static unsigned char* png;
    static unsigned png_n, w, h;
    char label[64] = "BMW";
    struct bp *icons, *icon;
    int n = file_read(OEM_DIR "carplay.oem-label", label, sizeof(label) - 1);
    if (n > 0) {
        label[n] = 0;
        label[strcspn(label, "\r\n")] = 0;
        if (!label[0])
            strcpy(label, "BMW");
    } else
        strcpy(label, "BMW");
    if (!png) {
        unsigned char* f = (unsigned char*)malloc(200 * 1024);
        n = f ? file_read(OEM_DIR "carplay.oem-icon.png", f, 200 * 1024) : -1;
        if (n > 24 && !memcmp(f, "\x89PNG", 4) && !memcmp(f + 12, "IHDR", 4) && get32(f + 16) >= 16 &&
            get32(f + 16) <= 192 && get32(f + 20) >= 16 && get32(f + 20) <= 192) {
            png = f;
            png_n = (unsigned)n;
            w = get32(f + 16);
            h = get32(f + 20);
            say("airplay: /info the car's icon from carplay.oem-icon.png (%ux%u, %u bytes)", w, h, png_n);
        } else {
            if (n > 0)
                say("airplay: carplay.oem-icon.png is no PNG of 16..192 px: the car's logo instead");
            free(f);
            png = oem_icon_car(120, &png_n);
            if (!png)
                png = oem_icon_drawn(120, &png_n);
            w = h = 120;
        }
    }
    if (!png)
        return;
    bp_set(d, "oemIconVisible", bp_bool(1));
    bp_set(d, "oemIconLabel", bp_str(label));
    icons = bp_set(d, "oemIcons", bp_array());
    icon = bp_add(icons, bp_dict());
    bp_set(icon, "imageData", bp_data(png, png_n));
    bp_set(icon, "widthPixels", bp_int(w));
    bp_set(icon, "heightPixels", bp_int(h));
    bp_set(icon, "prerendered", bp_bool(1));
    say("airplay: /info the car's icon \"%s\"", label);
}
