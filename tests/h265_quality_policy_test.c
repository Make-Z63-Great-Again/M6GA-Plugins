#include "h265_quality_policy.h"

#include <stdio.h>
#include <string.h>

static unsigned checks;
static unsigned failures;

#define CHECK(expr)                                                            \
    do {                                                                       \
        ++checks;                                                              \
        if (!(expr)) {                                                         \
            ++failures;                                                        \
            printf("FAIL h265_quality_policy_test.c:%u: %s\n",                 \
                   (unsigned)__LINE__, #expr);                                 \
        }                                                                      \
    } while (0)

static int is_8k(uint32_t index) {
    return index == 18u || index == 19u || index == 20u ||
           index == 42u || index == 43u || index == 44u;
}

static void make_row(uint32_t index, uint32_t bps, uint32_t *row) {
    memset(row, 0, Z63_H265_ROW_BYTES);
    row[0] = 1u;
    if (index >= Z63_H265_FIRST_ROW && index <= Z63_H265_LAST_ROW) {
        uint32_t local = (index - Z63_H265_FIRST_ROW) % 24u;
        uint32_t width = local < 5u ? 5376u : local < 15u ? 3840u : 1920u;
        uint32_t height = local < 5u ? 3024u : local < 15u ? 2160u : 1080u;
        uint32_t depth = index < 37u ? 8u : 10u;
        row[1] = (width << 16) | depth;
        row[2] = height;
    } else {
        row[1] = (5376u << 16) | 8u;
        row[2] = 3024u;
    }
    row[3] = 30000u;
    row[4] = 1001u;
    row[7] = bps;
}

static void test_all_rows(void) {
    static const uint32_t expected[5] = {
        225000000u, 135000000u, 101250000u, 67500000u, 45000000u,
    };
    uint32_t original[9];
    uint32_t row[9];
    for (uint32_t index = 0u; index < Z63_H265_ROW_COUNT; ++index) {
        for (uint32_t tier = 0u; tier < Z63_H265_TIER_COUNT; ++tier) {
            make_row(index, 225000000u, row);
            memcpy(original, row, Z63_H265_ROW_BYTES);
            int applied = fx_z63_h265_quality_row(index, tier, row, Z63_H265_ROW_BYTES);
            int valid = index >= Z63_H265_FIRST_ROW &&
                        index <= Z63_H265_LAST_ROW && !is_8k(index);
            CHECK(applied == valid);
            if (valid) {
                CHECK(row[7] == expected[tier]);
                if (tier == Z63_H265_TIER_100)
                    CHECK(memcmp(row, original, Z63_H265_ROW_BYTES) == 0);
            } else {
                CHECK(memcmp(row, original, Z63_H265_ROW_BYTES) == 0);
            }
        }
    }
}

static void test_target_values(void) {
    static const uint32_t source[5] = {
        225000000u, 440000000u, 56000000u, 480000000u, 28000000u,
    };
    static const uint32_t expected[5][5] = {
        {225000000u, 135000000u, 101250000u, 67500000u, 45000000u},
        {440000000u, 264000000u, 198000000u, 132000000u, 88000000u},
        {56000000u, 33600000u, 25200000u, 16800000u, 11200000u},
        {480000000u, 288000000u, 216000000u, 144000000u, 96000000u},
        {28000000u, 16800000u, 12600000u, 8400000u, 5600000u},
    };
    for (uint32_t i = 0u; i < 5u; ++i) {
        for (uint32_t tier = 0u; tier < Z63_H265_TIER_COUNT; ++tier)
            CHECK(fx_z63_h265_target_bps(source[i], tier) == expected[i][tier]);
    }
    CHECK(fx_z63_h265_target_bps(0u, 0u) == 0u);
    CHECK(fx_z63_h265_target_bps(1u, 60u) == 0u);
    CHECK(fx_z63_h265_target_bps(99u, Z63_H265_TIER_60) == 59u);
    CHECK(fx_z63_h265_target_bps(101u, Z63_H265_TIER_60) == 60u);
    CHECK(fx_z63_h265_target_bps(UINT32_MAX, Z63_H265_TIER_60) == 2576980377u);
    CHECK(fx_z63_h265_target_bps(UINT32_MAX, Z63_H265_TIER_20) == 858993459u);
    CHECK(fx_z63_h265_target_bps(1u, Z63_H265_TIER_COUNT) == 0u);
}

static void test_menu_mapping(void) {
    for (uint32_t type = 2u; type <= 3u; ++type) {
        uint32_t base = Z63_H265_FIRST_ROW + (type - 2u) * 24u;
        for (uint32_t rate = 4u; rate <= 8u; ++rate) {
            uint32_t index = fx_z63_h265_menu_index(type, 7u, rate);
            CHECK(index == base + rate - 4u);
            uint32_t row[9];
            make_row(index, 225000000u, row);
            CHECK(fx_z63_h265_quality_row(index, Z63_H265_TIER_100, row,
                                          Z63_H265_ROW_BYTES) == 1);
        }
        for (uint32_t rate = 2u; rate <= 8u; ++rate) {
            uint32_t index = fx_z63_h265_menu_index(type, 2u, rate);
            CHECK(index == base + 8u + rate - 2u);
            uint32_t row[9];
            make_row(index, 225000000u, row);
            CHECK(fx_z63_h265_quality_row(index, Z63_H265_TIER_100, row,
                                          Z63_H265_ROW_BYTES) == 1);
        }
        for (uint32_t rate = 0u; rate <= 8u; ++rate) {
            uint32_t index = fx_z63_h265_menu_index(type, 1u, rate);
            CHECK(index == base + 15u + rate);
            uint32_t row[9];
            make_row(index, 225000000u, row);
            CHECK(fx_z63_h265_quality_row(index, Z63_H265_TIER_100, row,
                                          Z63_H265_ROW_BYTES) == 1);
        }
    }
    CHECK(fx_z63_h265_menu_index(1u, 7u, 4u) == 0u);
    CHECK(fx_z63_h265_menu_index(4u, 7u, 4u) == 0u);
    CHECK(fx_z63_h265_menu_index(2u, 7u, 3u) == 0u);
    CHECK(fx_z63_h265_menu_index(2u, 7u, 9u) == 0u);
    CHECK(fx_z63_h265_menu_index(2u, 2u, 1u) == 0u);
    CHECK(fx_z63_h265_menu_index(2u, 1u, 9u) == 0u);
    CHECK(fx_z63_h265_menu_index(2u, 3u, 4u) == 0u);
    CHECK(fx_z63_h265_menu_index(2u, 0u, 4u) == 0u);
}

static void test_rate_rule(void) {
    CHECK(fx_z63_h265_rate_rule(0x30d00u, 1u, 1u) == 0);
    CHECK(fx_z63_h265_rate_rule(0x30d40u, 1u, 1u) == 1);
    CHECK(fx_z63_h265_rate_rule(0x3a900u, 1u, 1u) == 1);
    CHECK(fx_z63_h265_rate_rule(0x3a8c0u, 1u, 1u) == 1);
    CHECK(fx_z63_h265_rate_rule(0x3a980u, 1u, 1u) == 0);
    CHECK(fx_z63_h265_rate_rule(0x3a900u, 0u, 1u) == 0);
    CHECK(fx_z63_h265_rate_rule(0x3a900u, 1u, 0u) == 0);
    CHECK(fx_z63_h265_rate_rule(0x3a900u, 1u, 2u) == 1);
    CHECK(fx_z63_h265_rate_rule(0u, 1u, 1u) == 0);
}

static void test_labels(void) {
    static const char *const expected[5] = {"100%", "60%", "45%", "30%", "20%"};
    char label[8];
    for (uint32_t tier = 0u; tier < Z63_H265_TIER_COUNT; ++tier) {
        CHECK(fx_z63_h265_label(tier, label, sizeof(label)) == 1);
        CHECK(strcmp(label, expected[tier]) == 0);
    }
    CHECK(fx_z63_h265_label(0u, label, 5u) == 1);
    CHECK(fx_z63_h265_label(Z63_H265_TIER_COUNT, label, sizeof(label)) == 0);
    CHECK(fx_z63_h265_label(0u, label, 4u) == 0);
    CHECK(fx_z63_h265_label(0u, NULL, sizeof(label)) == 0);
}

static void test_rejections(void) {
    uint32_t original[9];
    uint32_t row[9];
    make_row(13u, 225000000u, row);
    CHECK(fx_z63_h265_quality_row(13u, 0u, NULL, Z63_H265_ROW_BYTES) == 0);
    CHECK(fx_z63_h265_quality_row(13u, 0u, row, 32u) == 0);
    CHECK(fx_z63_h265_quality_row(13u, 0u, row, 40u) == 0);

    make_row(13u, 225000000u, row);
    CHECK(fx_z63_h265_quality_row(12u, 0u, row, Z63_H265_ROW_BYTES) == 0);
    make_row(60u, 225000000u, row);
    CHECK(fx_z63_h265_quality_row(61u, 0u, row, Z63_H265_ROW_BYTES) == 0);
    make_row(18u, 225000000u, row);
    memcpy(original, row, Z63_H265_ROW_BYTES);
    CHECK(fx_z63_h265_quality_row(18u, Z63_H265_TIER_60, row,
                                  Z63_H265_ROW_BYTES) == 0);
    CHECK(memcmp(row, original, Z63_H265_ROW_BYTES) == 0);
    make_row(42u, 225000000u, row);
    CHECK(fx_z63_h265_quality_row(42u, Z63_H265_TIER_20, row,
                                  Z63_H265_ROW_BYTES) == 0);

    make_row(13u, 225000000u, row);
    CHECK(fx_z63_h265_quality_row(13u, Z63_H265_TIER_COUNT, row,
                                  Z63_H265_ROW_BYTES) == 0);
    row[0] = 0u;
    CHECK(fx_z63_h265_quality_row(13u, 0u, row, Z63_H265_ROW_BYTES) == 0);
    make_row(13u, 225000000u, row);
    row[1] ^= 1u;
    CHECK(fx_z63_h265_quality_row(13u, 0u, row, Z63_H265_ROW_BYTES) == 0);
    make_row(13u, 225000000u, row);
    row[2] += 1u;
    CHECK(fx_z63_h265_quality_row(13u, 0u, row, Z63_H265_ROW_BYTES) == 0);
    make_row(13u, 0u, row);
    CHECK(fx_z63_h265_quality_row(13u, 0u, row, Z63_H265_ROW_BYTES) == 0);
}

static void test_state_word(void) {
    for (uint32_t tier = 0u; tier < Z63_H265_TIER_COUNT; ++tier) {
        uint32_t on = fx_z63_h265_state_pack(tier, 1u);
        uint32_t off = fx_z63_h265_state_pack(tier, 0u);
        CHECK(fx_z63_h265_state_active(on) == 1u);
        CHECK(fx_z63_h265_state_active(off) == 0u);
        CHECK(fx_z63_h265_state_tier(on) == tier);
        CHECK(fx_z63_h265_state_tier(off) == tier);
    }
    for (uint32_t i = 0u; i < 1000u; ++i) {
        uint32_t state = fx_z63_h265_state_pack(i % Z63_H265_TIER_COUNT, i & 1u);
        CHECK(fx_z63_h265_state_tier(state) == i % Z63_H265_TIER_COUNT);
        CHECK(fx_z63_h265_state_active(state) == (i & 1u));
    }
}

static void test_policy_config(void) {
    static const uint32_t shares[Z63_H265_TIER_COUNT] = {100u, 60u, 45u, 30u, 20u};
    FxZ63H265PolicyConfig config;
    for (uint32_t tier = 0u; tier < Z63_H265_TIER_COUNT; ++tier) {
        CHECK(fx_z63_h265_policy_config(tier, &config) == 1);
        CHECK(config.tier == tier);
        CHECK(config.scale_numerator == shares[tier]);
        CHECK(config.scale_denominator == 100u);
        CHECK(config.rate_min_inclusive == 0x30d40u);
        CHECK(config.rate_max_exclusive == 0x3a980u);
        CHECK(config.selector_key_expected == 1u);
        CHECK((config.eligible_rows & (UINT64_C(1) << 12u)) == 0u);
        CHECK((config.eligible_rows & (UINT64_C(1) << 61u)) == 0u);
        for (uint32_t index = Z63_H265_FIRST_ROW; index <= Z63_H265_LAST_ROW; ++index) {
            uint32_t local = (index - Z63_H265_FIRST_ROW) % 24u;
            int expected = local < 5u || local > 7u;
            CHECK(((config.eligible_rows >> index) & 1u) == (uint64_t)expected);
        }
    }
    CHECK(fx_z63_h265_policy_config(Z63_H265_TIER_COUNT, &config) == 0);
    CHECK(fx_z63_h265_policy_config(Z63_H265_TIER_60, NULL) == 0);
}

int main(void) {
    test_all_rows();
    test_target_values();
    test_menu_mapping();
    test_rate_rule();
    test_labels();
    test_rejections();
    test_state_word();
    test_policy_config();
    if (failures) {
        printf("FAIL h265_quality_policy: %u/%u assertions failed\n",
               failures, checks);
        return 1;
    }
    printf("PASS h265_quality_policy: %u assertions\n", checks);
    return 0;
}
