#include "vcl_log_curves.h"

#include <stddef.h>

/* Exact 229-point RED Log3G10 positive Q15 LUT (curve data only; migrated
 * from the Fenestra log_preload tables; no cave layout or device writes). */
const uint16_t vcl_log3g10_curve[229] = {
    0x0BB8u, 0x0EACu, 0x110Fu, 0x130Fu, 0x14C9u, 0x164Cu, 0x17A6u, 0x18DEu, 0x19FAu, 0x1AFFu, 0x1BF0u, 0x1CD0u,
    0x1DA2u, 0x1E66u, 0x1F1Fu, 0x1FCEu, 0x2074u, 0x2112u, 0x21A8u, 0x2238u, 0x22C1u, 0x2345u, 0x23C3u, 0x243Du,
    0x24B2u, 0x2523u, 0x2590u, 0x25FAu, 0x2660u, 0x26C3u, 0x2723u, 0x2780u, 0x27DBu, 0x2833u, 0x2889u, 0x28DCu,
    0x292Eu, 0x297Du, 0x29CAu, 0x2A16u, 0x2A60u, 0x2AA8u, 0x2AEEu, 0x2B33u, 0x2B77u, 0x2BB9u, 0x2BFAu, 0x2C39u,
    0x2C78u, 0x2CB5u, 0x2CF1u, 0x2D2Cu, 0x2D65u, 0x2D9Eu, 0x2DD6u, 0x2E0Du, 0x2E43u, 0x2E78u, 0x2EACu, 0x2EDFu,
    0x2F11u, 0x2F43u, 0x2F74u, 0x2FA4u, 0x2FD4u, 0x3002u, 0x3031u, 0x305Eu, 0x308Bu, 0x30B7u, 0x30E3u, 0x310Eu,
    0x3138u, 0x3162u, 0x318Bu, 0x31B4u, 0x31DCu, 0x3204u, 0x322Bu, 0x3252u, 0x3278u, 0x329Eu, 0x32C4u, 0x32E9u,
    0x330Du, 0x3332u, 0x3355u, 0x3379u, 0x339Cu, 0x33BEu, 0x33E1u, 0x3402u, 0x3424u, 0x3445u, 0x3466u, 0x3486u,
    0x34A7u, 0x34C6u, 0x34E6u, 0x3505u, 0x3524u, 0x3543u, 0x3561u, 0x357Fu, 0x359Du, 0x35BAu, 0x35D8u, 0x35F4u,
    0x3611u, 0x362Eu, 0x364Au, 0x3666u, 0x3681u, 0x369Du, 0x36B8u, 0x36D3u, 0x36EEu, 0x3708u, 0x3723u, 0x373Du,
    0x3757u, 0x3770u, 0x378Au, 0x37A3u, 0x37BCu, 0x37D5u, 0x37EEu, 0x3806u, 0x381Fu, 0x3837u, 0x384Fu, 0x3867u,
    0x387Eu, 0x3896u, 0x38ADu, 0x38C4u, 0x38DBu, 0x38F2u, 0x3908u, 0x391Fu, 0x3935u, 0x394Bu, 0x3961u, 0x3977u,
    0x398Du, 0x39A2u, 0x39B7u, 0x39CDu, 0x39E2u, 0x39F7u, 0x3A0Cu, 0x3A20u, 0x3A35u, 0x3A49u, 0x3A5Eu, 0x3A72u,
    0x3A86u, 0x3A9Au, 0x3AADu, 0x3AC1u, 0x3AD5u, 0x3AE8u, 0x3AFBu, 0x3B0Fu, 0x3B22u, 0x3B35u, 0x3B48u, 0x3B5Au,
    0x3B6Du, 0x3B80u, 0x3B92u, 0x3BA4u, 0x3BB6u, 0x3BC9u, 0x3BDBu, 0x3BECu, 0x3BFEu, 0x3C10u, 0x3C22u, 0x3C33u,
    0x3C45u, 0x3C56u, 0x3C67u, 0x3C78u, 0x3C89u, 0x3C9Au, 0x3CABu, 0x3CBCu, 0x3CCDu, 0x3CDDu, 0x3CEEu, 0x3CFEu,
    0x3D0Eu, 0x3D1Fu, 0x3D2Fu, 0x3D3Fu, 0x3D4Fu, 0x3D5Fu, 0x3D6Fu, 0x3D7Fu, 0x3D8Eu, 0x3D9Eu, 0x3DADu, 0x3DBDu,
    0x3DCCu, 0x3DDCu, 0x3DEBu, 0x3DFAu, 0x3E09u, 0x3E18u, 0x3E27u, 0x3E36u, 0x3E45u, 0x3E54u, 0x3E62u, 0x3E71u,
    0x3E80u, 0x3E8Eu, 0x3E9Du, 0x3EABu, 0x3EB9u, 0x3EC7u, 0x3ED6u, 0x3EE4u, 0x3EF2u, 0x3F00u, 0x3F0Eu, 0x3F1Cu,
    0x3F29u
};

