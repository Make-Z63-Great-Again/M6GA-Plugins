#include "opengate_policy.h"

#include <stdio.h>
#include <string.h>

static unsigned checks;
static unsigned failures;

#define CHECK(expr)                                                            \
    do {                                                                       \
        ++checks;                                                              \
        if (!(expr)) {                                                         \
            ++failures;                                                        \
            printf("FAIL opengate_policy_test.c:%u: %s\n",                     \
                   (unsigned)__LINE__, #expr);                                 \
        }                                                                      \
    } while (0)

static const uint16_t STOCK_BLOCK[OG_BLOCK_WORD_COUNT] = {
    0x1111u, 0x2222u, 0x3333u, 0x4444u, 0x5555u, 0x6666u, 0x7777u, 0x8888u};
static const uint16_t OPEN_BLOCK[OG_BLOCK_WORD_COUNT] = {
    0xAAAAu, 0xBBBBu, 0xCCCCu, 0xDDDDu, 0xEEEEu, 0x9999u, 0x1234u, 0x5678u};

static const uint16_t STOCK_GEOM[OG_SYNC_WORD_COUNT] = {
    3432u, 3432u, 3432u, 3432u, 2288u, 3432u, 3402u, 14u, 2268u, 10u};
static const uint16_t OPEN6_GEOM[OG_SYNC_WORD_COUNT] = {
    4040u, 4040u, 3432u, 3432u, 2288u, 4040u, 4032u, 4u, 2268u, 10u};
static const uint16_t OPEN4_GEOM[OG_SYNC_WORD_COUNT] = {
    4040u, 4040u, 4038u, 4038u, 2692u, 4040u, 3402u, 14u, 2688u, 2u};

static int geom_equals(const uint16_t *values, const uint16_t *expected) {
    for (uint32_t i = 0u; i < OG_SYNC_WORD_COUNT; ++i) {
        if (values[i] != expected[i]) return 0;
    }
    return 1;
}

static int expected_selects(uint32_t type, uint32_t area, uint32_t ext,
                            uint32_t flags) {
    if (type == 0u || type == 1u || type == 23u) return 1;
    if (type == 2u || type == 3u || type == 4u || type == 8u) {
        if (ext >= 2u) return area == 4u || area == 5u;
        if (type == 4u || type == 8u) return area == 4u;
    } else if (type == 5u || type == 10u || type == 12u) {
        return area == 4u;
    } else if (type == 6u || type == 9u || type == 11u || type == 13u) {
        return area == 4u || area == 5u;
    }
    return (flags & 1u) != 0u && area <= 1u;
}

static void test_kind_rules(void) {
    CHECK(!fx_z63_opengate_running_movie(0u, 7u));
    CHECK(!fx_z63_opengate_running_movie(1u, 7u));
    CHECK(!fx_z63_opengate_running_movie(2u, 5u));
    for (uint32_t c = 6u; c <= 11u; ++c)
        CHECK(fx_z63_opengate_running_movie(2u, c));
    CHECK(!fx_z63_opengate_running_movie(2u, 12u));
    CHECK(!fx_z63_opengate_running_movie(2u, 32u));

    CHECK(fx_z63_opengate_kind_rule(OG_KIND_OFF, 1u, 1u, 2u, 7u) == OG_KIND_OFF);
    CHECK(fx_z63_opengate_kind_rule(5u, 1u, 1u, 2u, 7u) == OG_KIND_OFF);
    CHECK(fx_z63_opengate_kind_rule(OG_KIND_4K, 0u, 1u, 0u, 0u) == OG_KIND_4K);
    CHECK(fx_z63_opengate_kind_rule(OG_KIND_6K, 0u, 1u, 0u, 0u) == OG_KIND_6K);
    CHECK(fx_z63_opengate_kind_rule(OG_KIND_6K, 1u, 0u, 0u, 7u) == OG_KIND_OFF);
    CHECK(fx_z63_opengate_kind_rule(OG_KIND_6K, 0u, 0u, 2u, 7u) == OG_KIND_OFF);
    CHECK(fx_z63_opengate_kind_rule(OG_KIND_6K, 1u, 0u, 2u, 7u) == OG_KIND_6K);
    CHECK(fx_z63_opengate_kind_rule(OG_KIND_4K, 1u, 0u, 2u, 6u) == OG_KIND_4K);
    CHECK(fx_z63_opengate_kind_rule(OG_KIND_4K, 1u, 0u, 2u, 11u) == OG_KIND_4K);
    CHECK(fx_z63_opengate_kind_rule(OG_KIND_4K, 1u, 0u, 2u, 12u) == OG_KIND_OFF);

    for (uint32_t kind = OG_KIND_4K; kind <= OG_KIND_6K; kind += 2u) {
        CHECK(fx_z63_opengate_slots_allow(kind, 6u, kind, OG_NRAW_RATE_30));
        CHECK(fx_z63_opengate_slots_allow(kind, 6u, kind, OG_NRAW_RATE_25));
        CHECK(fx_z63_opengate_slots_allow(kind, 6u, kind, OG_NRAW_RATE_24));
        CHECK(!fx_z63_opengate_slots_allow(kind, 6u, kind, 4u));
        CHECK(!fx_z63_opengate_slots_allow(kind, 6u, kind, 5u));
        CHECK(!fx_z63_opengate_slots_allow(kind, 6u, kind, 9u));
        CHECK(!fx_z63_opengate_slots_allow(kind, 2u, kind, 6u));
        CHECK(!fx_z63_opengate_slots_allow(kind, 3u, kind, 6u));
        CHECK(!fx_z63_opengate_slots_allow(kind, 6u,
                                           kind == OG_KIND_4K ? OG_KIND_6K : OG_KIND_4K,
                                           6u));
    }
    /* Slot rule itself is equality-only; every upstream caller gates kind
     * nonzero before asking. */
    CHECK(fx_z63_opengate_slots_allow(OG_KIND_OFF, 6u, 0u, OG_NRAW_RATE_30));

    static const uint32_t six_types[] = {5u, 6u, 9u, 10u, 12u};
    static const uint32_t four_types[] = {11u, 13u};
    for (uint32_t t = 0u; t < 16u; ++t) {
        uint32_t expect = OG_KIND_OFF;
        for (uint32_t i = 0u; i < sizeof(six_types) / sizeof(six_types[0]); ++i)
            if (six_types[i] == t) expect = OG_KIND_6K;
        for (uint32_t i = 0u; i < sizeof(four_types) / sizeof(four_types[0]); ++i)
            if (four_types[i] == t) expect = OG_KIND_4K;
        CHECK(fx_z63_opengate_plan_path(t, 4u) == expect);
        if (expect) CHECK(fx_z63_opengate_plan_path(t, 5u) == OG_KIND_OFF);
    }
    CHECK(fx_z63_opengate_plan_path(5u, 0u) == OG_KIND_OFF);
    CHECK(fx_z63_opengate_plan_path(11u, 3u) == OG_KIND_OFF);

    for (uint32_t type = 0u; type <= 35u; ++type) {
        for (uint32_t area = 0u; area <= 5u; ++area) {
            for (uint32_t ext = 0u; ext <= 2u; ++ext) {
                for (uint32_t flags = 0u; flags <= 1u; ++flags) {
                    CHECK(fx_z63_opengate_plan_selects(type, area, ext, flags) ==
                          expected_selects(type, area, ext, flags));
                }
            }
        }
    }

    CHECK(fx_z63_opengate_value_rule(100u, 200u, 0u, 0u) == 100u);
    CHECK(fx_z63_opengate_value_rule(100u, 200u, 0u, 6u) == 200u);
    CHECK(fx_z63_opengate_value_rule(100u, 200u, 6u, 6u) == 200u);
    CHECK(fx_z63_opengate_value_rule(100u, 200u, 4u, 6u) == 100u);
    CHECK(fx_z63_opengate_value_rule(100u, 200u, 4u, 4u) == 200u);
    CHECK(fx_z63_opengate_value_rule(100u, 200u, 4u, 0u) == 100u);
}

static void test_sync(void) {
    static const uint8_t kinds[OG_SYNC_WORD_COUNT] = {
        0u, 0u, 4u, 4u, 4u, 0u, 6u, 6u, 4u, 4u};
    static const uint16_t opens[OG_SYNC_WORD_COUNT] = {
        4040u, 4040u, 4038u, 4038u, 2692u, 4040u, 4032u, 4u, 2688u, 2u};
    for (uint32_t i = 0u; i < OG_SYNC_WORD_COUNT; ++i) {
        CHECK(og_sync_words[i].stock == STOCK_GEOM[i]);
        CHECK(og_sync_words[i].open == opens[i]);
        CHECK(og_sync_words[i].kind == kinds[i]);
    }
    CHECK(fx_z63_opengate_sync_want(&og_sync_words[6], 6u) == 4032u);
    CHECK(fx_z63_opengate_sync_want(&og_sync_words[6], 4u) == 3402u);
    CHECK(fx_z63_opengate_sync_want(&og_sync_words[0], 4u) == 4040u);
    CHECK(fx_z63_opengate_sync_want(&og_sync_words[0], 0u) == 3432u);
    CHECK(fx_z63_opengate_sync_want(NULL, 6u) == 0u);

    uint16_t v[OG_SYNC_WORD_COUNT];
    memcpy(v, STOCK_GEOM, sizeof(v));
    CHECK(fx_z63_opengate_sync(OG_KIND_6K, v, OG_SYNC_WORD_COUNT) == 1);
    CHECK(geom_equals(v, OPEN6_GEOM));
    CHECK(fx_z63_opengate_sync(OG_KIND_4K, v, OG_SYNC_WORD_COUNT) == 1);
    CHECK(geom_equals(v, OPEN4_GEOM));
    CHECK(fx_z63_opengate_sync(OG_KIND_OFF, v, OG_SYNC_WORD_COUNT) == 1);
    CHECK(geom_equals(v, STOCK_GEOM));

    memcpy(v, OPEN6_GEOM, sizeof(v));
    CHECK(fx_z63_opengate_sync(OG_KIND_6K, v, OG_SYNC_WORD_COUNT) == 1);
    CHECK(geom_equals(v, OPEN6_GEOM));

    memcpy(v, STOCK_GEOM, sizeof(v));
    CHECK(fx_z63_opengate_sync(OG_KIND_6K, v, OG_SYNC_WORD_COUNT) == 1);
    v[5] = 777u;
    CHECK(fx_z63_opengate_sync(OG_KIND_OFF, v, OG_SYNC_WORD_COUNT) == 0);
    for (uint32_t i = 0u; i < OG_SYNC_WORD_COUNT; ++i)
        CHECK(v[i] == (i == 5u ? 777u : STOCK_GEOM[i]));

    memcpy(v, STOCK_GEOM, sizeof(v));
    v[0] = 999u;
    CHECK(fx_z63_opengate_sync(OG_KIND_4K, v, OG_SYNC_WORD_COUNT) == 0);
    for (uint32_t i = 0u; i < OG_SYNC_WORD_COUNT; ++i)
        CHECK(v[i] == (i == 0u ? 999u : STOCK_GEOM[i]));

    memcpy(v, OPEN6_GEOM, sizeof(v));
    v[2] = 4038u; /* a 4K-only word at its open: 6K sync moves it to stock */
    CHECK(fx_z63_opengate_sync(OG_KIND_6K, v, OG_SYNC_WORD_COUNT) == 1);
    CHECK(geom_equals(v, OPEN6_GEOM));

    CHECK(fx_z63_opengate_sync(OG_KIND_6K, NULL, OG_SYNC_WORD_COUNT) == 0);
    CHECK(fx_z63_opengate_sync(OG_KIND_6K, v, OG_SYNC_WORD_COUNT - 1u) == 0);
}

static void reset_rec6(OgPlanRecord *record) {
    record->width = 6064u;
    record->row_lo = 3432u;
    record->row_mid = 3432u;
    record->row_hi = 3432u;
    memcpy(record->block, STOCK_BLOCK, sizeof(record->block));
}

static void test_plan_record(void) {
    OgPlanRecord record;
    OgPlanRecord before;

    reset_rec6(&record);
    CHECK(fx_z63_opengate_patch_plan_record(&record, OG_KIND_6K, STOCK_BLOCK,
                                            OPEN_BLOCK) == 1);
    CHECK(record.width == 6064u);
    CHECK(record.row_lo == 4040u && record.row_mid == 4040u && record.row_hi == 4040u);
    CHECK(memcmp(record.block, OPEN_BLOCK, sizeof(record.block)) == 0);

    reset_rec6(&record);
    record.row_mid = 4040u;
    CHECK(fx_z63_opengate_patch_plan_record(&record, OG_KIND_6K, STOCK_BLOCK,
                                            OPEN_BLOCK) == 1);
    CHECK(record.row_lo == 4040u && record.row_mid == 4040u && record.row_hi == 4040u);

    reset_rec6(&record);
    record.width = 6032u;
    before = record;
    CHECK(fx_z63_opengate_patch_plan_record(&record, OG_KIND_6K, STOCK_BLOCK,
                                            OPEN_BLOCK) == 0);
    CHECK(memcmp(&record, &before, sizeof(record)) == 0);

    reset_rec6(&record);
    record.row_hi = 777u;
    before = record;
    CHECK(fx_z63_opengate_patch_plan_record(&record, OG_KIND_6K, STOCK_BLOCK,
                                            OPEN_BLOCK) == 0);
    CHECK(memcmp(&record, &before, sizeof(record)) == 0);

    reset_rec6(&record);
    record.block[3] = 0xDEADu;
    before = record;
    CHECK(fx_z63_opengate_patch_plan_record(&record, OG_KIND_6K, STOCK_BLOCK,
                                            OPEN_BLOCK) == 0);
    CHECK(memcmp(&record, &before, sizeof(record)) == 0);

    record.width = 0u;
    record.row_lo = 3432u;
    record.row_mid = 3432u;
    record.row_hi = 2288u;
    memcpy(record.block, STOCK_BLOCK, sizeof(record.block));
    CHECK(fx_z63_opengate_patch_plan_record(&record, OG_KIND_4K, STOCK_BLOCK,
                                            OPEN_BLOCK) == 1);
    CHECK(record.row_lo == 3432u && record.row_mid == 3432u && record.row_hi == 2288u);
    CHECK(memcmp(record.block, OPEN_BLOCK, sizeof(record.block)) == 0);

    record.block[0] = 0xDEADu;
    before = record;
    CHECK(fx_z63_opengate_patch_plan_record(&record, OG_KIND_4K, STOCK_BLOCK,
                                            OPEN_BLOCK) == 0);
    CHECK(memcmp(&record, &before, sizeof(record)) == 0);

    reset_rec6(&record);
    before = record;
    CHECK(fx_z63_opengate_patch_plan_record(&record, OG_KIND_OFF, STOCK_BLOCK,
                                            OPEN_BLOCK) == 0);
    CHECK(fx_z63_opengate_patch_plan_record(&record, 5u, STOCK_BLOCK,
                                            OPEN_BLOCK) == 0);
    CHECK(fx_z63_opengate_patch_plan_record(NULL, OG_KIND_6K, STOCK_BLOCK,
                                            OPEN_BLOCK) == 0);
    CHECK(fx_z63_opengate_patch_plan_record(&record, OG_KIND_6K, NULL,
                                            OPEN_BLOCK) == 0);
    CHECK(fx_z63_opengate_patch_plan_record(&record, OG_KIND_6K, STOCK_BLOCK,
                                            NULL) == 0);
    CHECK(memcmp(&record, &before, sizeof(record)) == 0);
}

static void put_le32(uint8_t *p, uint32_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

static void put_be32(uint8_t *p, uint32_t value) {
    p[0] = (uint8_t)(value >> 24);
    p[1] = (uint8_t)(value >> 16);
    p[2] = (uint8_t)(value >> 8);
    p[3] = (uint8_t)value;
}

static void put_le16(uint8_t *p, uint16_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

static uint16_t peek_le16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8));
}

