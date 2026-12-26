/* "camera.audio.capture_filter" version 1: optional biquad cascade on the
 * 48 kHz stereo capture block, applied before the recorder and audio settings
 * page read it. Coefficients are Q2.30, a0 = 1, in the order b0,b1,b2,a1,a2.
 *
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * Inlined from origin/dev-all-features-20261224:
 *   include/fenestra_z63_sdk.h (camera.audio.capture_filter v1 wire ABI)
 *   plugins/noise_filter/src/noise_filter_policy.c (24 Hz low-cut + 4 notches)
 * Values by ShuGuangP, M6GA-Fenestra pull request 67.
 *
 * All messages are little endian, without pointers; reserved fields are zero. */
#ifndef PORT_AUDIO_CAPTURE_FILTER_H
#define PORT_AUDIO_CAPTURE_FILTER_H

#include <stdint.h>

#define AUDIO_FILTER_NAME "camera.audio.capture_filter"
#define AUDIO_FILTER_VERSION 1u
#define AUDIO_FILTER_MAX_STAGES 6u

#define RECFX_NOISE_FILTER_STAGES 5u
#define RECFX_NOISE_FILTER_COEFFICIENTS 5u

enum {
    AUDIO_FILTER_STATUS = 0u, /* no data. Reply: AudioFilterStatus */
    AUDIO_FILTER_SET = 1u,    /* AudioFilterSet carrying STATUS revision */
    AUDIO_FILTER_CLEAR = 2u   /* no data. Clears active filter */
};

typedef struct {
    uint32_t revision;
    uint32_t active;
    uint32_t stages;
    uint32_t reserved;
    int32_t coefficients[AUDIO_FILTER_MAX_STAGES][RECFX_NOISE_FILTER_COEFFICIENTS];
} AudioFilterSet;

typedef struct {
    uint32_t revision;
    uint32_t active;
    uint32_t writable;
    uint32_t blocks;
    uint32_t filtered;
    uint32_t refused;
} AudioFilterStatus;

_Static_assert(sizeof(AudioFilterSet) == 136u, "camera.audio.capture_filter set ABI");
_Static_assert(sizeof(AudioFilterStatus) == 24u, "camera.audio.capture_filter status ABI");

/* 48 kHz, Q2.30, a0 = 1, order b0, b1, b2, a1, a2. */
static const int32_t k_recfx_noise_filter_cascade[RECFX_NOISE_FILTER_STAGES][RECFX_NOISE_FILTER_COEFFICIENTS] = {
    {1072055197, -2144110394, 1072055197, -2144105104, 1070373860}, /*   24.0   Hz low cut */
    {1072578741, -2145142226, 1072578741, -2145142226, 1071415658}, /*   28.812 Hz, Q 1.739 */
    {1073165085, -2146210610, 1073165085, -2146210610, 1072588346}, /*   80.635 Hz, Q 9.82 */
    {1072065380, -2143686310, 1072065380, -2143686310, 1070388937}, /*  155.55  Hz, Q 6.51 */
    {1065785425, -2082141309, 1065785425, -2082141309, 1057829025}, /* 1648.4   Hz, Q 14.34 */
};

/* 1 when the published filter must be sent (again). */
static inline int recfx_noise_filter_needs_set(uint32_t writable, uint32_t active)
{
    return writable == 1u && active == 0u;
}

#endif
