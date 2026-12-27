/* See guide_motion.h.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * An exposure command starts a burst when the last one is more than a second old. The first report after a shot
 * carries that shot's motion value; adding them up (trapezoids, times the time between shots) gives the drift.
 * In one long exposure, from the dark screen to the command at its end, every report counts.
 * The arithmetic and its order are those of the native version's handlers (c_shot, c_intake): tests/compare.c runs
 * both on the same input. */
#include "guide_motion.h"

void motion_init(struct motion *m, uint32_t tick_hz)
{
    uint8_t *p = (uint8_t *)m;
    for (uint32_t i = 0; i < sizeof *m; ++i) p[i] = 0u;
    m->hz = tick_hz;
}

static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static void shot(struct motion *m, const SgEvent *e)
{
    const uint64_t now = e->ticks;
    m->exposures++;
    if (m->shots == 1u && m->blank && !m->end && now - m->last_shot > m->hz * 3u / 10u) {
        m->end = 1u; m->blank_end = now;            /* the second command of one long exposure: its end */
        return;
    }
    if (!m->shots || now - m->last_shot > m->hz || m->end) {    /* a new burst */
        m->t0 = now; m->shots = 0; m->bursts++;
        m->have_prev = 0; m->sum_a = m->sum_b = 0;
        m->img_x = m->img_y = m->max_x = m->max_y = m->dot_x = m->dot_y = 0;
        m->log_n = 0; m->end = 0; m->blank_reports = 0; m->kept = 0; m->sensor_entries = 0;
        m->exposure_us = e->exposure_us;
    }
    m->last_shot = now; m->shots++;
    m->expect = 1u;
}

/* where the sensor is in each report of a pixel-shift burst: shows whether it moves while a frame is exposed */
static void position(struct motion *m, const SgEvent *e)
{
    const uint64_t now = e->ticks;
    if (!m->shots || now - m->last_shot > m->hz / 2u || !(e->flags & SG_F_PIXEL_SHIFT)) return;
    if (m->shots == 1u && m->expect) m->pos_n = 0;
    const uint32_t n = m->pos_n++;
    if (n >= GM_POSITIONS) return;
    m->pos[n] = (struct gm_pos){(uint16_t)((now - m->t0) * 1000u / m->hz), (uint8_t)m->shots,
                                (e->flags & SG_F_STEADY) != 0u, e->position[0], e->position[1]};
}

static uint32_t pair(int16_t lo, int16_t hi) { return (uint16_t)lo | (uint32_t)(uint16_t)hi << 16; }

static void report(struct motion *m, const SgEvent *e)
{
    const uint64_t now = e->ticks;
    m->last_report = now; m->reports++;
    position(m, e);
    const int every = !m->expect && m->shots == 1u && m->have_prev && m->blank && !m->end;
    if (!m->expect && !every) return;
    m->expect = 0;
    if (every) m->blank_reports++;
    const int32_t a = e->motion[0], b = e->motion[1];
    if (m->have_prev) {
        int64_t dt_us = (int64_t)((now - m->prev_t) * 1000000u / m->hz);
        if (dt_us > 1000000) dt_us = 1000000;
        m->sum_a += (int64_t)(m->prev_a + a) * dt_us;
        m->sum_b += (int64_t)(m->prev_b + b) * dt_us;
        m->img_x = (int32_t)(-(m->sum_a * GM_X) / GM_DIV);
        m->img_y = (int32_t)((m->sum_b * GM_Y) / GM_DIV);
        const int ax = m->img_x < 0 ? -m->img_x : m->img_x, ay = m->img_y < 0 ? -m->img_y : m->img_y;
        if (ax > m->max_x) m->max_x = ax;
        if (ay > m->max_y) m->max_y = ay;
        /* the dot shows where the camera points: opposite to the picture's shift */
        m->dot_x = clamp(-m->img_x / GM_PX_PER_DOT, -GM_DOT_MAX, GM_DOT_MAX);
        m->dot_y = clamp(-m->img_y / GM_PX_PER_DOT, -GM_DOT_MAX, GM_DOT_MAX);
    }
    m->prev_a = a; m->prev_b = b; m->prev_t = now; m->have_prev = 1u;
    if (m->log_n >= GM_LOG) return;
    struct gm_log *l = &m->log[m->log_n++];
    *l = (struct gm_log){(uint32_t)((now - m->t0) * 1000000u / m->hz), (int16_t)a, (int16_t)b, m->img_x, m->img_y};
    if (every) {                /* in a long exposure the log keeps where the sensor is, and the rotation's motion */
        l->x = (int32_t)pair(e->position[0], e->position[1]);
        l->y = (int32_t)pair(e->position[2], e->motion[2]);
        m->sensor_entries++;
    }
}

void motion_event(struct motion *m, const SgEvent *e)
{
    if (!m->hz) return;
    if (e->kind == SG_EV_EXPOSURE) shot(m, e);
    else if (e->kind == SG_EV_REPORT) report(m, e);
    else if (e->kind == SG_EV_BLANK) {
        /* Standby and menu blanking also arrive here, without an exposure being kept on screen. */
        m->blank = (e->flags & SG_F_KEPT) != 0u;
        if (m->blank) m->kept = 1u;
    }
    else if (e->kind == SG_EV_SHOW) m->blank = 0u;
}

int motion_inside(const struct motion *m)
{
    return m->img_x <= GM_LIMIT_PX && m->img_x >= -GM_LIMIT_PX && m->img_y <= GM_LIMIT_PX && m->img_y >= -GM_LIMIT_PX;
}
int motion_long(const struct motion *m) { return m->shots == 1u && m->blank && !m->end; }
