#include "prores_policy_build.h"

/* Bit rate ratios. Source: Apple, "Apple ProRes" white paper, April 2022,
 * appendix with the target data rates, Mb/s columns; the rows also in the June
 * 2014 edition are the same there.
 * Rows used: 3840x2160, 4096x2160, 5120x2700, 6144x3240 and 8192x4320, each at
 * 24p, 25p, 30p, 50p and 60p, 25 rows. The table is rounded to whole Mb/s, which
 * is +-1 % for Proxy in the 1920x1080 rows, so smaller sizes are left out.
 * Each weight is the sum of that grade's column over the 25 rows; a ratio is
 * grade sum / HQ sum, in which the rounding errors largely cancel:
 *   422    38620 / 57932 = 0.6666   (rows incl. 1920x1080: 0.6630 .. 0.6682)
 *   LT     26886 / 57932 = 0.4641   (0.4620 .. 0.4659)
 *   Proxy  11941 / 57932 = 0.2061   (0.2045 .. 0.2071)
 * One ratio per grade is enough because all rows agree within the rounding. */
static const struct {
    uint32_t encoder_value;   /* spec 5 #3, unchecked: the camera test decides */
    uint32_t rate_weight;
    char format[5];
    char name[RWPR_NAME_FIELD];
} grade_facts[RWPR_GRADES] = {
    [RWPR_HQ]    = {0u, 57932u, "apch", "Apple ProRes 422 HQ"},
    [RWPR_422]   = {1u, 38620u, "apcn", "Apple ProRes 422"},
    [RWPR_LT]    = {2u, 26886u, "apcs", "Apple ProRes 422 LT"},
    [RWPR_PROXY] = {3u, 11941u, "apco", "Apple ProRes 422 Proxy"},
};

void rwpr_build_policy(RwprPolicyRecord *out, uint32_t grades) {
    *out = (RwprPolicyRecord){.magic = RWPR_POLICY_MAGIC, .version = RWPR_POLICY_VERSION, .bytes = sizeof(*out),
                              .grades = (grades & ((1u << RWPR_GRADES) - 1u)) | 1u << RWPR_HQ};
    for (uint32_t g = 0; g < RWPR_GRADES; ++g) {
        if (!(out->grades >> g & 1u)) continue;
        RwprPolicyRow *row = &out->row[g];
        row->encoder_value = grade_facts[g].encoder_value;
        row->rate_weight = grade_facts[g].rate_weight;
        for (uint32_t i = 0; i < sizeof row->format; ++i) row->format[i] = (uint8_t)grade_facts[g].format[i];
        uint32_t n = 0;
        for (; grade_facts[g].name[n]; ++n) row->compressor[n + 1u] = (uint8_t)grade_facts[g].name[n];
        row->compressor[0] = (uint8_t)n;
    }
    out->check = rwpr_crc32(out, offsetof(RwprPolicyRecord, check));
}
