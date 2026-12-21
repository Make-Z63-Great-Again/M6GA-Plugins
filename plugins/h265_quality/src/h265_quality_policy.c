#include "h265_quality_policy.h"

static const uint32_t shares[Z63_H265_TIER_COUNT] = {100u, 60u, 45u, 30u, 20u};
static const char *const labels[Z63_H265_TIER_COUNT] = {"100%", "60%", "45%", "30%", "20%"};

uint32_t fx_z63_h265_target_bps(uint32_t bps, uint32_t tier) {
    if (!bps || tier >= Z63_H265_TIER_COUNT) return 0u;
    return (uint32_t)((uint64_t)bps * shares[tier] / 100u);
}

int fx_z63_h265_quality_row(uint32_t index, uint32_t tier, uint32_t *row, uint32_t bytes) {
    if (!row || bytes != Z63_H265_ROW_BYTES || tier >= Z63_H265_TIER_COUNT ||
        index < Z63_H265_FIRST_ROW || index > Z63_H265_LAST_ROW || row[0] != 1u) return 0;
    uint32_t local = (index - Z63_H265_FIRST_ROW) % 24u;
    if (local >= 5u && local <= 7u) return 0;
    uint32_t width = local < 5u ? 5376u : local < 15u ? 3840u : 1920u;
    uint32_t height = local < 5u ? 3024u : local < 15u ? 2160u : 1080u;
    uint32_t depth = index < 37u ? 8u : 10u;
    if (row[1] != ((width << 16) | depth) || row[2] != height || !row[7]) return 0;
    if (tier != Z63_H265_TIER_100) row[7] = fx_z63_h265_target_bps(row[7], tier);
    return 1;
}

uint32_t fx_z63_h265_menu_index(uint32_t type, uint32_t size, uint32_t rate) {
    if (type != 2u && type != 3u) return 0u;
    uint32_t base = Z63_H265_FIRST_ROW + (type - 2u) * 24u;
    if (size == 7u && rate >= 4u && rate <= 8u) return base + rate - 4u;
    if (size == 2u && rate >= 2u && rate <= 8u) return base + 8u + rate - 2u;
    if (size == 1u && rate <= 8u) return base + 15u + rate;
    return 0u;
}

int fx_z63_h265_rate_rule(uint32_t rate, uint32_t selector_key, uint32_t active) {
    if (!active || selector_key != 1u) return 0;
    return (rate >> 7) <= 0x752u && (rate >> 6) > 0xc34u;
}

int fx_z63_h265_label(uint32_t tier, char *out, uint32_t capacity) {
    if (tier >= Z63_H265_TIER_COUNT || !out || capacity < 5u) return 0;
    const char *label = labels[tier];
    uint32_t n = 0u;
    while (label[n]) {
        out[n] = label[n];
        ++n;
    }
    out[n] = 0;
    return 1;
}

int fx_z63_h265_policy_config(uint32_t tier, FxZ63H265PolicyConfig *out) {
    if (!out || tier >= Z63_H265_TIER_COUNT) return 0;
    uint64_t eligible = 0u;
    for (uint32_t index = Z63_H265_FIRST_ROW; index <= Z63_H265_LAST_ROW; ++index) {
        uint32_t local = (index - Z63_H265_FIRST_ROW) % 24u;
        if (local >= 5u && local <= 7u) continue;
        eligible |= UINT64_C(1) << index;
    }
    out->tier = tier;
    out->scale_numerator = shares[tier];
    out->scale_denominator = 100u;
    /* ((rate >> 6) > 0xc34) && ((rate >> 7) <= 0x752) */
    out->rate_min_inclusive = 200000u;
    out->rate_max_exclusive = 240000u;
    out->selector_key_expected = 1u;
    out->eligible_rows = eligible;
    return 1;
}
