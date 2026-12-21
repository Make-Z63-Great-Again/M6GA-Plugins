#include "wav_shutter_core.h"

#if defined(FX_FREESTANDING)
#include "fenestra_memory.h"
#else
#include <string.h>
#endif

static uint16_t read_le16(const uint8_t *p)
{
    return (uint16_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8));
}

static uint32_t read_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int id_is(const uint8_t *p, const char *id)
{
    return memcmp(p, id, 4u) == 0;
}

static wav_shutter_result parse_fmt(const uint8_t *p, uint32_t bytes,
                                    wav_shutter_view *view)
{
    uint16_t channels;
    uint32_t rate;
    uint16_t align;

    if (bytes != 16u && bytes != 18u)
        return WAV_SHUTTER_BAD_FORMAT;
    if (read_le16(p) != 1u || read_le16(p + 14u) != 16u)
        return WAV_SHUTTER_UNSUPPORTED;
    if (bytes == 18u && read_le16(p + 16u) != 0u)
        return WAV_SHUTTER_BAD_FORMAT;

    channels = read_le16(p + 2u);
    rate = read_le32(p + 4u);
    if (channels != 1u && channels != 2u)
        return WAV_SHUTTER_UNSUPPORTED;
    if (rate < WAV_SHUTTER_MIN_HZ || rate > WAV_SHUTTER_MAX_HZ)
        return WAV_SHUTTER_LIMIT;

    align = (uint16_t)(channels * 2u);
    if (read_le16(p + 12u) != align ||
        (uint64_t)read_le32(p + 8u) != (uint64_t)rate * align)
        return WAV_SHUTTER_BAD_FORMAT;

    view->channels = channels;
    view->sample_rate_hz = rate;
    view->bytes_per_frame = align;
    return WAV_SHUTTER_OK;
}

wav_shutter_result wav_shutter_parse(const uint8_t *file, size_t file_bytes,
                                    wav_shutter_view *out)
{
    wav_shutter_view candidate = {0};
    uint32_t riff_size;
    size_t offset;
    int has_fmt = 0;
    int has_data = 0;

    if (out == NULL)
        return WAV_SHUTTER_INVALID_ARGUMENT;
    *out = candidate;
    if (file == NULL)
        return WAV_SHUTTER_INVALID_ARGUMENT;
    if (file_bytes > WAV_SHUTTER_MAX_FILE_BYTES)
        return WAV_SHUTTER_LIMIT;
    if (file_bytes < 12u)
        return WAV_SHUTTER_TRUNCATED;
    if (!id_is(file, "RIFF") || !id_is(file + 8u, "WAVE"))
        return WAV_SHUTTER_BAD_FORMAT;

    riff_size = read_le32(file + 4u);
    if (riff_size < 4u)
        return WAV_SHUTTER_BAD_FORMAT;
    /* Subtract before comparison; never compute an untrusted size + 8. */
    if ((uintmax_t)riff_size > (uintmax_t)(file_bytes - 8u))
        return WAV_SHUTTER_TRUNCATED;
    if ((uintmax_t)riff_size != (uintmax_t)(file_bytes - 8u))
        return WAV_SHUTTER_BAD_FORMAT;

    offset = 12u;
    while (offset < file_bytes) {
        const uint8_t *id;
        const uint8_t *payload;
        uint32_t chunk_size;

        if (file_bytes - offset < 8u)
            return WAV_SHUTTER_TRUNCATED;
        id = file + offset;
        chunk_size = read_le32(id + 4u);
        offset += 8u;
        if ((uintmax_t)chunk_size > (uintmax_t)(file_bytes - offset))
            return WAV_SHUTTER_TRUNCATED;
        payload = file + offset;
        offset += (size_t)chunk_size;

        if ((chunk_size & 1u) != 0u) {
            if (offset == file_bytes)
                return WAV_SHUTTER_TRUNCATED;
            if (file[offset] != 0u)
                return WAV_SHUTTER_BAD_FORMAT;
            ++offset;
        }

        if (id_is(id, "fmt ")) {
            wav_shutter_result result;
            if (has_fmt != 0)
                return WAV_SHUTTER_BAD_FORMAT;
            result = parse_fmt(payload, chunk_size, &candidate);
            if (result != WAV_SHUTTER_OK)
                return result;
            has_fmt = 1;
        } else if (id_is(id, "data")) {
            uint32_t frames;
            uint64_t frame_ms;

            if (has_fmt == 0 || has_data != 0)
                return WAV_SHUTTER_BAD_FORMAT;
            if (chunk_size > WAV_SHUTTER_MAX_PCM_BYTES)
                return WAV_SHUTTER_LIMIT;
            if (chunk_size % candidate.bytes_per_frame != 0u)
                return WAV_SHUTTER_BAD_FORMAT;

            frames = chunk_size / candidate.bytes_per_frame;
            frame_ms = (uint64_t)frames * UINT64_C(1000);
            if (frame_ms > (uint64_t)candidate.sample_rate_hz *
                           WAV_SHUTTER_MAX_DURATION_MS)
                return WAV_SHUTTER_LIMIT;

            has_data = 1;
            candidate.pcm = payload;
            candidate.pcm_bytes = (size_t)chunk_size;
            candidate.frame_count = frames;
            candidate.duration_ms_floor =
                (uint32_t)(frame_ms / candidate.sample_rate_hz);
        }
    }
    if (has_fmt == 0 || has_data == 0)
        return WAV_SHUTTER_BAD_FORMAT;
    if (candidate.pcm_bytes == 0u)
        return WAV_SHUTTER_EMPTY;
    *out = candidate;
    return WAV_SHUTTER_OK;
}