/* Sony S-Log3 OETF, x=i/228, rounded to the firmware's positive Q15 row. */
const uint16_t vcl_slog3_curve[229] = {
    0x0BE3u,     0x0F9Bu,     0x1352u,     0x16A5u,     0x191Cu,     0x1B35u,     0x1D0Au,     0x1EA8u,     0x201Du,     0x216Eu,     0x22A3u,     0x23C0u,
    0x24C8u,     0x25BEu,     0x26A5u,     0x277Eu,     0x284Au,     0x290Cu,     0x29C4u,     0x2A73u,     0x2B1Au,     0x2BBAu,     0x2C53u,     0x2CE6u,
    0x2D73u,     0x2DFBu,     0x2E7Eu,     0x2EFCu,     0x2F76u,     0x2FEDu,     0x305Fu,     0x30CEu,     0x313Au,     0x31A2u,     0x3208u,     0x326Bu,
    0x32CBu,     0x3329u,     0x3384u,     0x33DEu,     0x3435u,     0x348Au,     0x34DDu,     0x352Eu,     0x357Eu,     0x35CBu,     0x3617u,     0x3662u,
    0x36ABu,     0x36F3u,     0x3739u,     0x377Eu,     0x37C2u,     0x3804u,     0x3845u,     0x3885u,     0x38C4u,     0x3902u,     0x393Fu,     0x397Bu,
    0x39B6u,     0x39F0u,     0x3A29u,     0x3A61u,     0x3A98u,     0x3ACFu,     0x3B04u,     0x3B39u,     0x3B6Du,     0x3BA1u,     0x3BD3u,     0x3C05u,
    0x3C37u,     0x3C67u,     0x3C97u,     0x3CC7u,     0x3CF6u,     0x3D24u,     0x3D51u,     0x3D7Eu,     0x3DABu,     0x3DD7u,     0x3E02u,     0x3E2Du,
    0x3E57u,     0x3E81u,     0x3EABu,     0x3ED4u,     0x3EFCu,     0x3F24u,     0x3F4Cu,     0x3F73u,     0x3F9Au,     0x3FC0u,     0x3FE6u,     0x400Cu,
    0x4031u,     0x4056u,     0x407Au,     0x409Fu,     0x40C2u,     0x40E6u,     0x4109u,     0x412Bu,     0x414Eu,     0x4170u,     0x4192u,     0x41B3u,
    0x41D4u,     0x41F5u,     0x4216u,     0x4236u,     0x4256u,     0x4276u,     0x4295u,     0x42B4u,     0x42D3u,     0x42F2u,     0x4310u,     0x432Eu,
    0x434Cu,     0x436Au,     0x4387u,     0x43A4u,     0x43C1u,     0x43DEu,     0x43FAu,     0x4417u,     0x4433u,     0x444Eu,     0x446Au,     0x4485u,
    0x44A1u,     0x44BCu,     0x44D6u,     0x44F1u,     0x450Bu,     0x4526u,     0x4540u,     0x4559u,     0x4573u,     0x458Du,     0x45A6u,     0x45BFu,
    0x45D8u,     0x45F1u,     0x4609u,     0x4622u,     0x463Au,     0x4652u,     0x466Au,     0x4682u,     0x469Au,     0x46B1u,     0x46C8u,     0x46E0u,
    0x46F7u,     0x470Eu,     0x4724u,     0x473Bu,     0x4752u,     0x4768u,     0x477Eu,     0x4794u,     0x47AAu,     0x47C0u,     0x47D6u,     0x47EBu,
    0x4801u,     0x4816u,     0x482Bu,     0x4840u,     0x4855u,     0x486Au,     0x487Fu,     0x4893u,     0x48A8u,     0x48BCu,     0x48D0u,     0x48E4u,
    0x48F8u,     0x490Cu,     0x4920u,     0x4934u,     0x4947u,     0x495Bu,     0x496Eu,     0x4981u,     0x4995u,     0x49A8u,     0x49BBu,     0x49CDu,
    0x49E0u,     0x49F3u,     0x4A05u,     0x4A18u,     0x4A2Au,     0x4A3Du,     0x4A4Fu,     0x4A61u,     0x4A73u,     0x4A85u,     0x4A97u,     0x4AA9u,
    0x4ABAu,     0x4ACCu,     0x4ADDu,     0x4AEFu,     0x4B00u,     0x4B11u,     0x4B23u,     0x4B34u,     0x4B45u,     0x4B56u,     0x4B66u,     0x4B77u,
    0x4B88u,     0x4B99u,     0x4BA9u,     0x4BBAu,     0x4BCAu,     0x4BDAu,     0x4BEBu,     0x4BFBu,     0x4C0Bu,     0x4C1Bu,     0x4C2Bu,     0x4C3Bu,
    0x4C4Bu,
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
