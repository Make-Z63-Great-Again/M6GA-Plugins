/* Channel choice, low cut and gain for recorded sound, before it is encoded.
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 * No camera code here: the same file is tested on a PC. No allocation, no library calls. */
#ifndef RECFX_H
#define RECFX_H
#include <stdint.h>

/* 0 is off (the sound is not touched) in each */
enum { RFX_CHANNELS = 5, RFX_CUTS = 4, RFX_GAINS = 4 };
/* channels: 1 left on both sides, 2 right on both, 3 both mixed, 4 swapped; cut: 80, 120, 200 Hz;
   gain: 6, 12, 18 dB with a limiter just under full scale */
typedef struct { uint32_t channel, cut, gain; } RfxSet;

typedef struct {
    double z[2][2][2];                       /* channel, filter section, memory */
    double limit;                            /* gain of the limiter now, 0..1 */
    RfxSet now;
    uint32_t low24;                          /* 32 bit samples hold a 24 bit value in their low part */
    uint32_t known;                          /* low24 has been decided */
    uint32_t bare;                           /* ... and their top byte is always 0 */
} RfxState;

void rfx_reset(RfxState *s);                 /* a new recording */
/* `frames` left/right pairs, in place, 48 kHz */
void rfx_run16(RfxState *s, const RfxSet *set, int16_t *p, uint32_t frames);
void rfx_run32(RfxState *s, const RfxSet *set, int32_t *p, uint32_t frames);
#endif