static uint16_t peek_be16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

static void make_header(uint8_t *buf, uint32_t kind) {
    memset(buf, 0, OG_NRAW_BUFFER_SIZE);
    put_be32(buf + 0u, OG_NRAW_BUFFER_SIZE);
    memcpy(buf + 4u, "NRAW", 4u);
    put_be32(buf + 8u, 12u);
    memcpy(buf + 12u, "NRFM", 4u);
    put_be32(buf + 0x14u, 73u);
    memcpy(buf + 0x18u, "NRFH", 4u);
    uint32_t pos = 0x1cu;
    put_be32(buf + pos, 17u);
    memcpy(buf + pos + 4u, "NRMT", 4u);
    put_be32(buf + pos + 8u, 0x01100101u);
    uint16_t stock_rows = (uint16_t)(kind == OG_KIND_6K ? 3410u : 2276u);
    buf[pos + 15u] = (uint8_t)(stock_rows >> 8);
    buf[pos + 16u] = (uint8_t)stock_rows;
    pos += 17u;
    put_be32(buf + pos, 17u);
    memcpy(buf + pos + 4u, "NRMT", 4u);
    put_be32(buf + pos + 8u, 0x0190000bu);
    uint8_t a = (uint8_t)(kind == OG_KIND_6K ? 6u : 4u);
    buf[pos + 13u] = a;
    buf[pos + 14u] = a;
    buf[pos + 15u] = 4u;
    buf[pos + 16u] = 4u;
    pos += 17u;
    put_be32(buf + pos, 31u);
    memcpy(buf + pos + 4u, "NRMT", 4u);
    put_be32(buf + pos + 8u, 0x02000001u);
    buf[pos + 13u] = 'I';
    buf[pos + 14u] = 'I';
    uint8_t *ifd = buf + pos + 15u;
    put_le16(ifd, 0x45u);
    put_le16(ifd + 2u, 3u);
    put_le32(ifd + 4u, 4u);
    put_le16(ifd + 8u, a);
    put_le16(ifd + 10u, 4u);
    put_le16(ifd + 12u, (uint16_t)(kind == OG_KIND_6K ? 6048u : 4032u));
    put_le16(ifd + 14u, (uint16_t)(kind == OG_KIND_6K ? 3402u : 2268u));
}

