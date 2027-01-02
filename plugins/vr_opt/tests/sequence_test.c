/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
#include "vr_policy.h"
#include <assert.h>
#include <stdint.h>
#include <limits.h>

int main(void)
{
    VrPolicy p = {0};
    SgEvent shot = {.kind = SG_EV_EXPOSURE, .ticks = 1000, .exposure_us = 8000};
    vr_observe(&p, &shot, 1000, 1000);
    assert(!vr_quiet(&p, 1307) && vr_quiet(&p, 1400));
    shot.ticks += 500;
    vr_observe(&p, &shot, 1000, 1500);
    assert(vr_profile(&p, 1900) == VR_HOLD);
    assert(vr_profile(&p, 15000) == VR_STILL);
    shot.ticks = 16000;
    vr_observe(&p, &shot, 1000, 16000);
    assert(vr_profile(&p, 16500) == VR_STILL);

    /* A burst does not briefly enable the slow filter between frames. */
    p = (VrPolicy){0};
    for (unsigned i = 0; i < 40; ++i) {
        shot.ticks = 1000 + 50u * i;
        vr_observe(&p, &shot, 1000, shot.ticks);
        assert(!vr_quiet(&p, shot.ticks + 49));
    }
    assert(vr_profile(&p, 3500) == VR_STOCK);
    assert(vr_profile(&p, 8500) == VR_HOLD);
    assert(vr_quiet(&p, 3500));

    /* A dark frame may produce a second command. SHOW restarts the quiet guard. */
    p = (VrPolicy){0};
    SgEvent bulb = {.kind = SG_EV_EXPOSURE, .ticks = 1100};
    vr_observe(&p, &bulb, 1000, 1100);
    assert(!vr_quiet(&p, 50000));
    SgEvent blank = {.kind = SG_EV_BLANK, .ticks = 1110};
    vr_observe(&p, &blank, 1000, 1110);
    bulb.ticks = 7000;
    vr_observe(&p, &bulb, 1000, 7000);
    assert(!vr_quiet(&p, 10000));
    SgEvent show = {.kind = SG_EV_SHOW, .ticks = 10000};
    vr_observe(&p, &show, 1000, 10000);
    assert(!vr_quiet(&p, 10299) && vr_quiet(&p, 10400));
    shot.ticks = 11000;
    shot.exposure_us = 5000001;
    vr_observe(&p, &shot, 1000, 11000);
    assert(!vr_quiet(&p, 16300) && vr_quiet(&p, 16400));

    SgEvents events = {.count = 1u};
    events.event[0] = (SgEvent){.kind=SG_EV_REPORT, .ticks=17000, .flags=SG_F_PIXEL_SHIFT};
    assert(vr_consume(&p, &events, 1000, 17000));
    assert(vr_profile(&p, 18000) == VR_STOCK);
    assert(vr_profile(&p, 30000) == VR_STILL);
    /* A gap must never stitch two partial pans into a positive detection. */
    p = (VrPolicy){0};
    events.event[0].flags = 0;
    events.lost = 3;
    assert(vr_consume(&p,&events,1000,17000));
    assert(!vr_quiet(&p,17300));
    assert(vr_profile(&p,17300) == VR_STOCK);
    events.lost=0;
    events.event[0].kind=255;
    assert(!vr_consume(&p,&events,1000,18000));
    events.event[0].kind=SG_EV_REPORT;
    events.event[0].reserved=1;
    assert(!vr_consume(&p,&events,1000,18000));
    events.event[0].reserved=0;
    events.count=SG_EVENTS_MAX+1;
    assert(!vr_consume(&p,&events,1000,18000));
    events.count=1;
    assert(!vr_consume(&p,&events,0,18000));
    events.count=0;
    assert(vr_consume(&p,&events,1000,18000));
    /* Exercise the full s16 range on both axes and a timestamp reversal. */
    for (unsigned k = 0; k < 512; ++k) {
        SgEvent e = {.kind=SG_EV_REPORT, .ticks=1000u+(k%111u)*10u,
            .motion={INT16_MIN,INT16_MAX,0}, .position={k%2 ? INT16_MAX:INT16_MIN,0,0}};
        vr_observe(&p,&e,1000,30000+10*k);
    }
    assert(vr_profile(&p,36000)==VR_STOCK);
    assert(vr_profile(&p,40000)==VR_STILL);
    /* Recurring sway can be straight in each window while reversing
     * direction at the window boundary. This is not continuous panning. */
    for (int reverses = 1; reverses <= 3; ++reverses) {
        p = (VrPolicy){0};
        int position = 0;
        for (int i=0; i<24; ++i) {
            int sign = (i / 6) % 2 ? -1 : 1;
            position += 10 * (reverses & 1 ? sign : 1);
            SgEvent e = {.kind=SG_EV_REPORT, .ticks=1000+40u*i,
                .motion={8*(reverses & 2 ? sign : 1),0,0}, .position={position,0,0}};
            vr_observe(&p, &e, 1000, 1000+40u*i);
        }
        assert(vr_profile(&p,2000)==VR_STILL);
    }
    /* A lost page cannot shorten the quiet guard of a known exposure. */
    p = (VrPolicy){0};
    shot.ticks=2000;
    shot.exposure_us=4000000;
    vr_observe(&p,&shot,1000,2000);
    events=(SgEvents){.lost=1};
    assert(vr_consume(&p,&events,1000,2100));
    assert(!vr_quiet(&p,5900));
    assert(vr_quiet(&p,6400));
    return 0;
}
