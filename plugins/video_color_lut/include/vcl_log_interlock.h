#ifndef VCL_LOG_INTERLOCK_H
#define VCL_LOG_INTERLOCK_H

#include <stdint.h>

/* White-listed DSID tone keys served by z63.tone. */
#define VCL_LOG_FILE_TYPE_KEY UINT32_C(0x06000f06)
#define VCL_LOG_TONE_KEY_H265 UINT32_C(0x06000f3e)
#define VCL_LOG_TONE_KEY_PRORES UINT32_C(0x06000f3d)
#define VCL_LOG_FILE_H265_10 UINT32_C(3)
#define VCL_LOG_FILE_PRORES UINT32_C(4)
#define VCL_LOG_TONE_SDR UINT32_C(0)
#define VCL_LOG_TONE_HLG UINT32_C(1)
#define VCL_LOG_TONE_NLOG UINT32_C(2)

uint32_t vcl_log_tone_key(uint32_t file_type);

/* Returns 1 when the file type has a tone key and the tone is N-Log. */
int vcl_log_tone_gate(uint32_t file_type, uint32_t tone);

/* Tone a file type needs for a Log type; UINT32_MAX when unsupported.
 * Both custom Logs ride tone 2 (the stock N-Log carrier); tone 3 is not a
 * valid carrier and falls to the AUTO/SDR template on C2.01. */
uint32_t vcl_log_expected_tone(uint32_t file_type, uint32_t log_type);

/* Matrix:
 *   SDR / HLG / other codecs : custom Log off, custom View Assist off, icon off.
 *   tone 2 + N-Log           : stock N-Log View Assist (no custom table).
 *   tone 2 + S-Log3/Log3G10  : custom curves; View Assist tables only when VA is On.
 * The curve producer selects S-Log3/Log3G10 by log_type; no tone 3 key exists.
 */
int vcl_log_custom_allowed(uint32_t file_type, uint32_t tone, uint32_t log_type);

/* Log display selection: returns the active Log type (1/2) for labels/icons,
 * or 0 when the interlock hides custom Log. */
uint32_t vcl_log_selected_type(uint32_t phase_ready, int log_type_ok,
                               uint32_t log_type, uint32_t file_type,
                               int tone_ok, uint32_t tone);

/* 0x7015/0x7016 S-Log3 fill/outline, 0x7017/0x7018 Log3G10 fill/outline. */
uint32_t vcl_log_fill_id(uint32_t selected_type);

/* Replace the stock "N-Log" label in the Log row with the selected Log name. */
const char *vcl_log_label_override(const char *stock_label, uint32_t slot,
                                   uint32_t group, uint32_t selected_type);

#endif
