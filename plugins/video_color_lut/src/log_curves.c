#include "vcl_log_curves.h"

#include <stddef.h>

/* 229-point RED Log3G10 Q15 LUT evaluated from the published RED Log3G10 formula
 * on the EXPEED 7 229-node linear input grid (L = node * 0.18 / 400.0, 0..29.49). */
const uint16_t vcl_log3g10_curve[229] = {
    0x0BB8u, 0x0C0Eu, 0x0C62u, 0x0CB4u, 0x0D04u, 0x0D52u, 0x0D9Eu, 0x0DE8u, 0x0E31u, 0x0EBDu, 0x0F44u, 0x0FC5u,
    0x1041u, 0x112Bu, 0x1206u, 0x12D2u, 0x1392u, 0x14F3u, 0x1631u, 0x1752u, 0x185Au, 0x194Fu, 0x1A32u, 0x1B06u,
    0x1BCDu, 0x1C88u, 0x1D39u, 0x1DE0u, 0x1E80u, 0x1FA8u, 0x20B7u, 0x21B1u, 0x2299u, 0x2371u, 0x243Bu, 0x24F9u,
    0x25ADu, 0x26F8u, 0x2824u, 0x2937u, 0x2A33u, 0x2B1Eu, 0x2BF8u, 0x2CC4u, 0x2D84u, 0x2E39u, 0x2EE4u, 0x2F87u,
    0x3021u, 0x30B5u, 0x3142u, 0x31C9u, 0x324Au, 0x32C7u, 0x333Fu, 0x33B2u, 0x3422u, 0x348Du, 0x34F5u, 0x355Au,
    0x35BCu, 0x3677u, 0x3728u, 0x37CFu, 0x386Eu, 0x3906u, 0x3996u, 0x3A21u, 0x3AA5u, 0x3B25u, 0x3B9Fu, 0x3C15u,
    0x3C87u, 0x3CF5u, 0x3D5Fu, 0x3DC6u, 0x3E29u, 0x3EE7u, 0x3F9Bu, 0x4045u, 0x40E6u, 0x4180u, 0x4212u, 0x429Eu,
    0x4325u, 0x43A5u, 0x4421u, 0x4498u, 0x450Bu, 0x457Au, 0x45E5u, 0x464Du, 0x46B1u, 0x4771u, 0x4826u, 0x48D1u,
    0x4974u, 0x4A0Fu, 0x4AA2u, 0x4B2Fu, 0x4BB6u, 0x4C38u, 0x4CB4u, 0x4D2Cu, 0x4D9Fu, 0x4E0Fu, 0x4E7Bu, 0x4EE3u,
    0x4F48u, 0x4FA9u, 0x5008u, 0x5064u, 0x50BEu, 0x5115u, 0x516Au, 0x51BDu, 0x520Du, 0x525Cu, 0x52A8u, 0x52F3u,
    0x533Cu, 0x5384u, 0x53CAu, 0x540Eu, 0x5451u, 0x5493u, 0x54D3u, 0x5512u, 0x5550u, 0x558Cu, 0x55C8u, 0x5602u,
    0x563Cu, 0x5674u, 0x56ABu, 0x56E2u, 0x5717u, 0x574Cu, 0x5780u, 0x57B3u, 0x57E5u, 0x5816u, 0x5847u, 0x5877u,
    0x58A6u, 0x58D5u, 0x5902u, 0x5930u, 0x595Cu, 0x5988u, 0x59B3u, 0x59DEu, 0x5A08u, 0x5A32u, 0x5A5Bu, 0x5A84u,
    0x5AACu, 0x5AD3u, 0x5AFAu, 0x5B21u, 0x5B47u, 0x5B6Du, 0x5B92u, 0x5BB7u, 0x5BDBu, 0x5BFFu, 0x5C23u, 0x5C46u,
    0x5C69u, 0x5C8Cu, 0x5CAEu, 0x5CCFu, 0x5CF1u, 0x5D12u, 0x5D32u, 0x5D53u, 0x5D73u, 0x5D93u, 0x5DB2u, 0x5DD1u,
    0x5DF0u, 0x5E0Eu, 0x5E2Du, 0x5E4Au, 0x5E68u, 0x5E85u, 0x5EA3u, 0x5EBFu, 0x5EDCu, 0x5EF8u, 0x5F14u, 0x5F30u,
    0x5F4Cu, 0x5F67u, 0x5F82u, 0x5F9Du, 0x5FB8u, 0x5FD2u, 0x5FEDu, 0x6007u, 0x6021u, 0x603Au, 0x6054u, 0x606Du,
    0x6086u, 0x60E8u, 0x6147u, 0x61A3u, 0x61FDu, 0x6255u, 0x62AAu, 0x62FDu, 0x634Du, 0x639Cu, 0x63E9u, 0x6434u,
    0x647Du, 0x64C5u, 0x650Bu, 0x6550u, 0x6593u, 0x6615u, 0x6692u, 0x670Au, 0x677Eu, 0x67EEu, 0x685Au, 0x68C3u,
    0x6928u
};

