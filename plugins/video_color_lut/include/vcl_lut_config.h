#ifndef VCL_LUT_CONFIG_H
#define VCL_LUT_CONFIG_H

#include <stdint.h>

#include "vcl_lut3d.h"

#define VCL_CFG_PATH "LUT.CFG"
#define VCL_CFG_NAME_MAX 64u
#define VCL_CFG_BYTES 248u
#define VCL_CFG_V1_BYTES 88u
#define VCL_CFG_V2_BYTES 152u
#define VCL_CFG_LOG_COUNT 3u
#define VCL_CFG_LOG_SHIFT 8u
#define VCL_CFG_LOG_MASK (3u << VCL_CFG_LOG_SHIFT)

/* Decoded FXLUT3 state (legacy FXLUT1/FXLUT2 records are normalised). */
typedef struct {
    uint32_t strength;
    uint32_t route;
    uint32_t flags; /* bits 0..2 per-log kind, bit 3 photo N-Log, bits 8..9 last Log */
    char names[VCL_CFG_LOG_COUNT][VCL_CFG_NAME_MAX];
} vcl_lut_cfg;

/* Strict cube file-name policy: lowercase ASCII, no path separators, and an
 * empty name or a .cube/.cub suffix. */
int vcl_lut_cfg_name_valid(const char *name, uint32_t max_len);
/* One safe subdirectory is allowed under each supported Log directory. */
int vcl_lut_cfg_relative_valid(const char *name, uint32_t max_len);
uint32_t vcl_lut_cfg_crc32(const void *data, uint32_t bytes);
void vcl_lut_cfg_sha256(const void *data, uint32_t bytes, uint8_t digest[32]);

/* Build a canonical FXLUT3 record. Returns 0 on success, -1 on invalid input. */
int vcl_lut_cfg_build(uint8_t out[VCL_CFG_BYTES], const vcl_lut_cfg *cfg);

/* Decode one bounded LUT.CFG image. current_log is used to place an FXLUT1
 * single-name record. Returns 1 on success (legacy=1 for FXLUT1, 2 for
 * FXLUT2, 0 for FXLUT3), -1 on malformed/unsupported content. */
int vcl_lut_cfg_decode(const uint8_t *raw, uint32_t bytes, uint32_t current_log,
                       vcl_lut_cfg *out, int *legacy);

/* Directory scan policy: normalise and filter one UTF-16 directory entry. */
int vcl_lut_cfg_scan_name(const uint16_t *entry, uint32_t max_chars,
                          uint32_t attributes, char out[VCL_LUT3D_FILE_NAME_MAX]);

typedef struct {
    uint32_t count;
    char names[VCL_LUT3D_MAX_FILES][VCL_LUT3D_FILE_NAME_MAX];
    uint8_t src[VCL_LUT3D_MAX_FILES];
    char display[VCL_LUT3D_MAX_FILES][VCL_LUT3D_FILE_NAME_MAX];
} vcl_lut_scan;

int vcl_lut_scan_add_entry(vcl_lut_scan *scan, const char *name, uint32_t src,
                           uint32_t prefix, const uint16_t *leaf);
void vcl_lut_scan_reset(vcl_lut_scan *scan);
int vcl_lut_scan_insert(vcl_lut_scan *scan, const char *name, uint32_t src);

#endif
