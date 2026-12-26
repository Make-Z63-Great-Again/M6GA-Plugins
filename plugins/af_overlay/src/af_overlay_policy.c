#include "af_overlay_policy.h"

void af_overlay_policy_init(AfOverlayPolicy *state)
{
    if (!state)
        return;
    *state = (AfOverlayPolicy){0};
    afcg_init(&state->gate);
}

int af_overlay_policy_fresh(const AfOverlayPolicy *state, uint32_t context, uint64_t now_ms)
{
    if (!state || !state->gate.master_enabled || state->gate.custom_active || !context ||
        state->stock_context != context || now_ms - state->sampled_ms >= 500u) return 0;
    for (unsigned i = 0; i < 4; ++i)
        if (!state->advanced_ms[i] || now_ms - state->advanced_ms[i] >= 2000u) return 0;
    return 1;
}

int af_overlay_policy_observe(AfOverlayPolicy *state, uint32_t context,
                              const uint8_t cursor[4], uint64_t now_ms)
{
    if (!state || !state->gate.master_enabled || state->gate.custom_active ||
        !context || !cursor || !now_ms) return 0;
    /* The stock monitor runs every second. Repeated reads are not samples. */
    const int baseline = context != state->stock_context || now_ms - state->sampled_ms >= 500u;
    for (unsigned i = 0; i < 4; ++i) {
        if (cursor[i] >= 4u) {
            state->stock_context = 0u;
            return 0;
        }
        if (baseline) state->advanced_ms[i] = 0u;
        else if (state->cursor[i] != cursor[i]) {
            if (cursor[i] != ((state->cursor[i] + 1u) & 3u)) {
                state->stock_context = 0u;
                return 0;
            }
            state->advanced_ms[i] = now_ms;
        }
        state->cursor[i] = cursor[i];
    }
    state->stock_context = context;
    state->sampled_ms = now_ms;
    return af_overlay_policy_fresh(state, context, now_ms);
}

int af_overlay_policy_active(const AfOverlayPolicy *state, int allowed,
                             uint32_t selected)
{
    if (!state || !allowed || !selected || !state->gate.custom_active)
        return 0;
    return state->gate.effective.af == AFCG_AF_SINGLE_POINT &&
           state->gate.effective.subject_overlay;
}

void af_overlay_policy_selected(AfOverlayPolicy *state, int allowed,
                                uint32_t selected_on)
{
    if (!state)
        return;
    state->stock_context = 0u;
    if (!allowed || !selected_on) {
        (void)afcg_apply(&state->gate, false, 0, 0);
        state->reason = AFCG_OK;
    } else {
        state->gate.master_enabled = true;
        state->gate.custom_active = false;
        state->reason = AFCG_EVIDENCE_UNKNOWN;
    }
}

void af_overlay_policy_rollback(AfOverlayPolicy *state)
{
    af_overlay_policy_selected(state, 0, 0u);
}

afcg_result af_overlay_policy_apply(AfOverlayPolicy *state, int enabled,
                                    const afcg_request *request,
                                    const afcg_evidence *evidence)
{
    if (!state) {
        const afcg_result bad = {AFCG_BAD_ARGUMENT, AFCG_OK};
        return bad;
    }
    const afcg_result result =
        afcg_apply(&state->gate, enabled != 0, request, evidence);
    if (result.request_reason != AFCG_OK)
        state->reason = result.request_reason;
    else if (result.fallback_reason != AFCG_OK)
        state->reason = result.fallback_reason;
    else
        state->reason = AFCG_OK;
    return result;
}

afcg_result af_overlay_policy_refresh(AfOverlayPolicy *state,
                                      const afcg_evidence *evidence)
{
    if (!state) {
        const afcg_result bad = {AFCG_BAD_ARGUMENT, AFCG_OK};
        return bad;
    }
    const afcg_result result = afcg_refresh(&state->gate, evidence);
    if (result.fallback_reason != AFCG_OK)
        state->reason = result.fallback_reason;
    else if (result.request_reason == AFCG_OK && state->gate.custom_active)
        state->reason = AFCG_OK;
    return result;
}

afcg_reason af_overlay_policy_reason(const AfOverlayPolicy *state)
{
    return state ? state->reason : AFCG_BAD_ARGUMENT;
}
