#ifndef M6GA_WAV_SHUTTER_POLICY_H
#define M6GA_WAV_SHUTTER_POLICY_H

#include <stdint.h>
#include "wav_shutter_core.h"

#define FX_Z63_WAV_SHUTTER_FEATURE_ID "wav_shutter"
#define FX_Z63_WAV_SHUTTER_PRESETS 4u

typedef struct {
    uint32_t selected;
    wav_shutter_view view;
    wav_shutter_result last_result;
} WavShutterPolicy;

void wav_shutter_policy_init(WavShutterPolicy *state);
int wav_shutter_policy_allowed(uint32_t master_on, uint32_t feature_on);
uint32_t wav_shutter_policy_selected(const WavShutterPolicy *state, int allowed);
void wav_shutter_policy_clear(WavShutterPolicy *state);
int wav_shutter_policy_select_buffer(WavShutterPolicy *state, int allowed,
                                     uint32_t preset, const uint8_t *file,
                                     uint32_t file_bytes, uint32_t capacity);

#endif
