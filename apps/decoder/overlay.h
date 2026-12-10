/* the subpicture over the phone's picture: info box, volume popup, frame rate */
#ifndef DECODER_OVERLAY_H
#define DECODER_OVERLAY_H

#include <stdint.h>
#include "apps/decoder/panel.h"

/* the box as libnmsdk's subpicture, composited by our own stream's video mixer (see README.md, Info overlay) */
typedef int (*nv_sub_configure_fn)(void*, void*, const uint32_t*);   /* 21 SubPictureConfigure(h, {width, height}) */
typedef int (*nv_sub_palette_fn)(void*, void*, const uint8_t*);      /* 22 SubPicturePalette(h, 16 x {Y, Cr, Cb}) */
typedef int (*nv_sub_frame_fn)(void*, void*, int, const uint8_t*, uint64_t, uint64_t, void*);   /* 23 SubPictureFrame */
typedef int (*nv_sub_abort_fn)(void*, void*);                        /* 24 SubPictureAbort(h) */
enum { NV_SUB_CONFIGURE = 21, NV_SUB_PALETTE = 22, NV_SUB_FRAME = 23, NV_SUB_ABORT = 24 };
/* libnmsdk (2014) stream object: the subpicture's NVVA output surface (OnSubPictureConfigure) and the flag that puts
 * it into VideoRenderFrame's mixer (set by OnSubPictureFrame, cleared by OnSubPictureAbort); read for the log only */
enum { SUB_SURFACE_AT = 0x114, SUB_FLAG_AT = 0x1a8 };

/* The subpicture's palette (16 entries, one for everything in it): 0 = transparent (its colour unused), 1..9 = the
 * trip box, from its background to its text colour (sub_box), 10..15 = the volume popup's own colours (vol_draw). */
enum { SUB_BOX_FIRST = 1, SUB_BOX_STEPS = 9 };
enum { VOL_DARK = 10, VOL_LIGHT, VOL_EDGE, VOL_TRACK, VOL_CREAM, VOL_PALE };

struct subpicture_state {
    void* stream;   /* the stream the subpicture belongs to */
    int fw, fh;     /* its size: the stream's buffers */
    int x, y, flip;
    uint8_t* frame;   /* fw x fh, one byte per pixel (alpha << 4 | index), 0 = transparent */
    uint8_t box[PANEL_W * PANEL_H_MAX], last[PANEL_W * PANEL_H_MAX];
    int dirty;    /* the box composed since it was last put into the frame */
    int box_in;   /* the box is in the frame */
    int vol_in;   /* the volume popup is in the frame */
    int fps_in;   /* the frame rate overlay is in the frame */
    int live;     /* the frame is in the mixer (uploaded, not aborted) */
    int upload;   /* the frame changed */
};

/* the volume popup's state (vol_policy) */
struct volume_state {
    long seq;          /* the last line's number; -1 = none read yet (the first is only the starting point) */
    int level, max, muted, type;
    int fade;          /* the fade-out step in the frame, 0 = not fading */
    long long until;   /* shown until (monotonic ms), then faded out */
    long long read_at; /* the file is read at most every VOL_POLL_MS */
    int off;           /* decoder.novolume */
    unsigned shown;    /* how many times, for the log */
};

/* the frame rate overlay's state (fps_policy) */
enum { FPS_W = 232, FPS_H = 34, FPS_X = 12, FPS_Y = 12, FPS_RADIUS = 8 };
struct fps_state {
    int on;               /* decoder.showfps */
    int value;            /* the number in the frame, -1 none */
    int w, h;             /* the resolution in the frame */
    unsigned long last;   /* g_fps_shown at the last second */
    long long at;
};

/* where the overlays go: clear of the phone's navigation bar on the driver's side (see README.md, Overlay layout) */
enum { CP_NAVBAR_W = 140, AA_NAVBAR_W = 110, ALT_TRIP_DROP = 128, ALT_TRIP_INTO_BAR = 33 };
struct overlay_layout {
    int right;   /* the bar is on the right (right-hand drive) */
    int bar;     /* its width now (CarPlay's or Android Auto's) */
    int left;    /* the trip box on the left (decoder.altoverlay), else on the right */
};

enum { VOL_W = 540, VOL_H = 84, VOL_SHOW_MS = 3000, VOL_POLL_MS = 50 };
enum { VOL_ICON_X = 48, VOL_ICON_W = 22, VOL_ICON_H = 26 };
enum { VOL_BAR_X = 108, VOL_BAR_Y = 11, VOL_BAR_W = VOL_W - VOL_BAR_X - 50, VOL_BAR_H = 22, VOL_GLOW = 12 };
enum { VOL_TEXT_TOP = 40 };   /* the name's glyph box (its capitals from about 5 px lower) */
enum { VOL_RADIUS = PANEL_RADIUS, VOL_ALPHA = 12 };   /* corners as the box's; the panel's opacity (of 15) */
/* dismissed: faded out in VOL_FADE_STEPS uploads over VOL_FADE_MS */
enum { VOL_FADE_MS = 300, VOL_FADE_STEPS = 6 };

int round_cover(int col, int row, int w, int h, double r0, double inset);
extern unsigned g_bg_r, g_bg_g, g_bg_b, g_bg_a;
extern struct subpicture_state g_sub;
extern struct volume_state g_vol;
extern struct fps_state g_fps;
extern struct overlay_layout g_lay;
void sub_ycrcb(double r, double g, double b, uint8_t out[3]);
extern int g_sub_mixer;
int panel_possible(int w, int out_h);
void sub_mixer(int w, int h, int buf_w, int out_h);
extern char g_panel_size[16];
void panel_geometry(void);
void panel_reset_for_reconfigure(void);
void panel_open(void);
void sub_put(int x, int y, int w, int h, const uint8_t* src);
void sub_commit(void);
void box_put(void);
void box_take(void);
extern uint8_t g_vol_faded[VOL_W * VOL_H];
extern uint8_t g_vol_px[VOL_W * VOL_H];
extern uint8_t g_vol_text[VOL_W * VOL_H];
int vol_x(void);
int vol_y(void);
extern uint8_t g_vol_base[VOL_W * VOL_H];
extern int g_vol_base_muted, g_vol_base_type;
void vol_base(int muted, int type);
void vol_take(void);
extern uint8_t g_fps_px[FPS_W * FPS_H];
int fps_x(void);
int fps_y(void);
void fps_policy(long long now);
void settings_poll(long long now);
void panel_policy(void);
void panel_files_at_start(void);

#endif
