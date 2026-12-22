#include "noise_filter_policy.h"
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)

int main(void)
{
    const int64_t one = INT64_C(1) << 30;
    for (uint32_t s = 0u; s < NOISE_FILTER_STAGES; ++s) {
        const int64_t a1 = k_noise_filter_cascade[s][3], a2 = k_noise_filter_cascade[s][4];
        CHECK(a2 < one && a2 > -one && a1 < one + a2 && -a1 < one + a2);
    }
    CHECK(noise_filter_needs_set(1u, 0u));
    CHECK(!noise_filter_needs_set(1u, 1u));
    CHECK(!noise_filter_needs_set(0u, 0u));
    puts("PASS noise_filter policy");
    return 0;
}
