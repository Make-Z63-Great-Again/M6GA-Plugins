/* From the stabiliser's motion values to the dot: bursts, long exposures, drift.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#ifndef GUIDE_MOTION_H
#define GUIDE_MOTION_H
#include "port_stabilizer_guide.h"

/* calibration: picture pixels per unit of the motion value per frame of 112.5 ms, times 1000.
   Measured on one camera at 120 mm, 1/125 s, pixel shift: two pans (2026-12-15). */
#define GM_X          2876
#define GM_Y          2118
#define GM_DIV        225000000L        /* 2 (trapezoid) * 112500 us * 1000 */
#define GM_LIMIT_PX   640               /* the frame: picture pixels of drift from the first shot */
#define GM_PX_PER_DOT 10                /* picture pixels per screen pixel */
#define GM_DOT_MAX    67                /* the dot stays inside its square */
#define GM_LOG        128u
#define GM_POSITIONS  64u

struct gm_log { uint32_t t_us; int16_t a, b; int32_t x, y; };       /* the wire form of GUIDEn.DAT */
struct gm_pos { uint16_t ms; uint8_t shot, kind; int16_t x, y; };   /* the same */
struct motion {
    uint64_t hz, last_shot, last_report, t0, prev_t, blank_end;
    uint32_t exposures, reports, shots, bursts;
    uint32_t expect, have_prev;         /* expect: the next report belongs to the last shot */
    int32_t prev_a, prev_b;
    int64_t sum_a, sum_b;
    int32_t img_x, img_y, max_x, max_y; /* estimated picture shift from the first shot, pixels; the largest */
    int32_t dot_x, dot_y;               /* screen pixels from the frame's centre */
    uint32_t blank, end, kept;          /* one long exposure: dark screen asked for, its end command came */
    uint32_t blank_reports, sensor_entries;
    uint32_t log_n, pos_n, exposure_us;
    struct gm_log log[GM_LOG];
    struct gm_pos pos[GM_POSITIONS];
};
void motion_init(struct motion *m, uint32_t tick_hz);
void motion_event(struct motion *m, const SgEvent *e);
int motion_inside(const struct motion *m);          /* the frames so far can still be lined up */
int motion_long(const struct motion *m);            /* in a long exposure whose screen was to be dark */

/* the overlay for a dot position (guide_draw.c); layer: the size told by the Port. 0 when it does not fit. */
int guide_overlay(SgOverlay *o, uint32_t layer_width, uint32_t layer_height, int dot_x, int dot_y, int inside);
#endif
