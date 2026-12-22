#include "af_codec_gate_core.h"

static afcg_state stock(bool enabled)
{
    const afcg_state result = { .master_enabled = enabled };
    return result;
}

static afcg_result result(afcg_reason request, afcg_reason fallback)
{
    const afcg_result r = { request, fallback };
    return r;
}

void afcg_init(afcg_state *state)
{
    if (state != NULL)
        *state = stock(false);
}

static bool is_stock(const afcg_request *r)
{
    return r->codec == AFCG_CODEC_STOCK && r->readout == AFCG_STOCK_READOUT &&
           !r->subject_overlay;
}

static bool same_mode(const afcg_request *a, const afcg_request *b)
{
    return a->codec == b->codec && a->readout == b->readout && a->af == b->af &&
           a->subject_overlay == b->subject_overlay && a->context_id == b->context_id &&
           a->width == b->width && a->height == b->height &&
           a->fps_num == b->fps_num && a->fps_den == b->fps_den &&
           a->bit_depth == b->bit_depth;
}

static afcg_reason mode_reason(const afcg_request *r)
{
    if (r == NULL)
        return AFCG_BAD_ARGUMENT;
    switch (r->codec) {
    case AFCG_CODEC_STOCK:
    case AFCG_PRORES_RAW:
    case AFCG_PRORES_RAW_HQ:
        if (r->readout == AFCG_OPEN_GATE)
            return AFCG_MODE_CONFLICT;
        if (r->readout != AFCG_STOCK_READOUT)
            return AFCG_BAD_MODE;
        break;
    case AFCG_H265_OPEN_GATE:
        if (r->readout == AFCG_STOCK_READOUT)
            return AFCG_MODE_CONFLICT;
        if (r->readout != AFCG_OPEN_GATE)
            return AFCG_BAD_MODE;
        break;
    default:
        return AFCG_BAD_MODE;
    }
    if (is_stock(r))
        return AFCG_OK;
    if (r->af != AFCG_AF_UNSPECIFIED && r->af != AFCG_AF_SINGLE_POINT &&
        r->af != AFCG_AF_OTHER)
        return AFCG_BAD_MODE;
    if (r->subject_overlay && r->af != AFCG_AF_SINGLE_POINT)
        return AFCG_AF_NOT_SINGLE_POINT;
    if (r->context_id == 0u || r->width == 0u || r->height == 0u ||
        r->fps_num == 0u || r->fps_den == 0u || r->bit_depth == 0u)
        return AFCG_BAD_MODE;
    return AFCG_OK;
}

static afcg_reason evaluate(const afcg_request *r, const afcg_evidence *e)
{
    const afcg_reason limit[AFCG_RAIL_COUNT] = {
        AFCG_SENSOR_LIMIT, AFCG_ENCODER_LIMIT, AFCG_MEDIA_LIMIT
    };
    const afcg_profile *p = NULL;
    size_t i;
    const afcg_reason mode = mode_reason(r);
    if (mode != AFCG_OK || is_stock(r))
        return mode;
    if (e == NULL || e->fresh != AFCG_YES || e->context_id != r->context_id)
        return AFCG_EVIDENCE_UNKNOWN;
    if (r->subject_overlay && e->subject_overlay_capability != AFCG_YES)
        return e->subject_overlay_capability == AFCG_NO ?
               AFCG_OVERLAY_UNSUPPORTED : AFCG_OVERLAY_UNKNOWN;
    if (e->profiles == NULL)
        return e->profile_count == 0u ? AFCG_PROFILE_UNKNOWN : AFCG_PROFILE_INVALID;
    for (i = 0; i < e->profile_count; ++i) {
        if (same_mode(r, &e->profiles[i].mode)) {
            if (p != NULL)
                return AFCG_PROFILE_AMBIGUOUS;
            p = &e->profiles[i];
        }
    }
    if (p == NULL)
        return AFCG_PROFILE_UNKNOWN;
    if (p->supported == AFCG_NO)
        return AFCG_PROFILE_UNSUPPORTED;
    if (p->supported != AFCG_YES)
        return AFCG_PROFILE_UNKNOWN;
    if (p->minimum_thermal != AFCG_THERMAL_WARM && p->minimum_thermal != AFCG_THERMAL_COOL)
        return AFCG_PROFILE_INVALID;
    if (e->thermal != AFCG_THERMAL_HOT && e->thermal != AFCG_THERMAL_WARM &&
        e->thermal != AFCG_THERMAL_COOL)
        return AFCG_THERMAL_UNKNOWN_REASON;
    if (e->thermal < p->minimum_thermal)
        return AFCG_THERMAL_LIMIT;
    for (i = 0; i < AFCG_RAIL_COUNT; ++i) {
        const afcg_budget *b = &e->budget[i];
        if (p->required_bps[i] == 0u)
            return AFCG_PROFILE_INVALID;
        if (b->available == AFCG_NO)
            return limit[i];
        if (b->available != AFCG_YES)
            return AFCG_BANDWIDTH_UNKNOWN;
        /* Check before subtracting; no addition, multiplies, wraparound or signed conversions. */
        if (b->reserved_bps > b->sustainable_bps ||
            p->required_bps[i] > b->sustainable_bps - b->reserved_bps)
            return limit[i];
    }
    return AFCG_OK;
}

static afcg_reason refresh_active(afcg_state *state, const afcg_evidence *evidence)
{
    afcg_reason why;
    if (!state->master_enabled || !state->custom_active)
        return AFCG_OK;
    why = evaluate(&state->effective, evidence);
    if (why != AFCG_OK)
        *state = stock(true);
    return why;
}

afcg_result afcg_apply(afcg_state *state, bool master_enabled,
                      const afcg_request *request, const afcg_evidence *evidence)
{
    afcg_reason why;
    if (state == NULL)
        return result(AFCG_BAD_ARGUMENT, AFCG_OK);
    if (!master_enabled) {
        *state = stock(false);
        return result(AFCG_OK, AFCG_OK);
    }
    why = evaluate(request, evidence);
    if (why != AFCG_OK)
        return result(why, refresh_active(state, evidence));
    if (is_stock(request)) {
        *state = stock(true);
    } else {
        const afcg_state next = { true, true, *request };
        *state = next;
    }
    return result(AFCG_OK, AFCG_OK);
}

afcg_result afcg_refresh(afcg_state *state, const afcg_evidence *evidence)
{
    if (state == NULL)
        return result(AFCG_BAD_ARGUMENT, AFCG_OK);
    return result(AFCG_OK, refresh_active(state, evidence));
}
