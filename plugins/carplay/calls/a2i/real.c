/* SPDX-License-Identifier: GPL-3.0-only
 * libnbt_a2i_shim.so: forwards the calls it does not change to the car's own library */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/calls/a2i/shim.h"

open_fn r_open;

close_fn r_close;

write_fn r_write;

buffer_fn r_buffer;

handle_fn r_notification, r_start, r_stop;

TRAMP(A2I_Client_GetDeviceInformation)

TRAMP(A2I_Client_GetErrorDescription)

TRAMP(A2I_Client_GetNotification_AllBuffer)

TRAMP(A2I_Client_GetSampleRateTransferFlag)

TRAMP(A2I_Client_Out_Drain)

TRAMP(A2I_Client_Out_Flush)

TRAMP(A2I_Client_Out_GetEvent)

TRAMP(A2I_Client_Out_GetPosition)

TRAMP(A2I_Client_Out_Pause)

TRAMP(A2I_Client_Out_Resume)

TRAMP(A2I_Client_SetVerbose)

/* the car's library, from a copy with another SONAME (else the run-time linker may hand back this library) */
static void* load_real(void)
{
    void* h = 0;
    int fd = open(REAL_LIB, O_RDONLY);
    if (fd >= 0) {
        struct stat st;
        char* d = 0;
        if (!fstat(fd, &st) && st.st_size > 0 && (d = (char*)malloc((size_t)st.st_size)) &&
            read(fd, d, (size_t)st.st_size) == st.st_size) {
            const size_t n = (size_t)st.st_size, k = sizeof(OLD_SONAME);   /* with the terminating 0 */
            size_t i;
            int changed = 0, out;
            for (i = 0; i + k <= n; ++i)
                if (!memcmp(d + i, OLD_SONAME, k) && (i == 0 || d[i - 1] == 0)) {
                    memcpy(d + i, NEW_SONAME, k);
                    ++changed;
                }
            out = open(REAL_COPY, O_WRONLY | O_CREAT | O_TRUNC, 0755);
            if (out >= 0) {
                const int ok = write(out, d, n) == (ssize_t)n;
                close(out);
                if (ok) {
                    h = dlopen(REAL_COPY, RTLD_NOW | RTLD_LOCAL);
                    lg("the car's library as %s (%d name(s) changed): %s", REAL_COPY, changed, h ? "loaded" : dlerror());
                }
            }
        }
        free(d);
        close(fd);
    }
    if (!h) {
        h = dlopen(REAL_LIB, RTLD_NOW | RTLD_LOCAL);
        lg("the car's library %s: %s", REAL_LIB, h ? "loaded" : dlerror());
    }
    return h;
}

static void* sym(void* h, const char* name)
{
    void* p = dlsym(h, name);
    if (!p)
        lg("%s: not in the car's library", name);
    return p;
}

static void init(void)
{
    void* h = load_real();
    if (!h) {
        lg("FAILED: no car library, natp has no audio");
        return;
    }
    r_open = (open_fn)sym(h, "A2I_Client_Open");
    if ((void*)r_open == (void*)A2I_Client_Open) {
        lg("FAILED: the run-time linker returned this library for the car's");
        r_open = 0;
        return;
    }
    r_close = (close_fn)sym(h, "A2I_Client_Close");
    r_write = (write_fn)sym(h, "A2I_Client_Out_Write");
    r_buffer = (buffer_fn)sym(h, "A2I_Client_GetBuffer");
    r_notification = (handle_fn)sym(h, "A2I_Client_GetNotification");
    r_start = (handle_fn)sym(h, "A2I_Client_Start");
    r_stop = (handle_fn)sym(h, "A2I_Client_Stop");
#define S(n) r_##n = sym(h, #n)
    S(A2I_Client_GetDeviceInformation);
    S(A2I_Client_GetErrorDescription);
    S(A2I_Client_GetNotification_AllBuffer);
    S(A2I_Client_GetSampleRateTransferFlag);
    S(A2I_Client_Out_Drain);
    S(A2I_Client_Out_Flush);
    S(A2I_Client_Out_GetEvent);
    S(A2I_Client_Out_GetPosition);
    S(A2I_Client_Out_Pause);
    S(A2I_Client_Out_Resume);
    S(A2I_Client_SetVerbose);
#undef S
}

const char* g_target = "input_stereo_4";

__attribute__((constructor)) static void shim_start(void)
{
    const char* t = getenv("NBT_A2I_SHIM_TARGET");
    if (t && *t)
        g_target = t;
    lg("loaded (target %s)", g_target);
    init();
}
