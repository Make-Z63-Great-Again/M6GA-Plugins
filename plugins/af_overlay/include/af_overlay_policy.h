#ifndef M6GA_AF_OVERLAY_POLICY_H
#define M6GA_AF_OVERLAY_POLICY_H

#include <stdint.h>
#include "af_codec_gate_core.h"

#define FX_Z63_AF_OVERLAY_FEATURE_ID "af_subject_overlay"

typedef struct {
    afcg_state gate;
    afcg_reason reason;
} AfOverlayPolicy;

void af_overlay_policy_init(AfOverlayPolicy *state);
int af_overlay_policy_active(const AfOverlayPolicy *state, int allowed,
                             uint32_t selected);
void af_overlay_policy_selected(AfOverlayPolicy *state, int allowed,
                                uint32_t selected_on);
void af_overlay_policy_rollback(AfOverlayPolicy *state);
afcg_result af_overlay_policy_apply(AfOverlayPolicy *state, int enabled,
                                    const afcg_request *request,
                                    const afcg_evidence *evidence);
afcg_result af_overlay_policy_refresh(AfOverlayPolicy *state,
                                      const afcg_evidence *evidence);
afcg_reason af_overlay_policy_reason(const AfOverlayPolicy *state);

#endif