/* 229-point Sony S-Log3 Q15 LUT evaluated from the published Sony S-Log3 OETF
 * on the EXPEED 7 229-node linear input grid (L = node * 0.18 / 400.0, 0..29.49). */
const uint16_t vcl_slog3_curve[229] = {
    0x0BE3u, 0x0C45u, 0x0CA6u, 0x0D08u, 0x0D6Au, 0x0DCBu, 0x0E2Du, 0x0E8Eu, 0x0EF0u, 0x0FB3u, 0x1077u, 0x113Au,
    0x11FDu, 0x1384u, 0x150Au, 0x164Cu, 0x1763u, 0x1958u, 0x1B10u, 0x1C98u, 0x1DFAu, 0x1F3Du, 0x2065u, 0x2178u,
    0x2276u, 0x2365u, 0x2444u, 0x2517u, 0x25DEu, 0x274Eu, 0x289Cu, 0x29CEu, 0x2AE9u, 0x2BEFu, 0x2CE3u, 0x2DC8u,
    0x2EA0u, 0x302Cu, 0x3191u, 0x32D6u, 0x3401u, 0x3514u, 0x3615u, 0x3704u, 0x37E5u, 0x38B9u, 0x3981u, 0x3A3Eu,
    0x3AF2u, 0x3B9Eu, 0x3C42u, 0x3CDFu, 0x3D75u, 0x3E06u, 0x3E90u, 0x3F16u, 0x3F97u, 0x4014u, 0x408Cu, 0x4101u,
    0x4172u, 0x424Au, 0x4316u, 0x43D7u, 0x448Eu, 0x453Du, 0x45E3u, 0x4683u, 0x471Bu, 0x47AEu, 0x483Au, 0x48C2u,
    0x4945u, 0x49C3u, 0x4A3Du, 0x4AB2u, 0x4B25u, 0x4BFFu, 0x4CCDu, 0x4D90u, 0x4E49u, 0x4EF9u, 0x4FA0u, 0x5041u,
    0x50DBu, 0x516Eu, 0x51FCu, 0x5284u, 0x5308u, 0x5387u, 0x5401u, 0x5478u, 0x54EBu, 0x55C6u, 0x5695u, 0x5759u,
    0x5812u, 0x58C3u, 0x596Cu, 0x5A0Du, 0x5AA7u, 0x5B3Bu, 0x5BC9u, 0x5C52u, 0x5CD6u, 0x5D55u, 0x5DD0u, 0x5E47u,
    0x5EBAu, 0x5F2Au, 0x5F96u, 0x5FFFu, 0x6066u, 0x60C9u, 0x612Au, 0x6188u, 0x61E4u, 0x623Eu, 0x6295u, 0x62EBu,
    0x633Eu, 0x6390u, 0x63DFu, 0x642Du, 0x647Au, 0x64C5u, 0x650Eu, 0x6556u, 0x659Du, 0x65E2u, 0x6626u, 0x6668u,
    0x66AAu, 0x66EAu, 0x6729u, 0x6767u, 0x67A4u, 0x67E0u, 0x681Bu, 0x6856u, 0x688Fu, 0x68C7u, 0x68FFu, 0x6935u,
    0x696Bu, 0x69A0u, 0x69D4u, 0x6A08u, 0x6A3Bu, 0x6A6Du, 0x6A9Eu, 0x6ACFu, 0x6AFFu, 0x6B2Fu, 0x6B5Eu, 0x6B8Cu,
    0x6BBAu, 0x6BE7u, 0x6C13u, 0x6C3Fu, 0x6C6Bu, 0x6C96u, 0x6CC0u, 0x6CEAu, 0x6D14u, 0x6D3Du, 0x6D66u, 0x6D8Eu,
    0x6DB5u, 0x6DDDu, 0x6E04u, 0x6E2Au, 0x6E50u, 0x6E76u, 0x6E9Bu, 0x6EC0u, 0x6EE5u, 0x6F09u, 0x6F2Cu, 0x6F50u,
    0x6F73u, 0x6F96u, 0x6FB8u, 0x6FDAu, 0x6FFCu, 0x701Eu, 0x703Fu, 0x7060u, 0x7080u, 0x70A1u, 0x70C1u, 0x70E1u,
    0x7100u, 0x711Fu, 0x713Eu, 0x715Du, 0x717Bu, 0x7199u, 0x71B7u, 0x71D5u, 0x71F2u, 0x7210u, 0x722Du, 0x7249u,
    0x7266u, 0x72D6u, 0x7342u, 0x73ACu, 0x7412u, 0x7476u, 0x74D7u, 0x7535u, 0x7591u, 0x75EBu, 0x7642u, 0x7698u,
    0x76ECu, 0x773Du, 0x778Du, 0x77DBu, 0x7828u, 0x78BCu, 0x794Bu, 0x79D4u, 0x7A58u, 0x7AD8u, 0x7B53u, 0x7BCBu,
    0x7C3Eu
};

