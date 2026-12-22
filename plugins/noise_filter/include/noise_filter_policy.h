#ifndef NOISE_FILTER_POLICY_H
#define NOISE_FILTER_POLICY_H
#include <stdint.h>

#define NOISE_FILTER_STAGES 5u
#define NOISE_FILTER_COEFFICIENTS 5u

/* 48 kHz, Q2.30, a0 = 1, order b0,b1,b2,a1,a2. */
extern const int32_t k_noise_filter_cascade[NOISE_FILTER_STAGES][NOISE_FILTER_COEFFICIENTS];

/* 1 when the published filter must be sent (again). */
int noise_filter_needs_set(uint32_t writable, uint32_t active);

#endif
