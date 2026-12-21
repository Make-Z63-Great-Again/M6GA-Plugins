#ifndef M6GA_H265_QUALITY_POLICY_H
#define M6GA_H265_QUALITY_POLICY_H

#include <stdint.h>

/* Eligible rows occupy 13..60 in 61 stock 36-byte rows. Each 24-row block
 * reserves local entries 5..7 for 8K, which this five-tier feature ignores. */
#define Z63_H265_ROW_BYTES 36u
#define Z63_H265_ROW_COUNT 61u
#define Z63_H265_FIRST_ROW 13u
#define Z63_H265_LAST_ROW 60u

enum {
    Z63_H265_TIER_100 = 0u,
    Z63_H265_TIER_60 = 1u,
    Z63_H265_TIER_45 = 2u,
    Z63_H265_TIER_30 = 3u,
    Z63_H265_TIER_20 = 4u,
    Z63_H265_TIER_COUNT = 5u,
};

#define Z63_H265_ACTIVE_BIT UINT32_C(0x80000000)

uint32_t fx_z63_h265_target_bps(uint32_t bps, uint32_t tier);
int fx_z63_h265_quality_row(uint32_t index, uint32_t tier, uint32_t *row, uint32_t bytes);
uint32_t fx_z63_h265_menu_index(uint32_t type, uint32_t size, uint32_t rate);
int fx_z63_h265_rate_rule(uint32_t rate, uint32_t selector_key, uint32_t active);
int fx_z63_h265_label(uint32_t tier, char *out, uint32_t capacity);

/* Convert the plugin policy into the bounded v2 Port hook contract. */
typedef struct {
    uint32_t tier;
    uint32_t scale_numerator, scale_denominator;
    uint32_t rate_min_inclusive, rate_max_exclusive, selector_key_expected;
    uint64_t eligible_rows;
} FxZ63H265PolicyConfig;

int fx_z63_h265_policy_config(uint32_t tier, FxZ63H265PolicyConfig *out);

static inline uint32_t fx_z63_h265_state_pack(uint32_t tier, uint32_t active) {
    return (active ? Z63_H265_ACTIVE_BIT : 0u) | (tier & 7u);
}

static inline uint32_t fx_z63_h265_state_tier(uint32_t state) {
    return state & 7u;
}

static inline uint32_t fx_z63_h265_state_active(uint32_t state) {
    return (state & Z63_H265_ACTIVE_BIT) != 0u;
}

#endif
