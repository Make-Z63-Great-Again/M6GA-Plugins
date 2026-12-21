#include "vcl_log_interlock.h"

#include "vcl_log_curves.h"

static int text_is(const char *text, const char *expected)
{
    while (*text && *expected) {
        if (*text++ != *expected++)
            return 0;
    }
    return *text == *expected;
}

uint32_t vcl_log_tone_key(uint32_t file_type)
{
    if (file_type == VCL_LOG_FILE_H265_10)
        return VCL_LOG_TONE_KEY_H265;
    if (file_type == VCL_LOG_FILE_PRORES)
        return VCL_LOG_TONE_KEY_PRORES;
    return 0u;
}

int vcl_log_tone_gate(uint32_t file_type, uint32_t tone)
{
    return vcl_log_tone_key(file_type) != 0u && tone == VCL_LOG_TONE_NLOG;
}

uint32_t vcl_log_expected_tone(uint32_t file_type, uint32_t log_type)
{
    /* N-Log is the stock path on H.265 and ProRes. Custom Logs ride tone 2
     * only where the curve hooks are proven: H.265 10-bit. Refuse custom
     * Logs on ProRes and every other format rather than record SDR. */
    if (file_type == VCL_LOG_FILE_H265_10 && log_type < VCL_LOG_COUNT)
        return VCL_LOG_TONE_NLOG;
    if (log_type == 0u && vcl_log_tone_key(file_type) != 0u)
        return VCL_LOG_TONE_NLOG;
    return UINT32_MAX;
}

int vcl_log_custom_allowed(uint32_t file_type, uint32_t tone, uint32_t log_type)
{
    return tone == vcl_log_expected_tone(file_type, log_type);
}

uint32_t vcl_log_selected_type(uint32_t phase_ready, int log_type_ok,
                               uint32_t log_type, uint32_t file_type,
                               int tone_ok, uint32_t tone)
{
    if (!phase_ready || !log_type_ok || log_type == 0u ||
        log_type >= VCL_LOG_COUNT)
        return 0u;
    if (vcl_log_tone_key(file_type) == 0u || !tone_ok ||
        !vcl_log_custom_allowed(file_type, tone, log_type))
        return 0u;
    return log_type;
}

uint32_t vcl_log_fill_id(uint32_t selected_type)
{
    return selected_type ? 0x7013u + 2u * selected_type : 0u;
}

const char *vcl_log_label_override(const char *stock_label, uint32_t slot,
                                   uint32_t group, uint32_t selected_type)
{
    if (group != 70u || (slot != 2u && slot != 3u) || !stock_label ||
        !text_is(stock_label, "N-Log"))
        return stock_label;
    if (selected_type == VCL_LOG_SLOG3)
        return "S-Log3";
    if (selected_type == VCL_LOG_LOG3G10)
        return "Log3G10";
    return stock_label;
}