static void test_nraw_header(void) {
    uint8_t buf[OG_NRAW_BUFFER_SIZE];
    uint8_t before[OG_NRAW_BUFFER_SIZE];
    const uint32_t ifd_area_off = 0x1cu + 17u + 17u + 15u + 8u;

    make_header(buf, OG_KIND_6K);
    CHECK(fx_z63_opengate_fix_nraw_header(buf, OG_NRAW_BUFFER_SIZE, OG_KIND_6K) == 1);
    CHECK(peek_be16(buf + 0x1cu + 15u) == 4040u);
    CHECK(buf[0x1cu + 17u + 13u] == 6u && buf[0x1cu + 17u + 14u] == 6u);
    CHECK(peek_le16(buf + ifd_area_off) == 6u);
    CHECK(peek_le16(buf + ifd_area_off + 6u) == 4032u);
    memcpy(before, buf, sizeof(buf));
    CHECK(fx_z63_opengate_fix_nraw_header(buf, OG_NRAW_BUFFER_SIZE, OG_KIND_6K) == 0);
    CHECK(memcmp(buf, before, sizeof(buf)) == 0);

    make_header(buf, OG_KIND_4K);
    CHECK(fx_z63_opengate_fix_nraw_header(buf, OG_NRAW_BUFFER_SIZE, OG_KIND_4K) == 1);
    CHECK(peek_be16(buf + 0x1cu + 15u) == 2692u);
    CHECK(buf[0x1cu + 17u + 13u] == 6u && buf[0x1cu + 17u + 14u] == 6u);
    CHECK(buf[0x1cu + 17u + 15u] == 4u && buf[0x1cu + 17u + 16u] == 4u);
    CHECK(peek_le16(buf + ifd_area_off) == 6u);
    CHECK(peek_le16(buf + ifd_area_off + 6u) == 2688u);
    memcpy(before, buf, sizeof(buf));
    CHECK(fx_z63_opengate_fix_nraw_header(buf, OG_NRAW_BUFFER_SIZE, OG_KIND_4K) == 0);
    CHECK(memcmp(buf, before, sizeof(buf)) == 0);

    make_header(buf, OG_KIND_6K);
    memcpy(before, buf, sizeof(buf));
    CHECK(fx_z63_opengate_fix_nraw_header(buf, OG_NRAW_BUFFER_SIZE, OG_KIND_4K) == 0);
    CHECK(memcmp(buf, before, sizeof(buf)) == 0);
    make_header(buf, OG_KIND_4K);
    memcpy(before, buf, sizeof(buf));
    CHECK(fx_z63_opengate_fix_nraw_header(buf, OG_NRAW_BUFFER_SIZE, OG_KIND_6K) == 0);
    CHECK(memcmp(buf, before, sizeof(buf)) == 0);

    /* Every tampered stock value leaves the buffer untouched. */
    make_header(buf, OG_KIND_6K);
    buf[0x1cu + 16u] = 0u;
    memcpy(before, buf, sizeof(buf));
    CHECK(fx_z63_opengate_fix_nraw_header(buf, OG_NRAW_BUFFER_SIZE, OG_KIND_6K) == 0);
    CHECK(memcmp(buf, before, sizeof(buf)) == 0);

    make_header(buf, OG_KIND_4K);
    buf[0x1cu + 17u + 16u] = 5u;
    memcpy(before, buf, sizeof(buf));
    CHECK(fx_z63_opengate_fix_nraw_header(buf, OG_NRAW_BUFFER_SIZE, OG_KIND_4K) == 0);
    CHECK(memcmp(buf, before, sizeof(buf)) == 0);

    make_header(buf, OG_KIND_6K);
    put_le16(buf + ifd_area_off + 4u, 6047u);
    memcpy(before, buf, sizeof(buf));
    CHECK(fx_z63_opengate_fix_nraw_header(buf, OG_NRAW_BUFFER_SIZE, OG_KIND_6K) == 0);
    CHECK(memcmp(buf, before, sizeof(buf)) == 0);

    make_header(buf, OG_KIND_6K);
    buf[4] = 'X';
    memcpy(before, buf, sizeof(buf));
    CHECK(fx_z63_opengate_fix_nraw_header(buf, OG_NRAW_BUFFER_SIZE, OG_KIND_6K) == 0);
    CHECK(memcmp(buf, before, sizeof(buf)) == 0);

    make_header(buf, OG_KIND_6K);
    put_be32(buf + 0x14u, 72u);
    memcpy(before, buf, sizeof(buf));
    CHECK(fx_z63_opengate_fix_nraw_header(buf, OG_NRAW_BUFFER_SIZE, OG_KIND_6K) == 0);
    CHECK(memcmp(buf, before, sizeof(buf)) == 0);

    make_header(buf, OG_KIND_6K);
    put_be32(buf + 0x1cu + 17u + 8u, 0x01100101u);
    memcpy(before, buf, sizeof(buf));
    CHECK(fx_z63_opengate_fix_nraw_header(buf, OG_NRAW_BUFFER_SIZE, OG_KIND_6K) == 0);
    CHECK(memcmp(buf, before, sizeof(buf)) == 0);

    make_header(buf, OG_KIND_6K);
    memcpy(before, buf, sizeof(buf));
    CHECK(fx_z63_opengate_fix_nraw_header(buf, OG_NRAW_BUFFER_SIZE - 1u,
                                          OG_KIND_6K) == 0);
    CHECK(memcmp(buf, before, sizeof(buf)) == 0);
    CHECK(fx_z63_opengate_fix_nraw_header(NULL, OG_NRAW_BUFFER_SIZE,
                                          OG_KIND_6K) == 0);
    CHECK(fx_z63_opengate_fix_nraw_header(buf, OG_NRAW_BUFFER_SIZE,
                                          OG_KIND_OFF) == 0);
    CHECK(fx_z63_opengate_fix_nraw_header(buf, OG_NRAW_BUFFER_SIZE, 5u) == 0);
    /* Real recordings write payload_size + 0x400 into the NRAW box size. */
    make_header(buf, OG_KIND_6K);
    put_be32(buf + 0u, 0x00461000u);
    CHECK(fx_z63_opengate_fix_nraw_header(buf, OG_NRAW_BUFFER_SIZE, OG_KIND_6K) == 1);
    /* A box smaller than the header buffer is rejected. */
    make_header(buf, OG_KIND_6K);
    put_be32(buf + 0u, OG_NRAW_BUFFER_SIZE - 1u);
    CHECK(fx_z63_opengate_fix_nraw_header(buf, OG_NRAW_BUFFER_SIZE, OG_KIND_6K) == 0);
}

