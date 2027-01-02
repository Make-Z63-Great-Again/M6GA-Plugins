/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
#include "vr_policy.h"

static uint32_t mag(int32_t v) { return (uint32_t)(v < 0 ? -v : v); }

/* C201_VR_CHIP_RUNTIME, section 5. Each A/B report carries a motion increment
 * and a position. Their signs and scales need not match. Use a timed
 * window and compare straight-line travel with the total path on EACH
 * signal, not a fixed angular velocity or a presumed reporting rate. */
static void track(VrPolicy *p, const SgEvent *e, uint32_t hz, uint64_t now)
{
    if (!p->samples || e->ticks <= p->last_report ||
        e->ticks - p->last_report > hz / 10u || p->samples >= 64u) {
        if (!p->last_report || e->ticks <= p->last_report ||
            e->ticks - p->last_report > hz / 10u) p->coherent = 0;
        p->began = p->last_report = e->ticks;
        p->samples = 1;
        for (unsigned i = 0; i < 2; ++i) p->axis[i] = (VrAxis){.previous = e->position[i]};
        return;
    }
    ++p->samples;
    p->last_report = e->ticks;
    for (unsigned i = 0; i < 2; ++i) {
        VrAxis *a = &p->axis[i];
        int32_t delta = (int32_t)e->position[i] - a->previous;
        a->previous = e->position[i];
        a->motion += e->motion[i];
        a->motion_path += mag(e->motion[i]);
        a->moving += e->motion[i] != 0;
        a->travel += delta;
        a->travel_path += mag(delta);
    }
    if (p->samples < 5 || e->ticks - p->began < hz / 6u) return;
    uint32_t straight = 0;
    for (unsigned i = 0; i < 2; ++i) {
        const VrAxis *a = &p->axis[i];
        if (a->moving >= 4 && mag(a->motion) * 8u >= a->motion_path * 7u &&
            mag(a->travel) >= 24u && mag(a->travel) * 4u >= a->travel_path * 3u)
            /* Do not assume that motion and travel use the same sign.
             * Require each to keep its own sign across both windows. */
            straight |= 1u << (4u*i + 2u*(a->motion < 0) + (a->travel < 0));
    }
    /* A single sustained displacement also occurs when framing settles. */
    if ((p->coherent & straight) && e->ticks - p->last_window <= hz / 2u)
        p->follow_until = now + 4500u;
    p->coherent = straight;
    p->last_window = p->began = e->ticks;
    /* Re-use the endpoint. Otherwise a reversal exactly at the window
     * boundary drops both its displacement and its motion increment. */
    p->samples = 1;
    for (unsigned i = 0; i < 2; ++i) p->axis[i] = (VrAxis){.previous = e->position[i]};
}

/* Receipt time deliberately overestimates the interval to wait. The two
 * clocks are never subtracted from one another. The Port also interlocks
 * writes against the physical exposure. */
static void gap(VrPolicy *p, uint64_t now)
{
    uint64_t quiet = p->quiet_after > now + 1500u ? p->quiet_after : now + 1500u;
    *p = (VrPolicy){.follow_until = now + 4500u, .quiet_after = quiet,
                    .dark = p->dark, .bulb = p->bulb, .blank_since = p->blank_since};
}

void vr_observe(VrPolicy *p, const SgEvent *e, uint32_t hz, uint64_t now)
{
    if (p->last_event && e->ticks < p->last_event) gap(p, now);
    p->last_event = e->ticks;
    if (e->flags & SG_F_PIXEL_SHIFT) {
        p->follow_until = now + 4500u;
        p->samples = p->coherent = p->fast_count = 0;
    }
    if (e->kind == SG_EV_REPORT) {
        if (!(e->flags & SG_F_PIXEL_SHIFT)) track(p, e, hz, now);
        return;
    }
    if (e->kind == SG_EV_BLANK) {
        if (!p->dark) p->blank_since = now;
        p->dark = 1;
        return;
    }
    if (e->kind == SG_EV_SHOW) {
        p->dark = p->bulb = 0;
        p->quiet_after = now + 350u;
        return;
    }
    if (e->kind != SG_EV_EXPOSURE) return;
    /* Exposure duration is in microseconds, not a shutter menu index. */
    uint64_t length = ((uint64_t)e->exposure_us + 999u) / 1000u;
    if (!length || length > 900000u) {
        p->bulb = !p->bulb;
        length = p->bulb ? 900000u : 0u;
    } else p->bulb = 0;
    p->quiet_after = now + length + 350u;
    uint64_t dt = e->ticks - p->last_shot;
    if (!p->last_shot || dt > 5ull * hz) p->fast_count = 0;
    if (p->last_shot && dt && dt < hz / 4u) {
        if (p->burst < 3u) ++p->burst;
        if (p->burst >= 3u) p->follow_until = now + 4500u;
    } else p->burst = 1;
    p->last_shot = e->ticks;
    if (e->exposure_us && e->exposure_us <= 16667u) {
        if (p->fast_count < 2u) ++p->fast_count;
        p->fast_until = now + 10000u;
    } else if (p->fast_count < 2u || !e->exposure_us || e->exposure_us >= 62500u) {
        p->fast_count = 0;
    }
}

/* Validate the entire page before using any observation. */
int vr_consume(VrPolicy *p, const SgEvents *batch, uint32_t hz, uint64_t now)
{
    if (hz < 1000 || batch->count > SG_EVENTS_MAX ||
        batch->reserved[0] || batch->reserved[1]) return 0;
    for (unsigned i = 0; i < batch->count; ++i) {
        const SgEvent *e = &batch->event[i];
        if (e->kind < SG_EV_EXPOSURE || e->kind > SG_EV_SHOW ||
            e->reserved || (e->flags & ~(SG_F_PIXEL_SHIFT | SG_F_STEADY | SG_F_KEPT)) ||
            (e->kind != SG_EV_EXPOSURE && e->exposure_us)) return 0;
    }
    if (batch->lost) gap(p, now);
    for (unsigned i = 0; i < batch->count; ++i) vr_observe(p, &batch->event[i], hz, now);
    return 1;
}

int vr_quiet(const VrPolicy *p, uint64_t now)
{
    return !p->dark && now >= p->quiet_after;
}

/* If SHOW was lost, give the Port the lease back. Never infer that the
 * shutter is closed or issue another profile from a timeout alone. */
int vr_unpaired_blank(const VrPolicy *p, uint64_t now)
{
    return p->dark && now >= p->blank_since + 1500u && now >= p->quiet_after + 1000u;
}

uint32_t vr_profile(const VrPolicy *p, uint64_t now)
{
    if (now < p->follow_until) return VR_STOCK;
    return p->fast_count >= 2u && now < p->fast_until ? VR_HOLD : VR_STILL;
}
