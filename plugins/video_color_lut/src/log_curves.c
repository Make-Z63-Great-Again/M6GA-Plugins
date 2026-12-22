#include "vcl_log_curves.h"

#include <stddef.h>

/* 229-point RED Log3G10 Q15 LUT evaluated at C2.01's real N-Log linear nodes
 * (inverted from live RAM ROW0 0xA029E93CC: 0x1000..0x7FE0, 0..+6.36 stops). */
const uint16_t vcl_log3g10_curve[229] = {
    0x0BCFu, 0x0C0Bu, 0x0C5Fu, 0x0CB0u, 0x0D01u, 0x0D4Cu, 0x0D96u, 0x0DE1u, 0x0E2Eu, 0x0EB0u, 0x0F34u, 0x0FB8u,
    0x103Du, 0x111Fu, 0x1201u, 0x12C7u, 0x138Du, 0x14EEu, 0x162Bu, 0x174Bu, 0x1854u, 0x1949u, 0x1A2Bu, 0x1B00u,
    0x1BC6u, 0x1C80u, 0x1D32u, 0x1DD9u, 0x1E78u, 0x1FA0u, 0x20AFu, 0x21A8u, 0x2290u, 0x2368u, 0x2432u, 0x24F0u,
    0x25A4u, 0x26EEu, 0x281Au, 0x292Cu, 0x2A29u, 0x2B13u, 0x2BEDu, 0x2CB9u, 0x2D78u, 0x2E2Du, 0x2ED8u, 0x2F7Au,
    0x3015u, 0x30A9u, 0x3135u, 0x31BCu, 0x323Eu, 0x32BBu, 0x3334u, 0x33A7u, 0x3417u, 0x3483u, 0x34EBu, 0x3551u,
    0x35B3u, 0x366Fu, 0x3720u, 0x37C8u, 0x3868u, 0x3900u, 0x3992u, 0x3A1Du, 0x3AA2u, 0x3B23u, 0x3B9Eu, 0x3C15u,
    0x3C87u, 0x3CF6u, 0x3D61u, 0x3DC9u, 0x3E2Du, 0x3EEDu, 0x3FA2u, 0x404Eu, 0x40F1u, 0x418Cu, 0x4221u, 0x42AEu,
    0x4336u, 0x43B9u, 0x4437u, 0x44B0u, 0x4524u, 0x4595u, 0x4602u, 0x466Cu, 0x46D2u, 0x4795u, 0x484Eu, 0x48FDu,
    0x49A3u, 0x4A41u, 0x4AD8u, 0x4B69u, 0x4BF4u, 0x4C79u, 0x4CF9u, 0x4D75u, 0x4DECu, 0x4E5Fu, 0x4ECEu, 0x4F3Au,
    0x4FA3u, 0x5009u, 0x506Bu, 0x50CAu, 0x5128u, 0x5183u, 0x51DCu, 0x5232u, 0x5286u, 0x52D8u, 0x5329u, 0x5378u,
    0x53C4u, 0x540Fu, 0x5459u, 0x54A2u, 0x54E8u, 0x552Du, 0x5572u, 0x55B5u, 0x55F6u, 0x5636u, 0x5675u, 0x56B4u,
    0x56F1u, 0x572Du, 0x5768u, 0x57A2u, 0x57DCu, 0x5814u, 0x584Bu, 0x5882u, 0x58B8u, 0x58EEu, 0x5922u, 0x5956u,
    0x5988u, 0x59BBu, 0x59ECu, 0x5A1Du, 0x5A4Eu, 0x5A7Eu, 0x5AADu, 0x5ADBu, 0x5B09u, 0x5B37u, 0x5B63u, 0x5B8Fu,
    0x5BBCu, 0x5BE7u, 0x5C12u, 0x5C3Cu, 0x5C66u, 0x5C8Fu, 0x5CB9u, 0x5CE1u, 0x5D09u, 0x5D31u, 0x5D58u, 0x5D80u,
    0x5DA6u, 0x5DCCu, 0x5DF2u, 0x5E18u, 0x5E3Du, 0x5E62u, 0x5E86u, 0x5EABu, 0x5ECFu, 0x5EF2u, 0x5F15u, 0x5F38u,
    0x5F5Bu, 0x5F7Du, 0x5F9Fu, 0x5FC1u, 0x5FE2u, 0x6003u, 0x6024u, 0x6045u, 0x6065u, 0x6075u, 0x6075u, 0x6075u,
    0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u,
    0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u,
    0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u,
    0x6075u
};

