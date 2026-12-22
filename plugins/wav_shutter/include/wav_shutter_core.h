#ifndef WAV_SHUTTER_CORE_H
#define WAV_SHUTTER_CORE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Deliberately narrow limits for a single camera shutter sound. */
#define WAV_SHUTTER_MIN_HZ UINT32_C(8000)
#define WAV_SHUTTER_MAX_HZ UINT32_C(48000)
/* The plugin keeps the whole file in its own memory. */
#define WAV_SHUTTER_MAX_PCM_BYTES UINT32_C(262144)
#define WAV_SHUTTER_MAX_FILE_BYTES UINT32_C(262144)
#define WAV_SHUTTER_MAX_DURATION_MS UINT32_C(3000)

typedef enum {
    WAV_SHUTTER_OK = 0,
    WAV_SHUTTER_INVALID_ARGUMENT,
    WAV_SHUTTER_TRUNCATED,
    WAV_SHUTTER_BAD_FORMAT,
    WAV_SHUTTER_UNSUPPORTED,
    WAV_SHUTTER_LIMIT,
    WAV_SHUTTER_EMPTY
} wav_shutter_result;

typedef struct {
    const uint8_t *pcm; /* Borrowed signed little-endian PCM, interleaved. */
    size_t pcm_bytes;
    uint32_t sample_rate_hz;
    uint32_t frame_count;
    uint32_t duration_ms_floor;
    uint16_t channels;
    uint16_t bytes_per_frame;
} wav_shutter_view;

/*
 * Supply the entire readable file as a byte buffer, with out separate from it.
 * The buffer must remain alive and unchanged for the life of a successful view.
 * Output is cleared on every failure when out is nonnull. No allocation, copy,
 * playback, alignment requirement, file I/O, or device-specific code.
 *
 * Accepted subset: exact-length RIFF/WAVE (not RF64/RIFX), one fmt before one
 * data, PCM tag 1, 16 bits, mono/stereo. fmt must be 16 bytes or 18 bytes with
 * cbSize=0. Unknown chunks are skipped; odd chunks require a zero pad byte.
 * Zero-length data reports EMPTY. Bounds are inclusive; duration is checked
 * exactly against the cap, not against the rounded-down output field.
 */
wav_shutter_result wav_shutter_parse(
    const uint8_t *file, size_t file_bytes, wav_shutter_view *out);

#ifdef __cplusplus
}
#endif

#endif
