#include "movie_trace_policy.h"

#include "thermal_guard.h"

enum {
    REC_H265 = 2u,
    REC_PRORES = 4u,
    REC_UHD = 2u,
    NRAW_FINE = 1u,
    PRORES_HQ = 0u,
};

uint32_t gyro_movie_watermark_limit(uint32_t file_type, uint32_t size,
                                    uint32_t tier)
{
    if (size != REC_UHD) return 0u;
    if (file_type == REC_H265)
        return tier <= NRAW_FINE ? GYRO_WM_NRAW_4K : GYRO_WM_NRAW_6K;
    if (file_type == REC_PRORES) {
        switch (tier) {
        case 0u: return GYRO_WM_PRORES_HQ;
        case 1u: return GYRO_WM_PRORES_422;
        case 2u: return GYRO_WM_PRORES_LT;
        case 3u: return GYRO_WM_PRORES_PROXY;
        default: return 0u;
        }
    }
    return 0u;
}

uint32_t gyro_movie_thermal_profile(uint32_t file_type, uint32_t tier)
{
    if (file_type == REC_PRORES)
        return tier == PRORES_HQ ? FX_Z63_THERMAL_PROFILE_PRORES_HQ
                                 : FX_Z63_THERMAL_PROFILE_PRORES_422;
    return FX_Z63_THERMAL_PROFILE_NRAW;
}
