/* Channel choice, low cut and gain. See recfx.h.
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include "recfx.h"
#pragma STDC FP_CONTRACT OFF

#define BLOCK 32u                            /* the limiter's step: 0.67 ms */

/* 4th order Butterworth high pass at 48 kHz, two sections: b0 (b1 = -2 b0, b2 = b0), a1, a2, times 2^30 */
static const int32_t cut[RFX_CUTS][2][3] = {
    {{0}},
    {{1063424113, -2126789916, 1053164711}, {1069426789, -2138794940, 1065170394}},
    {{1058317636, -2116504703, 1043024019}, {1067260364, -2134389055, 1060910578}},
    {{1048207635, -2096056014, 1023032702}, {1062910166, -2125456037, 1052442803}},
};
static const double gain[RFX_GAINS] = {1.0, 1.9952623149688795, 3.9810717055349722, 7.9432823472428150};

void rfx_reset(RfxState *s)
{
    for (uint32_t c = 0; c < 2; ++c) for (uint32_t i = 0; i < 2; ++i) s->z[c][i][0] = s->z[c][i][1] = 0;
    s->limit = 1.0;
    s->low24 = s->known = s->bare = 0;
}

static double section(const int32_t *f, double *z, double x)
{
    const double k = 1.0 / 1073741824.0;
    double b0 = f[0] * k, y = b0 * x + z[0];
    z[0] = -2.0 * b0 * x - f[1] * k * y + z[1];
    z[1] = b0 * x - f[2] * k * y;
    return y;
}

/* one block of samples as numbers with full scale 1 */
static void block(RfxState *s, const RfxSet *set, double (*v)[2], uint32_t n)
{
    if (set->channel)
        for (uint32_t i = 0; i < n; ++i) {
            double l = v[i][0], r = v[i][1];
            switch (set->channel) {
            case 1: r = l; break;
            case 2: l = r; break;
            case 3: l = r = 0.5 * (l + r); break;
            default: { double t = l; l = r; r = t; }
            }
            v[i][0] = l; v[i][1] = r;
        }
    if (set->cut)
        for (uint32_t c = 0; c < 2; ++c)
            for (uint32_t i = 0; i < n; ++i)
                v[i][c] = section(cut[set->cut][1], s->z[c][1], section(cut[set->cut][0], s->z[c][0], v[i][c]));
    if (set->gain) {
        double g = gain[set->gain], peak = 0;
        for (uint32_t i = 0; i < n; ++i)
            for (uint32_t c = 0; c < 2; ++c) {
                double a = v[i][c] < 0 ? -v[i][c] : v[i][c];
                if (a > peak) peak = a;
            }
        /* down within the block, back up over about a quarter of a second */
        double to = peak * g > 0.89 ? 0.89 / (peak * g) : 1.0, from = s->limit;
        if (to > from) to = from + (to - from) * 0.0028;
        double d = (to - from) / (n < 9u ? n : 8u);                          /* the way down takes 8 samples */
        for (uint32_t i = 0; i < n; ++i) {
            double m = to < from ? (i < 8u ? from + d * (i + 1u) : to) : from + (to - from) * (i + 1u) / n;
            for (uint32_t c = 0; c < 2; ++c) {
                double x = v[i][c] * g * m;
                v[i][c] = x > 0.97 ? 0.97 : x < -0.97 ? -0.97 : x;           /* what the 8 samples let through */
            }
        }
        s->limit = to;
    }
}

static int prepare(RfxState *s, const RfxSet *set)
{
    if (set->channel >= RFX_CHANNELS || set->cut >= RFX_CUTS || set->gain >= RFX_GAINS) return 0;
    if (set->cut != s->now.cut) for (uint32_t c = 0; c < 2; ++c) for (uint32_t i = 0; i < 2; ++i) s->z[c][i][0] = s->z[c][i][1] = 0;
    s->now = *set;
    return set->channel || set->cut || set->gain;
}

static inline int32_t rounded(double v) { return (int32_t)(v < 0 ? v - 0.5 : v + 0.5); }

void rfx_run16(RfxState *s, const RfxSet *set, int16_t *p, uint32_t frames)
{
    double v[BLOCK][2];
    if (!prepare(s, set)) return;
    for (; frames; ) {
        uint32_t n = frames < BLOCK ? frames : BLOCK;
        for (uint32_t i = 0; i < n; ++i) { v[i][0] = p[2u * i] / 32768.0; v[i][1] = p[2u * i + 1u] / 32768.0; }
        block(s, set, v, n);
        for (uint32_t i = 0; i < 2u * n; ++i) {
            int32_t o = rounded(v[i >> 1][i & 1u] * 32768.0);
            p[i] = (int16_t)(o > 32767 ? 32767 : o < -32768 ? -32768 : o);
        }
        p += 2u * n; frames -= n;
    }
}

void rfx_run32(RfxState *s, const RfxSet *set, int32_t *p, uint32_t frames)
{
    double v[BLOCK][2];
    if (!prepare(s, set)) return;
    /* a 24 bit value sits in the top or in the low part of its 32 bits, there with or without its sign in the top
       byte. A quiet start can look like the low kind, so every portion is looked at, and the filters follow when
       the answer changes. */
    uint32_t low = 0, sound = 0, wide = 0, bare = 0, sign = 0, before = s->low24;
    for (uint32_t i = 0; i < 2u * frames; ++i) {
        uint32_t u = (uint32_t)p[i], t = u >> 23;                            /* sign bit of 24 and all above it */
        sound |= u; low |= u & 0xffu;
        if (t == 1u) bare = 1;
        else if (t == 0x1ffu) sign = 1;
        else if (t) wide = 1;
    }
    if (wide || (bare && sign)) { s->low24 = 0; s->known = 1; }
    else if (!s->known) {
        if (!sound) return;                                                  /* digital silence */
        s->low24 = low != 0u;
        s->known = low != 0u;
    }
    if (s->low24 && (bare || sign)) s->bare = bare;
    if (s->low24 != before) {                                                /* full scale is another number now */
        double k = s->low24 ? 256.0 : 1.0 / 256.0;
        for (uint32_t c = 0; c < 2; ++c) for (uint32_t i = 0; i < 2; ++i) { s->z[c][i][0] *= k; s->z[c][i][1] *= k; }
        s->limit = 1.0;
    }
    const double full = s->low24 ? 8388608.0 : 2147483648.0;
    for (; frames; ) {
        uint32_t n = frames < BLOCK ? frames : BLOCK;
        for (uint32_t i = 0; i < 2u * n; ++i) {
            int32_t x = s->low24 ? (int32_t)((uint32_t)p[i] << 8) >> 8 : p[i];
            v[i >> 1][i & 1u] = x / full;
        }
        block(s, set, v, n);
        for (uint32_t i = 0; i < 2u * n; ++i) {
            double o = v[i >> 1][i & 1u] * full;
            int32_t r = o >= full - 1.0 ? (int32_t)(full - 1.0) : o <= -full ? (int32_t)-full : rounded(o);
            p[i] = s->low24 && s->bare ? (int32_t)((uint32_t)r & 0xffffffu) : r;
        }
        p += 2u * n; frames -= n;
    }
}