const uint16_t *vcl_log_curve_default(uint32_t log_type)
{
    /* Rows are chosen by log_type while tone 2 remains the N-Log carrier.
     * Tone curves stay channel-neutral here; gamut multiplication is not
     * part of this fix. */
    if (log_type == VCL_LOG_SLOG3)
        return vcl_slog3_curve;
    if (log_type == VCL_LOG_LOG3G10)
        return vcl_log3g10_curve;
    return NULL;
}

int vcl_log_curve_select(uint32_t log_type, const uint16_t *curve_override,
                         const char *name_override, vcl_log_curve_choice *out)
{
    if (!out)
        return 0;
    out->curve = NULL;
    out->name = "N-Log";
    out->custom = 0;
    if (log_type == VCL_LOG_NLOG)
        return 1;
    if (log_type != VCL_LOG_SLOG3 && log_type != VCL_LOG_LOG3G10)
        return 0;
    out->curve = curve_override ? curve_override
                                : vcl_log_curve_default(log_type);
    out->name = (name_override && name_override[0])
        ? name_override
        : (log_type == VCL_LOG_SLOG3 ? "S-LOG3" : "RWGLOG3G10");
    out->custom = 1;
    return 1;
}

int vcl_log_curve_name16(uint32_t log_type, const char *name_override,
                         uint8_t out[16])
{
    if (!out || (log_type != VCL_LOG_SLOG3 && log_type != VCL_LOG_LOG3G10))
        return 0;
    const char *name = (name_override && name_override[0])
        ? name_override
        : (log_type == VCL_LOG_SLOG3 ? "S-LOG3" : "RWGLOG3G10");
    uint32_t i = 0u;
    for (; i < 11u && name[i]; i++)
        out[i] = (uint8_t)name[i];
    for (; i < 16u; i++)
        out[i] = 0u;
    return 1;
}

/* --- 33-point View Assist display curve derivation (pure math) --- */

static int32_t exp2_q16(int32_t z)
{
    int32_t whole = z / 65536;
    if (z < 0 && (z % 65536) != 0)
        whole--;
    uint32_t frac = (uint32_t)(z - whole * 65536);
    uint32_t u = (frac * 45426u) >> 16;
    int64_t term = INT64_C(65536);
    int64_t sum = term;
    for (uint32_t n = 1u; n <= 6u; n++) {
        term = (term * (int64_t)u) / (INT64_C(65536) * (int64_t)n);
        sum += term;
    }
    if (whole >= 0) {
        if (whole > 4)
            whole = 4;
        return (int32_t)(sum << (uint32_t)whole);
    }
    uint32_t shift = (uint32_t)(-whole);
    if (shift > 30u)
        return 0;
    return (int32_t)((sum + (INT64_C(1) << (shift - 1u))) >> shift);
}

