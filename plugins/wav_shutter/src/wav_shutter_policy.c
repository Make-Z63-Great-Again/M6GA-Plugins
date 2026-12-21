#include "wav_shutter_policy.h"

#if defined(FX_FREESTANDING)
#include "fenestra_memory.h"
#else
#include <string.h>
#endif

static void clear_view(WavShutterPolicy *state)
{
    state->selected = 0u;
    memset(&state->view, 0, sizeof(state->view));
}

void wav_shutter_policy_init(WavShutterPolicy *state)
{
    if (!state)
        return;
    memset(state, 0, sizeof(*state));
    state->last_result = WAV_SHUTTER_OK;
}

int wav_shutter_policy_allowed(uint32_t master_on, uint32_t feature_on)
{
    return master_on != 0u && feature_on != 0u;
}

uint32_t wav_shutter_policy_selected(const WavShutterPolicy *state, int allowed)
{
    if (!state || !allowed || state->selected > FX_Z63_WAV_SHUTTER_PRESETS)
        return 0u;
    return state->selected;
}

void wav_shutter_policy_clear(WavShutterPolicy *state)
{
    if (!state)
        return;
    clear_view(state);
    state->last_result = WAV_SHUTTER_OK;
}

int wav_shutter_policy_select_buffer(WavShutterPolicy *state, int allowed,
                                     uint32_t preset, const uint8_t *file,
                                     uint32_t file_bytes, uint32_t capacity)
{
    if (!state || !allowed || preset > FX_Z63_WAV_SHUTTER_PRESETS ||
        (preset != 0u && (!file || !file_bytes || file_bytes > capacity)))
        return 0;
    if (preset == 0u) {
        clear_view(state);
        state->last_result = WAV_SHUTTER_OK;
        return 1;
    }
    wav_shutter_view view;
    const wav_shutter_result result =
        wav_shutter_parse(file, (size_t)file_bytes, &view);
    state->last_result = result;
    if (result != WAV_SHUTTER_OK) {
        clear_view(state);
        return 0;
    }
    state->view = view;
    state->selected = preset;
    return 1;
}
