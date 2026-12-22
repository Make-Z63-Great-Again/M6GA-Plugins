#ifndef M6GA_WAV_SHUTTER_SOUND_LAYOUT_H
#define M6GA_WAV_SHUTTER_SOUND_LAYOUT_H

#include <stdint.h>

#define M6GA_WAV_PRESETS 4u
#define M6GA_WAV_OPTIONS 5u

typedef struct {
    uint32_t sound_id, stock_count, stock_row_index, expected_stock_row_id;
    uint32_t row_id, row_text_id, row_word2, row_word4_and_mask;
    uint32_t row_word4_or_value, row_word5, page_id, title_text_id;
    uint32_t menu_donor_row_index, back_event, stay_event, back_history_event;
    uint32_t option_count;
    uint32_t option_row_ids[M6GA_WAV_OPTIONS];
    uint32_t option_text_ids[M6GA_WAV_OPTIONS];
    uint32_t select_events[4], terminal_event;
} WavShutterLayout;

void wav_shutter_layout_default(WavShutterLayout *out);
int wav_shutter_layout_stock_ok(uint32_t stock_count, uint32_t row2_id,
                                uintptr_t row2_events);
const char *wav_shutter_preset_path(uint32_t preset);

#endif