static void reset_replan(OgReplanState *state, uint32_t have_kind) {
    memset(state, 0, sizeof(*state));
    memcpy(state->geometry, STOCK_GEOM, sizeof(state->geometry));
    state->file_type = 6u;
    state->size_key = have_kind;
    state->rate_key = OG_NRAW_RATE_30;
    state->want = have_kind;
    state->movie_word = 1u;
    state->pipe_state = 2u;
    state->pipe_class = 7u;
}

static void test_replan(void) {
    OgReplanState state;
    OgReplanResult result;

    reset_replan(&state, OG_KIND_6K);
    state.h265_active = 1;
    fx_z63_opengate_replan_policy(&state, &result);
    CHECK(result.ran == 0 && !result.latch_stored && !result.sync_ran);
    CHECK(state.latch == 0u && state.plan_mode == 0u);
    CHECK(geom_equals(state.geometry, STOCK_GEOM));

    reset_replan(&state, OG_KIND_6K);
    state.movie_work = 1u;
    fx_z63_opengate_replan_policy(&state, &result);
    CHECK(result.ran == 0 && !result.sync_ran);
    reset_replan(&state, OG_KIND_6K);
    state.movie_out = 1u;
    fx_z63_opengate_replan_policy(&state, &result);
    CHECK(result.ran == 0 && !result.sync_ran);

    reset_replan(&state, OG_KIND_6K);
    fx_z63_opengate_replan_policy(&state, &result);
    CHECK(result.ran == 1 && result.latch_stored && result.mode_stored);
    CHECK(result.latch == OG_KIND_6K && result.plan_mode == 1u);
    CHECK(result.sync_ran && result.sync_kind == OG_KIND_6K && result.clean == 1);
    CHECK(state.latch == OG_KIND_6K && state.plan_mode == 1u);
    CHECK(geom_equals(state.geometry, OPEN6_GEOM));

    reset_replan(&state, OG_KIND_6K);
    state.rate_key = 4u;
    fx_z63_opengate_replan_policy(&state, &result);
    CHECK(result.ran == 1 && result.sync_kind == OG_KIND_OFF && result.clean == 1);
    CHECK(result.latch_stored && result.latch == OG_KIND_OFF && result.plan_mode == 1u);
    CHECK(geom_equals(state.geometry, STOCK_GEOM));

    reset_replan(&state, OG_KIND_6K);
    state.size_key = OG_KIND_4K;
    fx_z63_opengate_replan_policy(&state, &result);
    CHECK(result.latch == OG_KIND_OFF && result.plan_mode == 1u);
    CHECK(geom_equals(state.geometry, STOCK_GEOM));

    reset_replan(&state, OG_KIND_6K);
    state.geometry[3] = 777u;
    fx_z63_opengate_replan_policy(&state, &result);
    CHECK(result.ran == 1 && result.sync_ran && result.clean == 0);
    CHECK(result.sync_kind == OG_KIND_OFF);
    CHECK(result.latch_stored && result.latch == OG_KIND_OFF && result.plan_mode == 1u);
    for (uint32_t i = 0u; i < OG_SYNC_WORD_COUNT; ++i)
        CHECK(state.geometry[i] == (i == 3u ? 777u : STOCK_GEOM[i]));

    reset_replan(&state, OG_KIND_4K);
    fx_z63_opengate_replan_policy(&state, &result);
    CHECK(result.latch == OG_KIND_4K && result.plan_mode == 1u && result.clean == 1);
    CHECK(geom_equals(state.geometry, OPEN4_GEOM));

    reset_replan(&state, OG_KIND_6K);
    state.latch = OG_KIND_6K;
    state.plan_mode = 1u;
    fx_z63_opengate_replan_policy(&state, &result);
    CHECK(result.ran == 1 && !result.latch_stored && !result.mode_stored);
    CHECK(result.sync_ran && result.clean == 1);
    CHECK(geom_equals(state.geometry, OPEN6_GEOM));

    reset_replan(&state, OG_KIND_6K);
    state.latch = OG_KIND_6K;
    state.plan_mode = 0u;
    fx_z63_opengate_replan_policy(&state, &result);
    CHECK(result.latch_stored && result.latch == OG_KIND_6K);
    CHECK(result.mode_stored && result.plan_mode == 1u);

    reset_replan(&state, OG_KIND_6K);
    memcpy(state.geometry, OPEN6_GEOM, sizeof(state.geometry));
    state.latch = OG_KIND_6K;
    state.plan_mode = 1u;
    state.movie_word = 0u;
    fx_z63_opengate_replan_policy(&state, &result);
    CHECK(result.ran == 1 && result.latch_stored && result.mode_stored);
    CHECK(result.latch == OG_KIND_OFF && result.plan_mode == 0u);
    CHECK(result.sync_ran && result.sync_kind == OG_KIND_OFF);
    CHECK(state.latch == OG_KIND_OFF && state.plan_mode == 0u);
    CHECK(geom_equals(state.geometry, STOCK_GEOM));

    reset_replan(&state, OG_KIND_6K);
    memcpy(state.geometry, OPEN6_GEOM, sizeof(state.geometry));
    state.movie_word = 0u;
    state.plan_mode = 0u;
    fx_z63_opengate_replan_policy(&state, &result);
    CHECK(result.ran == 1 && !result.sync_ran && !result.latch_stored);
    CHECK(geom_equals(state.geometry, OPEN6_GEOM));

    fx_z63_opengate_replan_policy(NULL, &result);
    fx_z63_opengate_replan_policy(&state, NULL);
}

static void reset_plan(OgPlanState *state, uint32_t kind) {
    memset(state, 0, sizeof(*state));
    state->state_present = 1;
    state->spec_present = 1;
    state->spec.type = kind == OG_KIND_6K ? 6u : 11u;
    state->spec.area = 4u;
    state->spec.ext = 1u;
    state->spec.flags = 0u;
    state->movie_word = 1u;
    state->pipe_state = 2u;
    state->pipe_class = 7u;
    state->file_type = 6u;
    state->size_key = kind;
    state->rate_key = OG_NRAW_RATE_30;
    memcpy(state->geometry, STOCK_GEOM, sizeof(state->geometry));
    reset_rec6(&state->record6);
    state->record4.width = 0u;
    state->record4.row_lo = 3432u;
    state->record4.row_mid = 3432u;
    state->record4.row_hi = 2288u;
    memcpy(state->record4.block, STOCK_BLOCK, sizeof(state->record4.block));
    memcpy(state->stock_block, STOCK_BLOCK, sizeof(state->stock_block));
    memcpy(state->open_block, OPEN_BLOCK, sizeof(state->open_block));
    state->latch = kind;
    state->plan_mode = 1u;
    state->result_is_6k_record = kind == OG_KIND_6K;
    state->result_is_4k_record = kind == OG_KIND_4K;
}

