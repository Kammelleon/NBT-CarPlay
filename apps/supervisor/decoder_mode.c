/* the decoder mode: the phones' picture shape and frame rate, nbt_decoder's command line */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include "apps/supervisor/decoder_mode.h"
#include "apps/supervisor/decoder.h"
#include "apps/supervisor/journal.h"
#include "apps/supervisor/phone_usb.h"
#include "apps/supervisor/status.h"
#include "apps/supervisor/words.h"

/* decoder.args: one line of extra arguments for nbt_decoder, after n of the service's own */
static void decoder_extra_args(Service* s, int n)
{
    FILE* f = fopen("decoder.args", "r");
    if (f) {
        if (fgets(s->ndecargs, sizeof(s->ndecargs), f)) {
            cut_line_end(s->ndecargs);
            words_split(s->ndecargs, s->ndargv + n, 24 - n);
        }
        fclose(f);
    }
}

/* nbt_decoder's command line for the decoder mode's shape and frame rate; returns its length */
static int decoder_argv(Service* s, int gsplit, int sharp, int want60)
{
    int n = 0;
    s->ndargv[n++] = "./nbt_decoder";
    s->ndargv[n++] = "--input";
    s->ndargv[n++] = "annexb.fifo";
    s->ndargv[n++] = "--ready";
    s->ndargv[n++] = "http.ready";
    if (gsplit) {
        s->ndargv[n++] = "--size";
        s->ndargv[n++] = "800x480";
    }
    if (sharp) {
        s->ndargv[n++] = "--rows";
        s->ndargv[n++] = "480";
    }
    /* decoder.hw: the car's own hardware H.264 decoder; decoder.hwfail (written by nbt_decoder when it gave up)
     * turns it off until the next boot */
    if (access("decoder.hw", F_OK) == 0) {
        if (access("decoder.hwfail", F_OK) == 0)
            printf("[native] decoder.hw: off until the next boot (decoder.hwfail)\n");
        else
            s->ndargv[n++] = "--hw";
    }
    if (want60) {
        s->ndargv[n++] = "--fps";
        s->ndargv[n++] = "60";
    }
    s->ndargv[n] = 0;
    return n;
}

/* the decoder mode's shape and frame rate for the phones, and nbt_decoder's command line */
static void decoder_setup(Service* s)
{
    int n;
    const int gsplit = s->right;
    const int want60 = access("decoder.60fps", F_OK) == 0;
    /* decoder.720 (full screen, the default unless decoder.800 exists): the phone draws a 1280x720 canvas with
     * its interface in the top 480 rows (inset 0,240,0,0) and nbt_decoder shows those rows 1:1 */
    const int sharp = !gsplit && access("decoder.720", F_OK) == 0;
    s->dmode_sharp = sharp;
    s->dmode_want60 = want60;
    s->center = s->right = s->res720 = 0;
    s->ana = !gsplit && !sharp;
    setenv("NBT_VID_RES", sharp ? "2" : "1", 1);
    setenv("NBT_VID_INSETS", sharp ? "0,240,0,0" : "0,0,0,0", 1);
    if (gsplit || sharp)
        unsetenv("NBT_VID_PAR");
    else
        setenv("NBT_VID_PAR", "16000", 0);
    if (want60)
        setenv("NBT_VID_FPS", "60", 1);
    n = decoder_argv(s, gsplit, sharp, want60);
    decoder_extra_args(s, n);
}

void decoder_mode(Service* s)
{
    /* decoder mode (optional): nbt_decoder decodes and shows the picture in iDrive's EARLYVIDEO window instead of
     * fifo_http, decode_runner and nbt_hwvideo (see README.md, Decoder mode) */
    s->dmode = s->hw && access("decoder.mode", F_OK) == 0 && access("nbt_decoder", X_OK) == 0;
    /* NBT_AA_BG_FOCUS=1 (decoder mode): no video is decoded while the page is not on screen and both phones send a
     * fresh key frame when it returns; decoder.bgvideo keeps decoding (see README.md, Decoder mode) */
    if (s->dmode && access("decoder.bgvideo", F_OK) != 0)
        setenv("NBT_AA_BG_FOCUS", "1", 1);
    else
        unsetenv("NBT_AA_BG_FOCUS");
    if (s->dmode)
        decoder_setup(s);
}

/* the previous run's nbt_decoder, the reboot flag and CarPlay mode */
void decoder_and_carplay(Service* s)
{
    keep_decoder(&s->ndec, s->ndargv, s->dmode);
    g_reboot = access("reboot.required", F_OK) == 0;   /* RAM: until the next boot */

    g_carplay = s->dmode && access("nbt_carplay", X_OK) == 0 && access("carplay.off", F_OK) != 0;
    if (g_carplay)
        printf("[native] CarPlay mode: an iPhone starts nbt_carplay\n");
    journal_add("mode decoder=%d carplay=%d", s->dmode, g_carplay);
}