/* 229-point Sony S-Log3 Q15 LUT evaluated at C2.01's real N-Log linear nodes
 * (inverted from live RAM ROW0 0xA029E93CC: 0x1000..0x7FE0, 0..+6.36 stops). */
const uint16_t vcl_slog3_curve[229] = {
    0x0BFEu, 0x0C41u, 0x0CA3u, 0x0D03u, 0x0D66u, 0x0DC4u, 0x0E24u, 0x0E86u, 0x0EEDu, 0x0FA2u, 0x1061u, 0x1127u,
    0x11F8u, 0x1370u, 0x1505u, 0x163Du, 0x175Cu, 0x1951u, 0x1B09u, 0x1C90u, 0x1DF3u, 0x1F36u, 0x205Du, 0x2170u,
    0x226Du, 0x235Bu, 0x243Bu, 0x250Du, 0x25D4u, 0x2744u, 0x2892u, 0x29C4u, 0x2ADEu, 0x2BE4u, 0x2CD9u, 0x2DBDu,
    0x2E94u, 0x301Fu, 0x3184u, 0x32C9u, 0x33F4u, 0x3508u, 0x3608u, 0x36F7u, 0x37D7u, 0x38AAu, 0x3973u, 0x3A2Fu,
    0x3AE3u, 0x3B8Fu, 0x3C33u, 0x3CD0u, 0x3D66u, 0x3DF8u, 0x3E83u, 0x3F09u, 0x3F8Au, 0x4007u, 0x4080u, 0x40F6u,
    0x4167u, 0x423Fu, 0x430Cu, 0x43CEu, 0x4486u, 0x4536u, 0x45DDu, 0x467Eu, 0x4717u, 0x47AAu, 0x4838u, 0x48C0u,
    0x4944u, 0x49C3u, 0x4A3Eu, 0x4AB5u, 0x4B28u, 0x4C05u, 0x4CD4u, 0x4D99u, 0x4E54u, 0x4F06u, 0x4FB0u, 0x5052u,
    0x50EEu, 0x5184u, 0x5213u, 0x529Eu, 0x5323u, 0x53A4u, 0x5420u, 0x549Au, 0x550Eu, 0x55EEu, 0x56C1u, 0x5789u,
    0x5847u, 0x58FCu, 0x59A8u, 0x5A4Eu, 0x5AECu, 0x5B84u, 0x5C17u, 0x5CA4u, 0x5D2Cu, 0x5DAFu, 0x5E2Fu, 0x5EAAu,
    0x5F21u, 0x5F95u, 0x6006u, 0x6073u, 0x60DDu, 0x6146u, 0x61ABu, 0x620Du, 0x626Du, 0x62CBu, 0x6327u, 0x6381u,
    0x63D8u, 0x642Eu, 0x6482u, 0x64D5u, 0x6525u, 0x6574u, 0x65C2u, 0x660Eu, 0x6659u, 0x66A3u, 0x66EAu, 0x6732u,
    0x6777u, 0x67BCu, 0x67FFu, 0x6842u, 0x6883u, 0x68C4u, 0x6902u, 0x6941u, 0x697Eu, 0x69BCu, 0x69F7u, 0x6A32u,
    0x6A6Cu, 0x6AA5u, 0x6ADEu, 0x6B16u, 0x6B4Du, 0x6B84u, 0x6BB9u, 0x6BEEu, 0x6C23u, 0x6C57u, 0x6C89u, 0x6CBCu,
    0x6CEFu, 0x6D20u, 0x6D51u, 0x6D81u, 0x6DB1u, 0x6DE0u, 0x6E0Fu, 0x6E3Du, 0x6E6Bu, 0x6E99u, 0x6EC5u, 0x6EF2u,
    0x6F1Eu, 0x6F4Au, 0x6F75u, 0x6FA0u, 0x6FCAu, 0x6FF4u, 0x701Du, 0x7047u, 0x7070u, 0x7098u, 0x70C0u, 0x70E8u,
    0x7110u, 0x7137u, 0x715Eu, 0x7184u, 0x71AAu, 0x71D0u, 0x71F6u, 0x721Bu, 0x7240u, 0x7252u, 0x7252u, 0x7252u,
    0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u,
    0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u,
    0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u,
    0x7252u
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