static void test_plan_policy(void) {
    OgPlanState state;
    OgPlanResult result;

    reset_plan(&state, OG_KIND_6K);
    fx_z63_opengate_plan_policy(&state, &result);
    CHECK(result.ran == 1 && result.sync_ran && result.sync_kind == OG_KIND_6K);
    CHECK(result.clean == 1 && result.patch_kind == OG_KIND_6K && result.patch_ok == 1);
    CHECK(geom_equals(state.geometry, OPEN6_GEOM));
    CHECK(state.record6.row_lo == 4040u && state.record6.row_mid == 4040u &&
          state.record6.row_hi == 4040u);
    CHECK(memcmp(state.record6.block, OPEN_BLOCK, sizeof(state.record6.block)) == 0);
    CHECK(state.record4.row_lo == 3432u &&
          memcmp(state.record4.block, STOCK_BLOCK, sizeof(state.record4.block)) == 0);

    reset_plan(&state, OG_KIND_4K);
    fx_z63_opengate_plan_policy(&state, &result);
    CHECK(result.ran == 1 && result.sync_ran && result.sync_kind == OG_KIND_4K);
    CHECK(result.clean == 1 && result.patch_kind == OG_KIND_4K && result.patch_ok == 1);
    CHECK(geom_equals(state.geometry, OPEN4_GEOM));
    CHECK(state.record4.row_lo == 3432u && state.record4.row_hi == 2288u);
    CHECK(memcmp(state.record4.block, OPEN_BLOCK, sizeof(state.record4.block)) == 0);
    CHECK(state.record6.row_lo == 3432u &&
          memcmp(state.record6.block, STOCK_BLOCK, sizeof(state.record6.block)) == 0);

    /* Photo plan (no open-gate path) while no movie is ready lowers. */
    reset_plan(&state, OG_KIND_6K);
    state.spec.type = 0u;
    state.spec.area = 0u;
    state.movie_word = 0u;
    state.pipe_state = 0u;
    state.pipe_class = 0u;
    fx_z63_opengate_plan_policy(&state, &result);
    CHECK(result.ran == 1 && result.latch_stored && result.mode_stored);
    CHECK(result.latch == OG_KIND_OFF && result.plan_mode == 0u);
    CHECK(result.sync_ran && result.sync_kind == OG_KIND_OFF && result.clean == 1);
    CHECK(state.latch == OG_KIND_OFF && state.plan_mode == 0u);
    CHECK(geom_equals(state.geometry, STOCK_GEOM) && result.patch_kind == OG_KIND_OFF);

    /* No hold and plan mode already off: sync(0) still runs, latch untouched. */
    reset_plan(&state, OG_KIND_6K);
    state.latch = OG_KIND_OFF;
    state.plan_mode = 0u;
    state.movie_word = 0u;
    state.spec.type = 0u;
    state.spec.area = 0u;
    fx_z63_opengate_plan_policy(&state, &result);
    CHECK(result.ran == 1 && !result.latch_stored && !result.mode_stored);
    CHECK(result.sync_ran && result.sync_kind == OG_KIND_OFF);
    CHECK(geom_equals(state.geometry, STOCK_GEOM) && result.patch_kind == OG_KIND_OFF);

    /* Movie live view keeps a held plan after the movie word drops. */
    reset_plan(&state, OG_KIND_6K);
    state.movie_word = 0u;
    fx_z63_opengate_plan_policy(&state, &result);
    CHECK(result.ran == 1 && result.sync_ran && result.sync_kind == OG_KIND_6K);
    CHECK(result.patch_kind == OG_KIND_6K && result.patch_ok == 1);
    CHECK(geom_equals(state.geometry, OPEN6_GEOM));

    reset_plan(&state, OG_KIND_6K);
    state.spec.type = 11u; /* 4K path while 6K is latched */
    fx_z63_opengate_plan_policy(&state, &result);
    CHECK(result.ran == 1 && !result.sync_ran && result.patch_kind == OG_KIND_OFF);
    CHECK(geom_equals(state.geometry, STOCK_GEOM));

    reset_plan(&state, OG_KIND_6K);
    state.rate_key = 5u; /* 50p: slots refuse the latched kind */
    fx_z63_opengate_plan_policy(&state, &result);
    CHECK(result.ran == 1 && !result.sync_ran && result.patch_kind == OG_KIND_OFF);
    CHECK(geom_equals(state.geometry, STOCK_GEOM));

    reset_plan(&state, OG_KIND_6K);
    state.record6.row_mid = 777u;
    fx_z63_opengate_plan_policy(&state, &result);
    CHECK(result.ran == 1 && result.sync_ran && result.clean == 1);
    CHECK(result.patch_kind == OG_KIND_6K && result.patch_ok == 0);
    CHECK(state.record6.row_lo == 3432u && state.record6.row_mid == 777u);
    CHECK(memcmp(state.record6.block, STOCK_BLOCK, sizeof(state.record6.block)) == 0);

    reset_plan(&state, OG_KIND_6K);
    state.result_is_6k_record = 0;
    fx_z63_opengate_plan_policy(&state, &result);
    CHECK(result.ran == 1 && result.sync_ran && result.patch_kind == OG_KIND_OFF);
    CHECK(state.record6.row_lo == 3432u);

    /* H.265 session: 6K geometry only, no latch, no sync. */
    reset_plan(&state, OG_KIND_6K);
    state.h265_active = 1;
    state.latch = OG_KIND_OFF;
    state.plan_mode = 0u;
    fx_z63_opengate_plan_policy(&state, &result);
    CHECK(result.ran == 1 && !result.sync_ran && !result.latch_stored && !result.mode_stored);
    CHECK(result.patch_kind == OG_KIND_6K && result.patch_ok == 1);
    CHECK(geom_equals(state.geometry, STOCK_GEOM));
    CHECK(state.record6.row_lo == 4040u && state.record6.row_mid == 4040u &&
          state.record6.row_hi == 4040u);
    CHECK(memcmp(state.record6.block, OPEN_BLOCK, sizeof(state.record6.block)) == 0);

    reset_plan(&state, OG_KIND_4K);
    state.h265_active = 1;
    fx_z63_opengate_plan_policy(&state, &result);
    CHECK(result.ran == 1 && result.patch_kind == OG_KIND_OFF);
    CHECK(state.record4.row_lo == 3432u &&
          memcmp(state.record4.block, STOCK_BLOCK, sizeof(state.record4.block)) == 0);

    reset_plan(&state, OG_KIND_6K);
    state.h265_active = 1;
    state.result_is_6k_record = 0;
    fx_z63_opengate_plan_policy(&state, &result);
    CHECK(result.ran == 1 && result.patch_kind == OG_KIND_OFF);

    /* Selection gate and missing state/spec short-circuit everything. */
    reset_plan(&state, OG_KIND_6K);
    state.spec.type = 7u;
    state.spec.area = 2u;
    state.spec.flags = 0u;
    fx_z63_opengate_plan_policy(&state, &result);
    CHECK(result.ran == 0 && !result.sync_ran && result.patch_kind == OG_KIND_OFF);
    CHECK(geom_equals(state.geometry, STOCK_GEOM));

    reset_plan(&state, OG_KIND_6K);
    state.state_present = 0;
    fx_z63_opengate_plan_policy(&state, &result);
    CHECK(result.ran == 0 && !result.sync_ran);
    reset_plan(&state, OG_KIND_6K);
    state.spec_present = 0;
    fx_z63_opengate_plan_policy(&state, &result);
    CHECK(result.ran == 0 && !result.sync_ran);

    fx_z63_opengate_plan_policy(NULL, &result);
    fx_z63_opengate_plan_policy(&state, NULL);
}

static void reset_sens(OgSensState *state) {
    memset(state, 0, sizeof(*state));
    state->copy1_width = 6064u;
    state->copy1_rows = 3432u;
    state->copy2_rows = 3432u;
    state->copy2_rows_hi = 3432u;
    memcpy(state->copy2_block, STOCK_BLOCK, sizeof(state->copy2_block));
}

