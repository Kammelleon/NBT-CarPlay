/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* the driving side and the Android Auto DPI, decided before every session */
#include <sys/stat.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/supervisor/car_config.h"
#include "core/contract/ram3_car.h"

/* the car's driving side (CarPlay's dock and Android Auto's rail sit on the driver's side), decided before every
 * session (see apps/supervisor/README.md, Driving side) */
#define DRIVE_SIDE_FILE RAM3_DRIVE_SIDE
#define DRIVE_SIDE_CAR RAM3_DRIVE_SIDE_CAR
#define DRIVE_SIDE_PKG "/var/opt/hmi/data/rw/NbtAndroidAutoRT/drive-side"
int g_side_env = -1;   /* NBT_DRIVE_SIDE as native_service was started with it (read once: we set it after) */

/* 0 left, 1 right, -1 neither */
int side_word(const char* t)
{
    if (!t)
        return -1;
    while (*t == ' ' || *t == '\t')
        ++t;
    if (!strncmp(t, "left", 4))
        return 0;
    if (!strncmp(t, "right", 5))
        return 1;
    return -1;
}

static int side_file(const char* path)
{
    char b[32];
    int side = -1;
    FILE* f = fopen(path, "r");
    if (f) {
        if (fgets(b, sizeof(b), f))
            side = side_word(b);
        fclose(f);
    }
    return side;
}

void drive_side(void)
{
    static int last = -1;
    static const char* last_from = "";
    int side;
    const char* from;
    if (g_side_env >= 0) {
        side = g_side_env;
        from = "NBT_DRIVE_SIDE";
    } else if ((side = side_file(DRIVE_SIDE_PKG)) >= 0)
        from = "package file drive-side";
    else if ((side = side_file(DRIVE_SIDE_CAR)) >= 0)
        from = "the car";
    else {
        side = 0;
        from = "default (not known from the car)";
    }
    setenv("NBT_DRIVE_SIDE", side ? "right" : "left", 1);
    setenv("NBT_DRIVER_POSITION", side ? "1" : "0", 1);
    if (side != last || strcmp(from, last_from)) {
        FILE* f = fopen(DRIVE_SIDE_FILE ".tmp", "w");
        if (f) {
            fprintf(f, "%s\nfrom=%s\n", side ? "right" : "left", from);
            fclose(f);
            chmod(DRIVE_SIDE_FILE ".tmp", 0644);
            rename(DRIVE_SIDE_FILE ".tmp", DRIVE_SIDE_FILE);
        }
        printf("[native] driving side: %s-hand drive (%s)\n", side ? "right" : "left", from);
        last = side;
        last_from = from;
    }
}

/* the density of the phone's interface in the service discovery, decided before every Android Auto session (see
 * apps/supervisor/README.md, Android Auto DPI) */
#define DPI_PKG "/var/opt/hmi/data/rw/NbtAndroidAutoRT/interface-dpi"
char g_dpi_env[16];   /* NBT_VID_DPI as native_service was started with it (read once: we set it after) */

void interface_dpi(void)
{
    static char last[16];
    char b[32];
    int dpi = 0;
    FILE* f = fopen(DPI_PKG, "r");
    if (f) {
        if (fgets(b, sizeof(b), f))
            dpi = atoi(b);
        fclose(f);
    }
    if (dpi >= 60 && dpi <= 400)
        snprintf(b, sizeof(b), "%d", dpi);
    else {
        dpi = 0;
        snprintf(b, sizeof(b), "%s", g_dpi_env);
    }
    if (b[0])
        setenv("NBT_VID_DPI", b, 1);
    else
        unsetenv("NBT_VID_DPI");
    if (strcmp(b, last)) {
        printf("[native] Android Auto DPI: %s (%s)\n", b[0] ? b : "the core's default",
               dpi ? "package file interface-dpi" : "as native_service was started");
        snprintf(last, sizeof(last), "%s", b);
    }
}
