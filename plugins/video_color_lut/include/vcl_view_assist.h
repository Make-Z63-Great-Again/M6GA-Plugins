#ifndef VCL_VIEW_ASSIST_H
#define VCL_VIEW_ASSIST_H

#include <stdint.h>

#include "vcl_log_curves.h"
#include "vcl_lut3d.h"

#define VCL_VA_KEY UINT32_C(0x06001862)

enum {
    VCL_VA_OFF = 0u,
    VCL_VA_ON = 1u,
    VCL_VA_COUNT = 2u,
};

#define VCL_ITEM51_ALLOW_LOG_TYPE (1u << 1)
#define VCL_ITEM51_ALLOW_VIEW_ASSIST (1u << 2)
#define VCL_ITEM51_ALLOW_LUT3D (1u << 3)
#define VCL_ITEM51_ALLOW_LOG_ALL \
    (VCL_ITEM51_ALLOW_LOG_TYPE | VCL_ITEM51_ALLOW_VIEW_ASSIST | VCL_ITEM51_ALLOW_LUT3D)

enum {
    VCL_VA_TABLE_MATRIX = 0u,
    VCL_VA_TABLE_CURVE_B = 1u,
    VCL_VA_TABLE_CURVE_A = 2u,
};

enum {
    VCL_VA_SOURCE_NONE = 0u,
    VCL_VA_SOURCE_CUSTOM = 1u,
    VCL_VA_SOURCE_STOCK = 2u,
};

#define VCL_VA_CACHE_BYTE_INVALID 0xFFu

/* Snapshot of the state/services relevant to View Assist selection. The port
 * fills it from item51, z63.tone READ(VCL_VA_KEY) and the z63.file/LUT state. */
typedef struct {
    uint32_t master; /* 1 = on */
    uint32_t allowed_mask;
    int log_type_ok;
    uint32_t log_type;
    uint32_t view_assist_selected;
    uint32_t lut3d_selected;
    uint32_t lut3d_active;
    uint32_t lut3d_route;
    uint32_t lut3d_kind_mask;
    uint32_t lut3d_strength;
    uint32_t native_va; /* value read from VCL_VA_KEY */
    int native_va_ok;
    int photo_context;
    int photo_log_effective;
    uint32_t va_index;   /* stock cache index, 0/1 valid */
    uint32_t va_variant; /* 0..3 valid */
} vcl_va_state;

typedef struct {
    uint32_t source; /* VCL_VA_SOURCE_* */
    uint32_t group;  /* stock: log_type - 1; custom: log_type (0..2) */
    uint32_t variant;
    uint32_t log_type;
} vcl_va_table_selection;

int vcl_va_feature_allowed(uint32_t master, uint32_t allowed_mask, uint32_t feature);

/* Fallback to stock N-Log when the Log feature is unavailable/invalid. */
uint32_t vcl_va_log_type(const vcl_va_state *st);

/* Live-view View Assist path is active (feature, selection, not photo, key On). */
int vcl_va_active(const vcl_va_state *st);

/* Custom LUT tables may be selected for View Assist. */
int vcl_va_custom_lut_allowed(const vcl_va_state *st);

/* Effective strength/kind with the item51 defaults on unavailable values. */
uint32_t vcl_va_effective_strength(const vcl_va_state *st);
uint32_t vcl_va_effective_kind(const vcl_va_state *st, uint32_t log_type);

/* Choose custom vs stock table and its group/variant for matrix, curve B
 * (curve_table) or curve A (curve_a_table). Returns 1 when a table applies. */
int vcl_va_select_table(const vcl_va_state *st, uint32_t role,
                        vcl_va_table_selection *out);

/* Cache byte policy: 0xFF never matches stock IX (0/1), forcing a re-upload. */
uint8_t vcl_va_cache_invalidate_value(void);
int vcl_va_table_cache_valid(uint8_t cache_byte, uint8_t va_index);

#endif

#define VCL_VA_RECORD_BYTES 280u

/* Build the immutable 280-byte View Assist custom record from the active LUT,
 * strength, Log type and kind. Pure policy: no Port table addresses, cave
 * layout or device writes. tone_recorded: the recorded curve already carries the
 * tone of the LUT, so the record only adds its colour and leaves the tone alone.
 * Returns 1 when a record was produced. */
int vcl_va_build_record(const vcl_lut3d_state *lut, uint32_t strength,
                        uint32_t log_type, uint32_t kind, int tone_recorded,
                        uint8_t out[VCL_VA_RECORD_BYTES]);
