/* the mode files of the old experimental modes, the gate and the hardware video path */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "apps/supervisor/modes.h"
#include "apps/supervisor/words.h"

void read_shadow(Service* s)
{
    /* old experimental mode: shadow.path names a file under /fs/usb0/ that nbt_live_file shadows with the live H.264
     * for the stock USB player; fifo_http, native_frames and decode_runner are not started (attic branch) */
    s->shadow[0] = 0;
    {
        FILE* f = fopen("shadow.path", "r");
        if (f) {
            if (fgets(s->shadow, sizeof(s->shadow), f)) {
                size_t n = strlen(s->shadow);
                while (n && (s->shadow[n - 1] == '\n' || s->shadow[n - 1] == '\r' || s->shadow[n - 1] == ' '))
                    s->shadow[--n] = 0;
                if ((strncmp(s->shadow, "/fs/usb0/", 9) && strncmp(s->shadow, "/fs/pfs0/", 9)) || n <= 9)
                    s->shadow[0] = 0;
            }
            fclose(f);
        }
    }
    s->live = s->shadow[0] != 0;
}

void read_wal(Service* s)
{
    /* old experimental mode: wal.args present means nbt_wal_present (decoded picture as a WAL sprite, arguments from
     * that file) replaces native_frames (attic branch) */
    s->walargs[0] = 0;
    {
        FILE* f = fopen("wal.args", "r");
        if (f) {
            s->wal = 1;
            if (fgets(s->walargs, sizeof(s->walargs), f))
                cut_line_end(s->walargs);
            fclose(f);
        }
    }
    if (s->wal) {
        s->wargv[0] = "./nbt_wal_present";
        words_split(s->walargs, s->wargv + 1, 15);
    }
}

/* gate.mode and the picture modes of the hardware video path (see README.md, Picture modes) */
void picture_modes(Service* s)
{
    s->gate = access("gate.mode", F_OK) == 0;
    /* hardware video mode (hw.mode): the decoder renders into the stock video window, nbt_hwvideo asks VideoApp to
     * show it in front of iDrive; takes precedence over wal.args */
    s->hw = access("hw.mode", F_OK) == 0 && access("nbt_hwvideo", X_OK) == 0;
    /* res720 (hardware mode only): the phone sends 1280x720 and draws into rows 0..479, the decoder crops these
     * rows; the capture stays 800x480 */
    s->res720 = s->hw && access("res720", F_OK) == 0;
    if (s->res720) {
        setenv("NBT_VID_RES", "2", 1);
        setenv("NBT_VID_INSETS", "0,240,0,0", 1);
    }
    /* center800 (hardware mode only, wins over res720): the whole 800x480 canvas 1:1 in the middle of the 1280x480
     * display, black bars of 240 px left and right */
    s->center = s->hw && access("center800", F_OK) == 0;
    /* split800: the same 1:1 picture at the left edge (0..799); iDrive stays visible on the right 480 px, where its
     * split screen sits (the "16:9" mode of the HMI page) */
    s->right = s->hw && !s->center && access("split800", F_OK) == 0;
    if (s->right)
        s->center = 1;
    if (s->center) {
        s->res720 = 0;
        setenv("NBT_VID_RES", "1", 1);
        setenv("NBT_VID_INSETS", "0,0,0,0", 1);
    }
    /* anamorph (hardware mode only): the phone is told pixels are 1.6x wider than tall (pixel_aspect_ratio_e4 =
     * 16000) and the GPU stretches 800 to 1280 horizontally only (the "wide" mode of the HMI page) */
    s->ana = s->hw && !s->center && access("anamorph", F_OK) == 0;
    if (s->ana) {
        s->res720 = 0;
        setenv("NBT_VID_RES", "1", 1);
        setenv("NBT_VID_INSETS", "0,0,0,0", 1);
        setenv("NBT_VID_PAR", "16000", 0);
    }
}
