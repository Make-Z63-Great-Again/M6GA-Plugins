#ifndef M6GA_H265_QUALITY_SERVICE_H
#define M6GA_H265_QUALITY_SERVICE_H

#include <stdint.h>

/* Wire contract exposed by the C2.01 Port binding z63.h265.quality/v1.
 * The exported SDK currently omits this plugin-facing wrapper, so the
 * pointer-free request/status records are declared here without addresses. */
#define FX_H265_QUALITY_BINDING "z63.h265.quality"
#define FX_H265_QUALITY_VERSION 1u

enum {
    FX_H265_QUALITY_STATUS = 0u,
    FX_H265_QUALITY_SET = 1u,
    FX_H265_QUALITY_CLEAR = 2u,
};

typedef struct {
    uint32_t revision, readable, writable, tier, active;
    uint32_t last_index, last_source_bps, last_target_bps;
    uint32_t last_result, applied;
} FxH265QualityStatus;

typedef struct {
    uint32_t expected_revision, tier, reserved;
} FxH265QualitySet;

_Static_assert(sizeof(FxH265QualityStatus) == 40u, "H.265 quality status ABI");
_Static_assert(sizeof(FxH265QualitySet) == 12u, "H.265 quality set ABI");

#endif