static void test_dims_sens(void) {
    OgDims dims;

    dims.width = 6064u;
    dims.rows = 3432u;
    CHECK(fx_z63_opengate_fix_dims(&dims, OG_KIND_6K, 1, OG_KIND_OFF, 0) == 1);
    CHECK(dims.width == 6064u && dims.rows == 4040u);

    dims.width = 6064u;
    dims.rows = 3432u;
    CHECK(fx_z63_opengate_fix_dims(&dims, OG_KIND_6K, 0, OG_KIND_6K, 1) == 1);
    CHECK(dims.rows == 4040u);

    dims.width = 6064u;
    dims.rows = 3432u;
    CHECK(fx_z63_opengate_fix_dims(&dims, OG_KIND_6K, 0, OG_KIND_6K, 0) == 0);
    CHECK(dims.rows == 3432u);
    CHECK(fx_z63_opengate_fix_dims(&dims, OG_KIND_6K, 0, OG_KIND_OFF, 1) == 0);
    CHECK(fx_z63_opengate_fix_dims(&dims, OG_KIND_4K, 1, OG_KIND_6K, 1) == 0);
    CHECK(dims.rows == 3432u);
    dims.width = 6060u;
    CHECK(fx_z63_opengate_fix_dims(&dims, OG_KIND_6K, 1, OG_KIND_OFF, 0) == 0);
    CHECK(fx_z63_opengate_fix_dims(NULL, OG_KIND_6K, 1, OG_KIND_OFF, 0) == 0);

    OgSensState sens;
    OgSensState before;

    reset_sens(&sens);
    CHECK(fx_z63_opengate_fix_sens(&sens, 1, OG_KIND_OFF, 0, OG_SOURCE_6K,
                                   STOCK_BLOCK, OPEN_BLOCK) == 1);
    CHECK(sens.copy1_rows == 4040u && sens.copy2_rows == 4040u &&
          sens.copy2_rows_hi == 4040u);
    CHECK(memcmp(sens.copy2_block, OPEN_BLOCK, sizeof(sens.copy2_block)) == 0);

    reset_sens(&sens);
    sens.copy1_width = 6032u;
    before = sens;
    CHECK(fx_z63_opengate_fix_sens(&sens, 1, OG_KIND_OFF, 0, OG_SOURCE_6K,
                                   STOCK_BLOCK, OPEN_BLOCK) == 0);
    CHECK(memcmp(&sens, &before, sizeof(sens)) == 0);

    reset_sens(&sens);
    sens.copy2_rows = 777u;
    before = sens;
    CHECK(fx_z63_opengate_fix_sens(&sens, 1, OG_KIND_OFF, 0, OG_SOURCE_6K,
                                   STOCK_BLOCK, OPEN_BLOCK) == 0);
    CHECK(memcmp(&sens, &before, sizeof(sens)) == 0);

    reset_sens(&sens);
    sens.copy2_block[2] = 0xDEADu;
    before = sens;
    CHECK(fx_z63_opengate_fix_sens(&sens, 1, OG_KIND_OFF, 0, OG_SOURCE_6K,
                                   STOCK_BLOCK, OPEN_BLOCK) == 0);
    CHECK(memcmp(&sens, &before, sizeof(sens)) == 0);

    reset_sens(&sens);
    CHECK(fx_z63_opengate_fix_sens(&sens, 0, OG_KIND_6K, 1, OG_SOURCE_6K,
                                   STOCK_BLOCK, OPEN_BLOCK) == 1);
    CHECK(sens.copy1_rows == 4040u && sens.copy2_rows == 4040u &&
          sens.copy2_rows_hi == 4040u);
    CHECK(memcmp(sens.copy2_block, OPEN_BLOCK, sizeof(sens.copy2_block)) == 0);

    reset_sens(&sens);
    before = sens;
    CHECK(fx_z63_opengate_fix_sens(&sens, 0, OG_KIND_6K, 0, OG_SOURCE_6K,
                                   STOCK_BLOCK, OPEN_BLOCK) == 0);
    CHECK(memcmp(&sens, &before, sizeof(sens)) == 0);

    reset_sens(&sens);
    sens.copy2_rows = 3432u;
    sens.copy2_rows_hi = 2288u;
    CHECK(fx_z63_opengate_fix_sens(&sens, 0, OG_KIND_4K, 1, OG_SOURCE_4K,
                                   STOCK_BLOCK, OPEN_BLOCK) == 1);
    CHECK(sens.copy2_rows == 3432u && sens.copy2_rows_hi == 2288u);
    CHECK(memcmp(sens.copy2_block, OPEN_BLOCK, sizeof(sens.copy2_block)) == 0);

    reset_sens(&sens);
    before = sens;
    CHECK(fx_z63_opengate_fix_sens(&sens, 0, OG_KIND_4K, 1, OG_SOURCE_6K,
                                   STOCK_BLOCK, OPEN_BLOCK) == 0);
    CHECK(fx_z63_opengate_fix_sens(&sens, 0, OG_KIND_6K, 1, OG_SOURCE_4K,
                                   STOCK_BLOCK, OPEN_BLOCK) == 0);
    CHECK(fx_z63_opengate_fix_sens(&sens, 1, OG_KIND_OFF, 0, OG_SOURCE_4K,
                                   STOCK_BLOCK, OPEN_BLOCK) == 0);
    CHECK(memcmp(&sens, &before, sizeof(sens)) == 0);

    reset_sens(&sens);
    CHECK(fx_z63_opengate_fix_sens(&sens, 1, OG_KIND_4K, 1, OG_SOURCE_4K,
                                   STOCK_BLOCK, OPEN_BLOCK) == 1);
    CHECK(sens.copy2_rows == 3432u &&
          memcmp(sens.copy2_block, OPEN_BLOCK, sizeof(sens.copy2_block)) == 0);

    CHECK(fx_z63_opengate_fix_sens(NULL, 1, OG_KIND_6K, 1, OG_SOURCE_6K,
                                   STOCK_BLOCK, OPEN_BLOCK) == 0);
    CHECK(fx_z63_opengate_fix_sens(&sens, 1, OG_KIND_6K, 1, OG_SOURCE_6K,
                                   NULL, OPEN_BLOCK) == 0);
    CHECK(fx_z63_opengate_fix_sens(&sens, 1, OG_KIND_6K, 1, OG_SOURCE_6K,
                                   STOCK_BLOCK, NULL) == 0);
}

static void base_leaf(OgLeafInput *in) {
    memset(in, 0, sizeof(*in));
    in->field4 = 3u;
    in->field0c = 4u;
    in->field14 = 1u;
    in->field1c = 0u;
    in->field20 = 4u;
    in->field24 = 3u;
    in->field2c = 0u;
}

