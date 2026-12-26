#include "af_overlay_policy.h"

void af_overlay_policy_init(AfOverlayPolicy *state)
{
    if (!state)
        return;
    afcg_init(&state->gate);
    state->reason = AFCG_OK;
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
    if (!state)
        return;
    (void)afcg_apply(&state->gate, false, 0, 0);
    state->reason = AFCG_OK;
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
