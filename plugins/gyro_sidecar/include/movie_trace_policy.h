#ifndef M6GA_GYRO_MOVIE_TRACE_POLICY_H
#define M6GA_GYRO_MOVIE_TRACE_POLICY_H

#include <stdint.h>

enum {
    GYRO_WM_NRAW_4K = 110u * 1024u * 1024u,
    GYRO_WM_NRAW_6K = 210u * 1024u * 1024u,
    GYRO_WM_PRORES_HQ = 125u * 1024u * 1024u,
    GYRO_WM_PRORES_422 = 95u * 1024u * 1024u,
    GYRO_WM_PRORES_LT = 65u * 1024u * 1024u,
    GYRO_WM_PRORES_PROXY = 25u * 1024u * 1024u,
};

uint32_t gyro_movie_watermark_limit(uint32_t file_type, uint32_t size,
                                    uint32_t tier);
uint32_t gyro_movie_thermal_profile(uint32_t file_type, uint32_t tier);

#endif
