#include "prores_opengate_policy.h"
#include "opengate_policy.h"

#include <stdio.h>

static unsigned checks;
static unsigned failures;

#define CHECK(expr)                                                            \
    do {                                                                       \
        ++checks;                                                              \
        if (!(expr)) {                                                         \
            ++failures;                                                        \
            printf("FAIL prores_opengate_policy_test.c:%u: %s\n",             \
                   (unsigned)__LINE__, #expr);                                 \
        }                                                                      \
    } while (0)

static void test_admission(void) {
    for (uint32_t file_type = 0u; file_type < 12u; ++file_type) {
        int supported = file_type == OG_FILE_NRAW || file_type == OG_FILE_PRORES_422 ||
                        file_type == OG_FILE_PRORES_RAW;
        CHECK(fx_z63_opengate_file_supported(file_type) == supported);
    }
    for (uint32_t word = 0u; word < 8u; ++word) {
        CHECK(fx_z63_opengate_prores_request_admitted(OG_FILE_PRORES_422, word, word) ==
              (word >= 1u && word <= 3u));
        CHECK(fx_z63_opengate_prores_request_admitted(OG_FILE_PRORES_RAW, word, word) ==
              (word >= 3u && word <= 5u));
        CHECK(fx_z63_opengate_prores_request_admitted(OG_FILE_NRAW, word, word) == 0);
    }
    CHECK(fx_z63_opengate_prores_request_admitted(OG_FILE_PRORES_422, 2u, 5u) == 0);
    CHECK(fx_z63_opengate_prores_request_admitted(OG_FILE_PRORES_422, 0u, 1u) == 0);
    /* Stock only requires each word to fall in the range; 5 and 3 are both
     * admitted for RAW, 2 and 6 are not. */
    CHECK(fx_z63_opengate_prores_request_admitted(OG_FILE_PRORES_RAW, 5u, 3u) == 1);
    CHECK(fx_z63_opengate_prores_request_admitted(OG_FILE_PRORES_RAW, 2u, 5u) == 0);
    CHECK(fx_z63_opengate_prores_request_admitted(OG_FILE_PRORES_RAW, 5u, 6u) == 0);
}

static void test_rate_policy(void) {
    static const uint32_t types[] = {OG_FILE_PRORES_422, OG_FILE_PRORES_RAW, OG_FILE_NRAW};
    static const uint32_t kinds[] = {OG_KIND_4K, OG_KIND_6K};
    for (uint32_t t = 0u; t < 3u; ++t) {
        for (uint32_t k = 0u; k < 2u; ++k) {
            for (uint32_t rate = 0u; rate < 12u; ++rate) {
                int row_ok = rate >= OG_PRORES_RATE_30 && rate <= OG_PRORES_RATE_24;
                int raw_6k_30 = types[t] == OG_FILE_PRORES_RAW && kinds[k] == OG_KIND_6K &&
                                rate == OG_PRORES_RATE_30;
                CHECK(fx_z63_opengate_rate_policy(types[t], kinds[k], rate) ==
                      (row_ok && !raw_6k_30));
            }
        }
    }
    for (uint32_t bad = 0u; bad < 12u; ++bad) {
        if (bad == OG_KIND_4K || bad == OG_KIND_6K) continue;
        CHECK(!fx_z63_opengate_rate_policy(OG_FILE_PRORES_RAW, bad, OG_PRORES_RATE_25));
    }
    CHECK(!fx_z63_opengate_rate_policy(2u, OG_KIND_6K, OG_PRORES_RATE_25));
}

static void test_row_geometry(void) {
    uint16_t open = 0u;
    /* The four stock rows map exactly. */
    CHECK(fx_z63_opengate_prores_row_open_height(OG_FILE_PRORES_422, OG_KIND_6K, 5376u, 3024u,
                                                 &open) == 1);
    CHECK(open == 3584u);
    CHECK(fx_z63_opengate_prores_row_open_height(OG_FILE_PRORES_422, OG_KIND_4K, 3840u, 2160u,
                                                 &open) == 1);
    CHECK(open == 2560u);
    CHECK(fx_z63_opengate_prores_row_open_height(OG_FILE_PRORES_RAW, OG_KIND_6K, 6060u, 3410u,
                                                 &open) == 1);
    CHECK(open == 4040u);
    CHECK(fx_z63_opengate_prores_row_open_height(OG_FILE_PRORES_RAW, OG_KIND_4K, 4040u, 2276u,
                                                 &open) == 1);
    CHECK(open == 2692u);
    /* A row of another size, a row already rewritten, or a foreign kind or
     * file type is left alone. */
    CHECK(fx_z63_opengate_prores_row_open_height(OG_FILE_PRORES_422, OG_KIND_6K, 5376u, 3584u,
                                                 &open) == 0);
    CHECK(fx_z63_opengate_prores_row_open_height(OG_FILE_PRORES_422, OG_KIND_6K, 3840u, 3024u,
                                                 &open) == 0);
    CHECK(fx_z63_opengate_prores_row_open_height(OG_FILE_PRORES_422, OG_KIND_6K, 1920u, 1080u,
                                                 &open) == 0);
    CHECK(fx_z63_opengate_prores_row_open_height(OG_FILE_PRORES_RAW, OG_KIND_6K, 6060u, 4040u,
                                                 &open) == 0);
    CHECK(fx_z63_opengate_prores_row_open_height(OG_FILE_PRORES_422, OG_KIND_6K, 6060u, 3410u,
                                                 &open) == 0);
    CHECK(fx_z63_opengate_prores_row_open_height(OG_FILE_PRORES_RAW, OG_KIND_4K, 5376u, 3024u,
                                                 &open) == 0);
    CHECK(fx_z63_opengate_prores_row_open_height(OG_FILE_PRORES_422, OG_KIND_6K, 5376u, 3024u,
                                                 NULL) == 0);
    /* Sample description follows the same table. */
    CHECK(fx_z63_opengate_prores_sample_height(OG_FILE_PRORES_422, OG_KIND_6K, 5376u, 3024u) ==
          3584u);
    CHECK(fx_z63_opengate_prores_sample_height(OG_FILE_PRORES_RAW, OG_KIND_4K, 4040u, 2276u) ==
          2692u);
    CHECK(fx_z63_opengate_prores_sample_height(OG_FILE_PRORES_422, OG_KIND_6K, 5376u, 3584u) ==
          0u);
    CHECK(fx_z63_opengate_prores_sample_height(OG_FILE_PRORES_RAW, OG_KIND_6K, 4040u, 3410u) ==
          0u);
    CHECK(fx_z63_opengate_prores_sample_height(OG_FILE_NRAW, OG_KIND_6K, 6048u, 3402u) == 0u);
}

static void test_scale(void) {
    uint32_t num = 0u, den = 0u;
    CHECK(fx_z63_opengate_prores_rate_scale(OG_FILE_PRORES_422, OG_KIND_6K, &num, &den) == 1);
    CHECK(num == 3584u && den == 3024u);
    CHECK(fx_z63_opengate_prores_rate_scale(OG_FILE_PRORES_422, OG_KIND_4K, &num, &den) == 1);
    CHECK(num == 2560u && den == 2160u);
    CHECK(fx_z63_opengate_prores_rate_scale(OG_FILE_PRORES_RAW, OG_KIND_6K, &num, &den) == 1);
    CHECK(num == 4040u && den == 3410u);
    CHECK(fx_z63_opengate_prores_rate_scale(OG_FILE_PRORES_RAW, OG_KIND_4K, &num, &den) == 1);
    CHECK(num == 2692u && den == 2276u);
    CHECK(fx_z63_opengate_prores_rate_scale(OG_FILE_NRAW, OG_KIND_6K, &num, &den) == 0);
    CHECK(fx_z63_opengate_prores_rate_scale(OG_FILE_PRORES_422, OG_KIND_6K, NULL, &den) == 0);
    CHECK(fx_z63_opengate_prores_rate_scale(OG_FILE_PRORES_422, OG_KIND_6K, &num, NULL) == 0);

    /* Stock 422 6K 30p row: 2013 Mbit/s becomes 2.38 Gbit/s, under the
     * 4.998 Gbit/s the stock RAW 6K 30p row allocates. */
    const uint64_t stock = 2013u * 1000000u;
    const uint64_t open = fx_z63_opengate_prores_bps_scale(stock, 3584u, 3024u);
    CHECK(open > 2380000000ull && open < 2390000000ull);
    CHECK(open < 4998u * 1000000ull);
    /* No overflow: the split multiply stays inside 64 bits. */
    const uint64_t huge = fx_z63_opengate_prores_bps_scale(UINT64_MAX, 3584u, 3024u);
    CHECK(huge >= stock);
    CHECK(fx_z63_opengate_prores_bps_scale(stock, 0u, 3024u) == stock);
    CHECK(fx_z63_opengate_prores_bps_scale(stock, 3584u, 0u) == stock);
    CHECK(fx_z63_opengate_prores_bps_scale(0u, 3584u, 3024u) == 0u);
}

static void test_budget_evidence(void) {
    /* Every 6K RAW stock rate row that carries a rate is under the open
     * 30p budget or belongs to a closed rate; this pins the data the RAW 6K
     * 30p decision rests on. */
    uint32_t max_raw = 0u;
    for (uint32_t i = 0u; i < og_prores_rate_row_count; ++i) {
        const OgProResRateRow *row = &og_prores_rate_rows[i];
        if (row->width == 6060u && row->mbps > max_raw) max_raw = row->mbps;
    }
    CHECK(max_raw == 4998u);
    CHECK(max_raw * 4040u / 3410u > max_raw);
    CHECK(!fx_z63_opengate_rate_policy(OG_FILE_PRORES_RAW, OG_KIND_6K, OG_PRORES_RATE_30));
    CHECK(fx_z63_opengate_rate_policy(OG_FILE_PRORES_RAW, OG_KIND_6K, OG_PRORES_RATE_25));
    CHECK(fx_z63_opengate_rate_policy(OG_FILE_PRORES_RAW, OG_KIND_6K, OG_PRORES_RATE_24));
}

int main(void) {
    test_admission();
    test_rate_policy();
    test_row_geometry();
    test_scale();
    test_budget_evidence();
    if (failures) {
        printf("FAIL prores_opengate_policy: %u/%u assertions failed\n", failures, checks);
        return 1;
    }
    printf("PASS prores_opengate_policy: %u assertions\n", checks);
    return 0;
}
