#ifndef VCL_LOG_CURVES_H
#define VCL_LOG_CURVES_H

#include <stdint.h>

enum {
    VCL_LOG_NLOG = 0u,
    VCL_LOG_SLOG3 = 1u,
    VCL_LOG_LOG3G10 = 2u,
    VCL_LOG_COUNT = 3u,
};

extern const uint16_t vcl_log3g10_curve[229];
extern const uint16_t vcl_slog3_curve[229];
extern const uint16_t vcl_nlog_curve[229];

typedef struct {
    const uint16_t *curve; /* 229-point Q15 curve, NULL for stock N-Log */
    const char *name;      /* template name for the curve (if custom) */
    int custom;            /* 1 when the plugin installs a curve via z63.log_curve */
} vcl_log_curve_choice;

const uint16_t *vcl_log_curve_default(uint32_t log_type);

/* Log curve a LUT is applied on; unlike the default it also covers N-Log. */
const uint16_t *vcl_log_curve_base(uint32_t log_type);

/* Resolve the curve/name a caller would ask z63.log_curve to install for a
 * log type. N-Log is stock and never installs a curve. Returns 1 on success. */
int vcl_log_curve_select(uint32_t log_type, const uint16_t *curve_override,
                         const char *name_override, vcl_log_curve_choice *out);

/* Build the 16-byte NUL-padded template name block (truncates at 11 chars). */
int vcl_log_curve_name16(uint32_t log_type, const char *name_override,
                         uint8_t out[16]);

/* Build the 33-point Q14 display curve used by View Assist from a 229-point
 * log curve (or the stock N-Log formula). Returns 1 on success. */
int vcl_log_decode_curve33(uint32_t log_type, uint16_t out[33]);

#endif
