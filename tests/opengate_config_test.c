#include "fenestra_opengate_service.h"
#include "opengate_config.h"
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
            printf("FAIL opengate_config_test.c:%u: %s\n",                     \
                   (unsigned)__LINE__, #expr);                                 \
        }                                                                      \
    } while (0)

int main(void) {
    og_policy_config_t c;
    CHECK(!og_policy_config(NULL));
    CHECK(og_policy_config(&c));

    static const uint32_t reserved[4] = {0u, 0u, 0u, 0u};
    CHECK(memcmp(c.reserved, reserved, sizeof(reserved)) == 0);
    CHECK(c.file_h265_8 == 2u);
    CHECK(c.file_h265_10 == 3u);
    CHECK(c.file_prores_422 == 4u);
    CHECK(c.file_prores_raw == 5u);
    CHECK(c.file_nraw == 6u);
    CHECK(c.movie_ready == 1u && c.pipe_running == 2u);
    CHECK(c.pipe_class_first == 6u && c.pipe_class_last == 11u);
    CHECK(c.prores_422_base == 1u && c.prores_raw_base == 3u &&
          c.prores_request_span == 2u);
    CHECK(c.plan_area == 4u);
    CHECK(c.plan_6k_mask == ((1u << 5) | (1u << 6) | (1u << 9) |
                              (1u << 10) | (1u << 12)));
    CHECK(c.plan_4k_mask == ((1u << 11) | (1u << 13)));
    CHECK((c.plan_6k_mask & c.plan_4k_mask) == 0u);
    CHECK(c.select_always_mask == ((1u << 0) | (1u << 1) | (1u << 23)));
    CHECK(c.select_ext_mask == ((1u << 2) | (1u << 3) | (1u << 4) | (1u << 8)));
    CHECK(c.select_ext_min == 2u);
    CHECK(c.select_ext_areas_mask == ((1u << 4) | (1u << 5)));
    CHECK(c.select_noext_area4_mask == ((1u << 4) | (1u << 8)));
    CHECK(c.select_area4_mask == ((1u << 5) | (1u << 10) | (1u << 12)));
    CHECK(c.select_area45_mask == ((1u << 6) | (1u << 9) |
                                    (1u << 11) | (1u << 13)));
    CHECK(c.select_flags_mask == 1u && c.select_fallback_max_area == 1u);
    CHECK(c.classify_in0 == 5u && c.classify_first == 10u &&
          c.classify_last == 13u && c.classify_mode == 8u);
    CHECK(c.frame8_first == 0x3109u && c.frame8_last == 0x310bu);
    CHECK(c.frame10_first == 0x311au && c.frame10_last == 0x311cu);
    CHECK(c.frame_add == 7u);

    CHECK(sizeof(og_policy_config_t) + sizeof(uint32_t) ==
          sizeof(FxZ63OpenGatePolicySet));
    CHECK(sizeof(FxZ63OpenGatePolicySet) == 152u);

    if (failures) {
        printf("FAIL opengate_config: %u/%u assertions failed\n", failures, checks);
        return 1;
    }
    printf("PASS opengate_config: %u assertions\n", checks);
    return 0;
}
