#ifndef M6GA_AF_OVERLAY_POLICY_H
#define M6GA_AF_OVERLAY_POLICY_H

#include <stdint.h>
#include "af_codec_gate_core.h"

#define FX_Z63_AF_OVERLAY_FEATURE_ID "af_subject_overlay"

typedef struct {
    afcg_state gate;
    afcg_reason reason;
    uint32_t stock_context;
    uint8_t cursor[4];
    uint64_t sampled_ms, advanced_ms[4];
} AfOverlayPolicy;

/* The observer authorizes one read of stock metadata only. It cannot
 * activate a capture plan or supply evidence to afcg_apply. */
int af_overlay_policy_observe(AfOverlayPolicy *state, uint32_t context,
                              const uint8_t cursor[4], uint64_t now_ms);
int af_overlay_policy_fresh(const AfOverlayPolicy *state, uint32_t context, uint64_t now_ms);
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
