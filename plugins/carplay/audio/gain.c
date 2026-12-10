/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the gain and the limiter of the audio outputs */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/audio/engine.h"

#define GAIN_FILE "/var/opt/hmi/data/rw/NbtAndroidAutoRT/audio-gain"

#define GAIN_LIVE RAM3_GAIN

static const int k_gain_q12[17] = {
    258, 365, 516, 728, 1029, 1453, 2053, 2900, 4096,
    5786, 8173, 11544, 16306, 23034, 32536, 45958, 64917
};   /* 10^(dB/20) x 4096, -24 .. +24 dB */

volatile int g_gain_q12 = 4096;

/* Exact LR2 crossover at 250 Hz / 48 kHz (Direct Form II Transposed; LP + (-HP) is 0.0000 dB flat) */
#define LR2_B0L  0.000259224668422

#define LR2_B1L  0.000518449336843

#define LR2_B2L  0.000259224668422

#define LR2_B0H  0.968058313599221

#define LR2_B1H -1.936116627198442

#define LR2_B2H  0.968058313599221

#define LR2_A1  -1.935598177861599

#define LR2_A2   0.936635076535285

#define LIM_CEIL 31500.0

struct gain_lim g_main_lim, g_prompt_lim;

void lim_reset(struct gain_lim* lim, double init_gain)
{
    memset(lim, 0, sizeof(*lim));
    lim->gain_smooth = init_gain > 0.0 ? init_gain : 1.0;
    lim->inited = 1;
}

static double lim_softclip(double x, double ceil, double knee)
{
    const double t = knee * ceil;
    const double r = ceil - t;
    const double a = x < 0.0 ? -x : x;
    double u, u2, y;
    if (a <= t)
        return x;
    u = (a - t) / r;
    if (u >= 3.0)
        y = ceil;
    else {
        u2 = u * u;
        y = t + r * (u * (27.0 + u2) / (27.0 + 9.0 * u2));
    }
    return x < 0.0 ? -y : y;
}

/* Run LR2 crossover continuously so crossing 0 dB is phase-continuous and click-free */
static void lim_crossover(struct gain_lim* lim, double in_l, double in_r, double* l_lp, double* l_hp, double* r_lp,
                          double* r_hp)
{
    *l_lp = LR2_B0L * in_l + lim->ll1;
    lim->ll1 = LR2_B1L * in_l - LR2_A1 * *l_lp + lim->ll2;
    lim->ll2 = LR2_B2L * in_l - LR2_A2 * *l_lp;
    *l_hp = -(LR2_B0H * in_l + lim->lh1);
    lim->lh1 = LR2_B1H * in_l + LR2_A1 * *l_hp + lim->lh2;
    lim->lh2 = LR2_B2H * in_l + LR2_A2 * *l_hp;
    *r_lp = LR2_B0L * in_r + lim->rl1;
    lim->rl1 = LR2_B1L * in_r - LR2_A1 * *r_lp + lim->rl2;
    lim->rl2 = LR2_B2L * in_r - LR2_A2 * *r_lp;
    *r_hp = -(LR2_B0H * in_r + lim->rh1);
    lim->rh1 = LR2_B1H * in_r + LR2_A1 * *r_hp + lim->rh2;
    lim->rh2 = LR2_B2H * in_r + LR2_A2 * *r_hp;
}

/* the band's peak envelope: up at once, 40 ms release at 48 kHz */
static void lim_follow(double* env, double a)
{
    if (a > *env)
        *env = a;
    else
        *env += (a - *env) * (1.0 / 1920.0);
}

void lim_process(struct gain_lim* lim, int* l, int* r, int gain_q12)
{
    const double target_g = (double)gain_q12 / 4096.0;
    const double in_l = (double)(*l), in_r = (double)(*r);
    double l_lp, l_hp, r_lp, r_hp, fl, fr;
    if (!lim->inited)
        lim_reset(lim, target_g);
    lim->gain_smooth += (target_g - lim->gain_smooth) * (1.0 / 960.0);
    lim_crossover(lim, in_l, in_r, &l_lp, &l_hp, &r_lp, &r_hp);
    if (lim->gain_smooth <= 1.0) {
        lim->env_l *= (1.0 - 1.0 / 1920.0);
        lim->env_h *= (1.0 - 1.0 / 1920.0);
        fl = (l_lp + l_hp) * lim->gain_smooth;
        fr = (r_lp + r_hp) * lim->gain_smooth;
    } else {
        const double g = lim->gain_smooth;
        const double xl_l = l_lp * g, xl_r = r_lp * g;
        const double xh_l = l_hp * g, xh_r = r_hp * g;
        const double al_l = fabs(xl_l), al_r = fabs(xl_r);
        const double ah_l = fabs(xh_l), ah_r = fabs(xh_r);
        const double al = al_l > al_r ? al_l : al_r;
        const double ah = ah_l > ah_r ? ah_l : ah_r;
        double gl, gh, bl_l, bl_r, bh_l, bh_r, ml, mr;
        lim_follow(&lim->env_l, al);
        lim_follow(&lim->env_h, ah);
        gl = lim->env_l > 16000.0 ? sqrt(16000.0 / lim->env_l) : 1.0;
        gh = lim->env_h > 16000.0 ? sqrt(16000.0 / lim->env_h) : 1.0;
        bl_l = lim_softclip(xl_l * gl, 20000.0, 0.60);
        bl_r = lim_softclip(xl_r * gl, 20000.0, 0.60);
        bh_l = lim_softclip(xh_l * gh, 24000.0, 0.65);
        bh_r = lim_softclip(xh_r * gh, 24000.0, 0.65);
        ml = lim_softclip(bl_l + bh_l, LIM_CEIL, 0.82);
        mr = lim_softclip(bl_r + bh_r, LIM_CEIL, 0.82);
        if (g < 1.25) {
            const double wet = (g - 1.0) * 4.0;
            const double dl = lim_softclip((l_lp + l_hp) * g, LIM_CEIL, 0.85);
            const double dr = lim_softclip((r_lp + r_hp) * g, LIM_CEIL, 0.85);
            fl = dl + (ml - dl) * wet;
            fr = dr + (mr - dr) * wet;
        } else {
            fl = ml;
            fr = mr;
        }
    }
    *l = (int)(fl >= 0.0 ? fl + 0.5 : fl - 0.5);
    *r = (int)(fr >= 0.0 ? fr + 0.5 : fr - 0.5);
}

/* every 50 ms from nbt_carplay's watch thread: checks RAM live-scroll override first, falls back to flash every 1 s */
void audio_gain_poll(void)
{
    static long long next_live, next_flash;
    static int last = 4096, was_live = 0;
    const long long now = ms_now();
    char b[16];
    int n, g = 4096, db = 0, have = 0;
    if (now < next_live)
        return;
    next_live = now + 50;
    n = file_read(GAIN_LIVE, b, sizeof(b) - 1);
    if (n > 0) {
        was_live = 1;
        have = 1;
    } else if (was_live || now >= next_flash) {
        was_live = 0;
        next_flash = now + 1000;
        n = file_read(GAIN_FILE, b, sizeof(b) - 1);
        have = 1;
    }
    if (!have)
        return;
    if (n > 0) {
        b[n] = 0;
        db = atoi(b);
        if (db < -24)
            db = -24;
        if (db > 24)
            db = 24;
        g = k_gain_q12[(db + 25) / 3];
    }
    if (g != last) {
        say("audio: level x%.2f (%d dB in the settings)", g / 4096.0, n > 0 ? db : 0);
        last = g;
    }
    g_gain_q12 = g;
}