static void test_leaves_and_classify(void) {
    OgLeafInput in;
    OgPair out;
    OgPair before;

    /* eb40 */
    base_leaf(&in);
    in.field24 = 5u; /* not the fixed 4K path: H.265 fallback pair */
    out.width = 6064u;
    out.rows = 3432u;
    CHECK(fx_z63_opengate_leaf_eb40(&in, &out, 1, OG_KIND_OFF) == 1);
    CHECK(out.rows == 4040u);
    base_leaf(&in);
    out.width = 6064u;
    out.rows = 3432u;
    CHECK(fx_z63_opengate_leaf_eb40(&in, &out, 1, OG_KIND_OFF) == 0);
    CHECK(out.rows == 3432u);
    in.field20 = 0u;
    CHECK(fx_z63_opengate_leaf_eb40(&in, &out, 1, OG_KIND_OFF) == 1);
    CHECK(out.rows == 4040u);
    base_leaf(&in);
    out.width = 4040u;
    out.rows = 2288u;
    CHECK(fx_z63_opengate_leaf_eb40(&in, &out, 0, OG_KIND_4K) == 1);
    CHECK(out.rows == 2692u);
    out.width = 4040u;
    out.rows = 2276u;
    before = out;
    CHECK(fx_z63_opengate_leaf_eb40(&in, &out, 0, OG_KIND_6K) == 0);
    CHECK(memcmp(&out, &before, sizeof(out)) == 0);
    CHECK(fx_z63_opengate_leaf_eb40(&in, &out, 0, OG_KIND_OFF) == 0);
    CHECK(fx_z63_opengate_leaf_eb40(NULL, &out, 1, OG_KIND_4K) == 0);
    CHECK(fx_z63_opengate_leaf_eb40(&in, NULL, 1, OG_KIND_4K) == 0);

    /* ebc0 */
    base_leaf(&in);
    out.width = 6064u;
    out.rows = 3432u;
    CHECK(fx_z63_opengate_leaf_ebc0(&in, &out, 1, OG_KIND_OFF) == 1);
    CHECK(out.rows == 4040u);
    base_leaf(&in);
    in.flag0 = 1u;
    out.width = 6064u;
    out.rows = 3432u;
    CHECK(fx_z63_opengate_leaf_ebc0(&in, &out, 1, OG_KIND_OFF) == 0);
    base_leaf(&in);
    out.width = 4040u;
    out.rows = 2276u;
    CHECK(fx_z63_opengate_leaf_ebc0(&in, &out, 0, OG_KIND_4K) == 1);
    CHECK(out.rows == 2692u);
    base_leaf(&in);
    in.field20 = 0u;
    out.width = 6060u;
    out.rows = 3410u;
    CHECK(fx_z63_opengate_leaf_ebc0(&in, &out, 0, OG_KIND_6K) == 1);
    CHECK(out.rows == 4040u);
    base_leaf(&in);
    out.width = 6060u;
    out.rows = 3410u;
    CHECK(fx_z63_opengate_leaf_ebc0(&in, &out, 0, OG_KIND_6K) == 0);
    CHECK(fx_z63_opengate_leaf_ebc0(&in, &out, 0, OG_KIND_OFF) == 0);

    /* ec38 */
    base_leaf(&in);
    in.field1c = 1u;
    out.width = 3466u;
    out.rows = 2268u;
    CHECK(fx_z63_opengate_leaf_ec38(&in, &out, OG_KIND_4K) == 1);
    CHECK(out.rows == 2688u);
    base_leaf(&in);
    out.width = 4032u;
    out.rows = 2268u;
    CHECK(fx_z63_opengate_leaf_ec38(&in, &out, OG_KIND_4K) == 1);
    CHECK(out.rows == 2688u);
    out.width = 3466u;
    out.rows = 2268u;
    CHECK(fx_z63_opengate_leaf_ec38(&in, &out, OG_KIND_4K) == 0);
    CHECK(out.rows == 2268u);
    out.width = 4032u;
    CHECK(fx_z63_opengate_leaf_ec38(&in, &out, OG_KIND_6K) == 0);
    CHECK(fx_z63_opengate_leaf_ec38(&in, &out, OG_KIND_OFF) == 0);

    /* ee00 */
    base_leaf(&in);
    in.field24 = 5u;
    in.field2c = 1u;
    in.field20 = 1u; /* selector 2: the 3:2 window in the H.265 session */
    out.width = 5760u;
    out.rows = 3240u;
    CHECK(fx_z63_opengate_leaf_ee00(&in, &out, 1, OG_KIND_OFF) == 1);
    CHECK(out.rows == 3840u);
    out.width = 5760u;
    out.rows = 3240u;
    in.field20 = 2u; /* selector 7 keeps stock rows in the H.265 session */
    CHECK(fx_z63_opengate_leaf_ee00(&in, &out, 1, OG_KIND_OFF) == 0);
    CHECK(out.rows == 3240u);
    in.field20 = 1u;
    in.field1c = 1u;
    CHECK(fx_z63_opengate_leaf_ee00(&in, &out, 1, OG_KIND_OFF) == 0);
    in.field1c = 0u;
    in.field2c = 0u;
    in.flag28 = 1u; /* +0x28 set with +0x2C clear selects class 1 */
    CHECK(fx_z63_opengate_leaf_ee00(&in, &out, 1, OG_KIND_OFF) == 0);
    base_leaf(&in);
    in.field24 = 5u;
    in.field2c = 1u;
    in.field20 = 2u; /* selector 7: the N-RAW 6K path */
    out.width = 6048u;
    out.rows = 3402u;
    CHECK(fx_z63_opengate_leaf_ee00(&in, &out, 0, OG_KIND_6K) == 1);
    CHECK(out.rows == 4032u);
    out.width = 6048u;
    out.rows = 3402u;
    in.field20 = 1u; /* selector 2 is not the 6K path */
    CHECK(fx_z63_opengate_leaf_ee00(&in, &out, 0, OG_KIND_6K) == 0);
    in.field20 = 2u;
    CHECK(fx_z63_opengate_leaf_ee00(&in, &out, 0, OG_KIND_4K) == 0);
    CHECK(fx_z63_opengate_leaf_ee00(&in, &out, 0, OG_KIND_OFF) == 0);
    in.field24 = 3u; /* the fixed 4K window: neither leaf-ee00 path */
    CHECK(fx_z63_opengate_leaf_ee00(&in, &out, 0, OG_KIND_6K) == 0);

    /* classifier */
    CHECK(fx_z63_opengate_classify(OG_KIND_OFF, 0, 10u, 5u, 7u) == 10u);
    CHECK(fx_z63_opengate_classify(OG_KIND_OFF, 0, 3u, 5u, 7u) == 3u);
    CHECK(fx_z63_opengate_classify(OG_KIND_OFF, 1, 10u, 5u, 7u) == 8u);
    CHECK(fx_z63_opengate_classify(OG_KIND_6K, 0, 10u, 5u, 7u) == 8u);
    CHECK(fx_z63_opengate_classify(OG_KIND_4K, 0, 10u, 5u, 7u) == 8u);
    CHECK(fx_z63_opengate_classify(OG_KIND_6K, 0, 3u, 5u, 7u) == 3u);
    CHECK(fx_z63_opengate_classify(OG_KIND_6K, 0, 10u, 4u, 7u) == 10u);
    CHECK(fx_z63_opengate_classify(OG_KIND_6K, 0, 10u, 5u, 6u) == 8u);
    CHECK(fx_z63_opengate_classify(OG_KIND_6K, 0, 10u, 5u, 5u) == 8u);
    CHECK(fx_z63_opengate_classify(OG_KIND_6K, 0, 10u, 5u, 4u) == 8u);
    CHECK(fx_z63_opengate_classify(OG_KIND_6K, 0, 10u, 5u, 3u) == 8u);
    CHECK(fx_z63_opengate_classify(OG_KIND_6K, 0, 10u, 5u, 0u) == 8u);
    CHECK(fx_z63_opengate_classify(OG_KIND_6K, 0, 10u, 5u, 100u) == 8u);
}

