#include "sound_layout.h"

#include <stddef.h>
#if defined(FX_FREESTANDING)
#include "fenestra_memory.h"
#else
#include <string.h>
#endif

static const char *const preset_paths[M6GA_WAV_PRESETS] = {
    "SND\\SHUT1.WAV", "SND\\SHUT2.WAV", "SND\\SHUT3.WAV", "SND\\SHUT4.WAV",
};

const char *wav_shutter_preset_path(uint32_t preset)
{
    return preset >= 1u && preset <= M6GA_WAV_PRESETS ?
           preset_paths[preset - 1u] : NULL;
}

int wav_shutter_layout_stock_ok(uint32_t stock_count, uint32_t row2_id,
                                uintptr_t row2_events)
{
    return stock_count == 6u && row2_id == 0x3be1u && row2_events != 0u;
}

void wav_shutter_layout_default(WavShutterLayout *out)
{
    static const uint32_t option_rows[M6GA_WAV_OPTIONS] = {
        0x7f60u, 0x7f61u, 0x7f62u, 0x7f63u, 0x7f64u,
    };
    static const uint32_t option_text[M6GA_WAV_OPTIONS] = {
        3329u, 3330u, 3331u, 3332u, 3333u,
    };
    static const uint32_t select_events[4] = {
        0x2b3u, 0x2b8u, 0x2ccu, 0x2dbu,
    };
    uint32_t i;
    if (!out)
        return;
    memset(out, 0, sizeof(*out));
    out->sound_id = 7u;
    out->stock_count = 6u;
    out->stock_row_index = 2u;
    out->expected_stock_row_id = 0x3be1u;
    out->row_id = 0x7f50u;
    out->row_text_id = 3328u;
    out->row_word2 = 0xffffu;
    out->row_word4_and_mask = 0x221du;
    out->row_word4_or_value = 0x40u;
    out->row_word5 = 0xffffu;
    out->page_id = 0x7008u;
    out->title_text_id = 3327u;
    out->menu_donor_row_index = 1u;
    out->back_event = 0x2abu;
    out->stay_event = 0x712u;
    out->back_history_event = 0x2efu;
    out->option_count = M6GA_WAV_OPTIONS;
    out->terminal_event = 0x3f2u;
    for (i = 0u; i < M6GA_WAV_OPTIONS; ++i) {
        out->option_row_ids[i] = option_rows[i];
        out->option_text_ids[i] = option_text[i];
    }
    for (i = 0u; i < 4u; ++i)
        out->select_events[i] = select_events[i];
}