static int32_t log2_q16(uint32_t y)
{
    if (y == 0u)
        return INT32_MIN;
    uint32_t bits = 0u;
    for (uint32_t v = y; v; v >>= 1)
        bits++;
    int32_t exp = (int32_t)bits - 17;
    uint32_t mant = exp < 0 ? y << (uint32_t)(-exp) : y >> (uint32_t)exp;
    uint32_t frac = 0u;
    for (uint32_t i = 0u; i < 16u; i++) {
        uint64_t sq = (uint64_t)mant * mant;
        mant = (uint32_t)(sq >> 16);
        frac <<= 1;
        if (mant >= 131072u) {
            mant >>= 1;
            frac |= 1u;
        }
    }
    return exp * 65536 + (int32_t)frac;
}

static int32_t rec709_q16(int32_t y)
{
    if (y <= 0)
        return 0;
    if (y >= 65536)
        return 65536;
    if (y < 1179) {
        int32_t v = (y * 45) / 10;
        return v > 65536 ? 65536 : v;
    }
    int32_t lg = log2_q16((uint32_t)y);
    int32_t pow45 = exp2_q16((lg * 45) / 100);
    int32_t v = (1099 * pow45) / 1000 - (99 * 65536) / 1000;
    if (v < 0)
        return 0;
    return v > 65536 ? 65536 : v;
}

static int32_t floor_div(int64_t num, int64_t den)
{
    if (num >= 0)
        return (int32_t)(num / den);
    return (int32_t)(-((-num + den - 1) / den));
}

static uint16_t display_q14(int32_t q16)
{
    uint64_t q = ((uint64_t)(uint32_t)q16 * 8192u + 32768u) >> 16;
    return (uint16_t)(q > 8192u ? 8192u : q);
}

static void nlog_decode_curve33(uint16_t out[33])
{
    static const int64_t k650_cube = INT64_C(274625000);
    for (uint32_t i = 0u; i < 33u; i++) {
        uint32_t u = (i * 65535u + 16u) / 32u;
        uint32_t x = (u * 1023u + 32767u) / 65535u;
        int32_t y;
        if (x < 452u) {
            int64_t cube = (int64_t)x * (int64_t)x * (int64_t)x;
            y = (int32_t)((cube * INT64_C(65536)) / k650_cube) - 492;
            if (y < 0)
                y = 0;
        } else {
            int32_t z = floor_div((int64_t)((int32_t)x - 619) * INT64_C(94548),
                                  INT64_C(150));
            y = exp2_q16(z);
        }
        if (y > 65536)
            y = 65536;
        out[i] = display_q14(rec709_q16(y));
    }
}

static void encoded_decode_curve33(const uint16_t *table, uint16_t out[33])
{
    uint32_t scale = table[228] ? table[228] : 1u;
    for (uint32_t i = 0u; i < 33u; i++) {
        uint32_t u = (i * 65535u + 16u) / 32u;
        uint32_t enc = (uint32_t)(((uint64_t)u * scale + 32767u) / 65535u);
        uint32_t j = 0u;
        while (j < 228u && table[j] < enc)
            j++;
        uint32_t lin;
        if (j == 0u) {
            lin = 0u;
        } else if (j >= 228u && enc >= table[228]) {
            lin = 65536u;
        } else {
            uint32_t lo = table[j - 1u];
            uint32_t hi = table[j];
            uint32_t frac = hi > lo ?
                (uint32_t)(((uint64_t)(enc - lo) * 65536u) / (hi - lo)) : 0u;
            uint64_t pos = (uint64_t)(j - 1u) * 65536u + frac;
            lin = (uint32_t)((pos + 114u) / 228u);
            if (lin > 65536u)
                lin = 65536u;
        }
        out[i] = display_q14(rec709_q16((int32_t)lin));
    }
}

int vcl_log_decode_curve33(uint32_t log_type, uint16_t out[33])
{
    if (!out || log_type >= VCL_LOG_COUNT)
        return 0;
    if (log_type == VCL_LOG_NLOG)
        nlog_decode_curve33(out);
    else if (log_type == VCL_LOG_SLOG3)
        encoded_decode_curve33(vcl_slog3_curve, out);
    else
        encoded_decode_curve33(vcl_log3g10_curve, out);
    return 1;
}
