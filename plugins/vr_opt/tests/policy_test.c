/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
#include <assert.h>
#include <stdint.h>
#include "vr_policy.h"

int main(void) {
    VrPolicy policy = {0};
    /* A fresh hand-held session uses the complete drift preset. */
    assert(vr_profile(&policy, 1000) == VR_STILL);
    /* One quick frame does not turn the long-exposure preset off. */
    SgEvent shot = {.kind = SG_EV_EXPOSURE, .ticks = 1000, .exposure_us = 8000};
    vr_observe(&policy, &shot, 1000, 1000);
    assert(vr_profile(&policy, 1500) == VR_STILL);
    shot.ticks += 1000;
    vr_observe(&policy, &shot, 1000, 2000);
    assert(vr_profile(&policy, 2500) == VR_HOLD);
    shot.exposure_us = 250000;
    shot.ticks += 1000;
    vr_observe(&policy, &shot, 1000, 3000);
    assert(vr_profile(&policy, 3700) == VR_STILL);
    /* Coherent travel is a reason to stop holding the centre on following
     * frames. Alternating motion, flat positions and the uncalibrated
     * third channel alone must not be classified as a pan. */
    for (int rate = 24; rate <= 120; rate += 24) {
        for (int scenario = 0; scenario < 6; ++scenario) {
            VrPolicy m = {0};
            SgEvent e = {.kind = SG_EV_REPORT};
            for (int i = 0; i <= rate/2; ++i) {
                int k = scenario == 4 ? 2 : scenario == 5 ? 1 : 0;
                e.ticks = 24000000ull + i * (24000000u / rate);
                e.motion[k] = scenario == 2 ? (i % 2 ? -8 : 8) : scenario == 1 ? -8 : 8;
                e.position[k] = scenario == 3 ? 100 : i * -12;
                vr_observe(&m, &e, 24000000, 1000 + 1000*i/rate);
            }
            int pan = scenario < 2 || scenario == 5;
            assert(vr_profile(&m, 1600) == (pan ? VR_STOCK : VR_STILL));
            assert(vr_profile(&m, 9000) == VR_STILL);
        }
    }
    return 0;
}
