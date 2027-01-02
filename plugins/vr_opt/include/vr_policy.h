/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
#ifndef VR_OPT_POLICY_H
#define VR_OPT_POLICY_H
#include "port_stabilizer_guide.h"

/* Complete, named Port profiles. No raw controller settings. */
enum {
    VR_STOCK = SG_ENABLE | SG_PARAMETERS,
    VR_HOLD  = VR_STOCK | SG_HOLD_CENTER,
    VR_STILL = VR_HOLD | SG_SLOW_DRIFT
};

typedef struct {
    int32_t motion, travel;
    uint32_t motion_path, travel_path, moving;
    int16_t previous;
} VrAxis;
typedef struct {
    VrAxis axis[2];
    uint64_t began, last_report, follow_until;
    uint32_t samples, fast_count, burst, dark, bulb, coherent;
    uint64_t last_shot, last_event, fast_until, quiet_after, last_window, blank_since;
} VrPolicy;

void vr_observe(VrPolicy *p, const SgEvent *e, uint32_t hz, uint64_t now_ms);
int vr_consume(VrPolicy *p, const SgEvents *batch, uint32_t hz, uint64_t now_ms);
int vr_quiet(const VrPolicy *p, uint64_t now_ms);
int vr_unpaired_blank(const VrPolicy *p, uint64_t now_ms);
uint32_t vr_profile(const VrPolicy *p, uint64_t now_ms);
#endif
