#ifndef FENESTRA_NRAW_SERVICE_H
#define FENESTRA_NRAW_SERVICE_H

#include <stdint.h>

/* camera.video.codec_nraw v2. The WLM owns every tier/mapping/formula
 * parameter and publishes them here; the Port hook only applies them to the
 * live stock request. */
#define FX_Z63_NRAW_BINDING "camera.video.codec_nraw"
#define FX_Z63_NRAW_VERSION 2u
#define FX_Z63_NRAW_MENU_V1 UINT32_C(0x4e520101)
#define FX_Z63_NRAW_MAP_INDICES 9u
#define FX_Z63_NRAW_TIER_COUNT 4u

enum {
    FX_Z63_NRAW_STATUS = 0u,
    FX_Z63_NRAW_SET = 1u,
    FX_Z63_NRAW_CLEAR = 2u,
    FX_Z63_NRAW_MENU_BIND = 16u,
};
enum {
    FX_Z63_NRAW_TIER_BASIC = 0u,
    FX_Z63_NRAW_TIER_FINE = 1u,
    FX_Z63_NRAW_TIER_NORMAL = 2u,
    FX_Z63_NRAW_TIER_HIGH = 3u,
};
/* Keep the invalid-tier sentinel an unsigned constant on every ABI. An enum
 * value of UINT32_MAX is forced to signed int by the MSVC-target C ABI,
 * which changes signedness in comparisons and ternaries. */
#define FX_Z63_NRAW_NONE UINT32_MAX

/* open_rows == 0 is ordinary-only. A 6K policy must cover 6060 x 4040,
 * respect the stock factors and fit its fallback in the usable slot. */
typedef struct {
    uint32_t expected_revision, tier, reserved;
    uint32_t type, index_count, factor_den, bytes_align;
    uint32_t open_rows, open_width_min, open_width_max;
    uint32_t open_usable_bytes, cap_index;
    uint32_t row_count, row_pair, row_high_index, row_norm_index;
    uint32_t row_bias, row_den;
    uint32_t factor10[FX_Z63_NRAW_MAP_INDICES];
    uint32_t lease_map[FX_Z63_NRAW_TIER_COUNT][FX_Z63_NRAW_MAP_INDICES];
    uint32_t open_lease_map[FX_Z63_NRAW_TIER_COUNT][FX_Z63_NRAW_MAP_INDICES];
} FxZ63NrawPolicySet;

typedef struct {
    uint32_t revision, readable, writable, tier;
    uint32_t phase, owner, generation, bound;
    uint32_t last_type, last_dims, last_index, last_bytes;
    uint32_t last_result, capped, source_index, active;
    uint32_t reserved0, reserved1;
} FxZ63NrawStatus;

_Static_assert(sizeof(FxZ63NrawPolicySet) == 396u, "Z63 NRAW policy ABI");
_Static_assert(sizeof(FxZ63NrawStatus) == 72u, "Z63 NRAW status ABI");

#endif