static void test_frame_and_af(void) {
    CHECK(fx_z63_opengate_frame_row_state(1u, 1) == 0u);
    CHECK(fx_z63_opengate_frame_row_state(1u, 0) == 1u);
    CHECK(fx_z63_opengate_frame_row_state(0u, 1) == 0u);
    CHECK(fx_z63_opengate_frame_row_state(2u, 1) == 2u);

    for (uint32_t row = 0x3109u; row <= 0x310bu; ++row) {
        CHECK(fx_z63_opengate_frame_select_row(2u, row) == row + 7u);
        CHECK(fx_z63_opengate_frame_select_row(3u, row) == row);
        CHECK(fx_z63_opengate_frame_select_row(6u, row) == row);
    }
    for (uint32_t row = 0x311au; row <= 0x311cu; ++row) {
        CHECK(fx_z63_opengate_frame_select_row(3u, row) == row + 7u);
        CHECK(fx_z63_opengate_frame_select_row(2u, row) == row);
        CHECK(fx_z63_opengate_frame_select_row(6u, row) == row);
    }
    CHECK(fx_z63_opengate_frame_select_row(2u, 0x3108u) == 0x3108u);
    CHECK(fx_z63_opengate_frame_select_row(2u, 0x310cu) == 0x310cu);
    CHECK(fx_z63_opengate_frame_select_row(3u, 0x3119u) == 0x3119u);
    CHECK(fx_z63_opengate_frame_select_row(3u, 0x311du) == 0x311du);

    /* AF family */
    CHECK(fx_z63_opengate_af_family_override(OG_KIND_6K, 10u, 4u) == 1);
    CHECK(fx_z63_opengate_af_family_override(OG_KIND_6K, 12u, 4u) == 1);
    CHECK(fx_z63_opengate_af_family_override(OG_KIND_6K, 11u, 4u) == 0);
    CHECK(fx_z63_opengate_af_family_override(OG_KIND_6K, 13u, 4u) == 0);
    CHECK(fx_z63_opengate_af_family_override(OG_KIND_4K, 11u, 4u) == 1);
    CHECK(fx_z63_opengate_af_family_override(OG_KIND_4K, 13u, 4u) == 1);
    CHECK(fx_z63_opengate_af_family_override(OG_KIND_4K, 10u, 4u) == 0);
    CHECK(fx_z63_opengate_af_family_override(OG_KIND_6K, 10u, 5u) == 0);
    CHECK(fx_z63_opengate_af_family_override(OG_KIND_OFF, 10u, 4u) == 0);

    /* AF area property */
    uint32_t area = 4u;
    CHECK(fx_z63_opengate_af_area_override(OG_KIND_6K, 1, 0x2024u, &area) == 1);
    CHECK(area == 0u);
    area = 2u;
    CHECK(fx_z63_opengate_af_area_override(OG_KIND_6K, 1, 0x2024u, &area) == 0);
    CHECK(area == 2u);
    area = 4u;
    CHECK(fx_z63_opengate_af_area_override(OG_KIND_6K, 1, 0x2025u, &area) == 0);
    CHECK(area == 4u);
    CHECK(fx_z63_opengate_af_area_override(OG_KIND_6K, 0, 0x2024u, &area) == 0);
    CHECK(fx_z63_opengate_af_area_override(OG_KIND_OFF, 1, 0x2024u, &area) == 0);
    CHECK(area == 4u);
    CHECK(fx_z63_opengate_af_area_override(OG_KIND_6K, 1, 0x2024u, NULL) == 0);

    /* AF grid */
    uint64_t table[OG_AF_GRID_KIND_COUNT];
    memset(table, 0, sizeof(table));
    table[2] = 2u;
    table[3] = 9u;
    uint32_t idx = 99u;
    CHECK(fx_z63_opengate_af_grid_lookup_kind(0x0Cu, 3u, &idx) == 1 && idx == 2u);
    CHECK(fx_z63_opengate_af_grid_lookup_kind(0x0Du, 4u, &idx) == 1 && idx == 3u);
    CHECK(fx_z63_opengate_af_grid_lookup_kind(0x0Cu, 1u, &idx) == 1 && idx == 0u);
    CHECK(fx_z63_opengate_af_grid_lookup_kind(0x0Eu, 3u, &idx) == 0);
    CHECK(fx_z63_opengate_af_grid_lookup_kind(0x0Cu, 0u, &idx) == 0);
    CHECK(fx_z63_opengate_af_grid_lookup_kind(0x0Cu, 0x4Du, &idx) == 0);
    CHECK(fx_z63_opengate_af_grid_lookup_kind(0x0Cu, 0x4Cu, &idx) == 1 && idx == 75u);
    CHECK(fx_z63_opengate_af_grid_lookup_kind(0x0Cu, 3u, NULL) == 0);

    uint32_t area0[7] = {0x11u, 0x12u, 0x13u, 0x14u, 0x15u, 0x16u, 0x17u};
    uint32_t zero0[7] = {0u, 0u, 0u, 0u, 0u, 0u, 0u};
    CHECK(fx_z63_opengate_af_grid_use_zero_area(OG_KIND_6K, 0x0Cu, 4u, 3u, table,
                                                OG_AF_GRID_KIND_COUNT, area0) == 1);
    CHECK(fx_z63_opengate_af_grid_use_zero_area(OG_KIND_6K, 0x0Cu, 4u, 4u, table,
                                                OG_AF_GRID_KIND_COUNT, area0) == 0);
    CHECK(fx_z63_opengate_af_grid_use_zero_area(OG_KIND_6K, 0x0Cu, 4u, 3u, table,
                                                OG_AF_GRID_KIND_COUNT, zero0) == 0);
    CHECK(fx_z63_opengate_af_grid_use_zero_area(OG_KIND_6K, 0x0Cu, 4u, 0x4Du, table,
                                                OG_AF_GRID_KIND_COUNT, area0) == 1);
    CHECK(fx_z63_opengate_af_grid_use_zero_area(OG_KIND_6K, 0x0Eu, 4u, 3u, table,
                                                OG_AF_GRID_KIND_COUNT, area0) == 1);
    CHECK(fx_z63_opengate_af_grid_use_zero_area(OG_KIND_6K, 0x0Eu, 4u, 3u, NULL,
                                                0u, area0) == 1);
    CHECK(fx_z63_opengate_af_grid_use_zero_area(OG_KIND_6K, 0x0Cu, 4u, 3u, NULL,
                                                OG_AF_GRID_KIND_COUNT, area0) == 0);
    CHECK(fx_z63_opengate_af_grid_use_zero_area(OG_KIND_6K, 0x0Cu, 4u, 3u, table,
                                                2u, area0) == 0);
    CHECK(fx_z63_opengate_af_grid_use_zero_area(OG_KIND_6K, 0x0Cu, 5u, 3u, table,
                                                OG_AF_GRID_KIND_COUNT, area0) == 0);
    CHECK(fx_z63_opengate_af_grid_use_zero_area(OG_KIND_OFF, 0x0Cu, 4u, 3u, table,
                                                OG_AF_GRID_KIND_COUNT, area0) == 0);
    CHECK(fx_z63_opengate_af_grid_use_zero_area(OG_KIND_6K, 0x0Cu, 4u, 3u, table,
                                                OG_AF_GRID_KIND_COUNT, NULL) == 0);

    /* AF zoom */
    CHECK(fx_z63_opengate_af_zoom_value(OG_KIND_6K, 0x2024u, 4u) == 0u);
    CHECK(fx_z63_opengate_af_zoom_value(OG_KIND_6K, 0x2024u, 2u) == 2u);
    CHECK(fx_z63_opengate_af_zoom_value(OG_KIND_6K, 0x2025u, 4u) == 4u);
    CHECK(fx_z63_opengate_af_zoom_value(OG_KIND_OFF, 0x2024u, 4u) == 4u);

    /* AF bounds: three known source rectangles, first exact match only */
    OgAfBounds bounds;
    bounds.width = 1024u;
    bounds.height = 682u;
    bounds.x0 = 0u;
    bounds.y0 = 54u;
    bounds.x1 = 1024u;
    bounds.y1 = 630u;
    CHECK(fx_z63_opengate_af_bounds_policy(OG_KIND_6K, &bounds) == 1);
    CHECK(bounds.y0 == 0u && bounds.y1 == 682u);
    bounds.width = 1024u;
    bounds.height = 682u;
    bounds.x0 = 0u;
    bounds.y0 = 54u;
    bounds.x1 = 800u;
    bounds.y1 = 630u;
    CHECK(fx_z63_opengate_af_bounds_policy(OG_KIND_6K, &bounds) == 0);
    CHECK(bounds.y0 == 54u && bounds.y1 == 630u);
    bounds.width = 1600u;
    bounds.height = 1200u;
    bounds.x0 = 0u;
    bounds.y0 = 152u;
    bounds.x1 = 1600u;
    bounds.y1 = 1052u;
    CHECK(fx_z63_opengate_af_bounds_policy(OG_KIND_4K, &bounds) == 1);
    CHECK(bounds.y0 == 66u && bounds.y1 == 1132u);
    bounds.y0 = 238u;
    bounds.x0 = 160u;
    bounds.x1 = 1440u;
    bounds.y1 = 958u;
    CHECK(fx_z63_opengate_af_bounds_policy(OG_KIND_6K, &bounds) == 1);
    CHECK(bounds.y0 == 174u && bounds.y1 == 1026u);
    bounds.width = 1024u;
    bounds.height = 682u;
    bounds.x0 = 0u;
    bounds.y0 = 54u;
    bounds.x1 = 1024u;
    bounds.y1 = 630u;
    CHECK(fx_z63_opengate_af_bounds_policy(OG_KIND_OFF, &bounds) == 0);
    CHECK(bounds.y0 == 54u && bounds.y1 == 630u);
    CHECK(fx_z63_opengate_af_bounds_policy(OG_KIND_6K, NULL) == 0);

    /* AF display size and lit points */
    CHECK(fx_z63_opengate_af_disp_redirect(OG_KIND_6K, 4u, 2u) == 1);
    CHECK(fx_z63_opengate_af_disp_redirect(OG_KIND_6K, 4u, 3u) == 0);
    CHECK(fx_z63_opengate_af_disp_redirect(OG_KIND_6K, 3u, 2u) == 0);
    CHECK(fx_z63_opengate_af_disp_redirect(OG_KIND_OFF, 4u, 2u) == 0);

    CHECK(fx_z63_opengate_af_lit_value(OG_KIND_6K, 4u, 0u, 4u) == 0u);
    CHECK(fx_z63_opengate_af_lit_value(OG_KIND_6K, 4u, 6u, 4u) == 4u);
    CHECK(fx_z63_opengate_af_lit_value(OG_KIND_6K, 3u, 0u, 4u) == 4u);
    CHECK(fx_z63_opengate_af_lit_value(OG_KIND_6K, 4u, 0u, 1u) == 1u);
    CHECK(fx_z63_opengate_af_lit_value(OG_KIND_OFF, 4u, 0u, 4u) == 4u);
}

int main(void) {
    test_kind_rules();
    test_sync();
    test_plan_record();
    test_nraw_header();
    test_replan();
    test_plan_policy();
    test_dims_sens();
    test_leaves_and_classify();
    test_frame_and_af();
    if (failures) {
        printf("FAIL opengate_policy: %u/%u assertions failed\n", failures, checks);
        return 1;
    }
    printf("PASS opengate_policy: %u assertions\n", checks);
    return 0;
}
