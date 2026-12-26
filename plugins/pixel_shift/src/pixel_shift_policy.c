#include "pixel_shift_policy.h"

#ifdef FX_FREESTANDING
#include "fenestra_memory.h"
#else
#include <string.h>
#endif

static size_t text_len(const char *text)
{
    size_t length = 0u;
    while (text && length < PXS_PATH_BYTES && text[length])
        ++length;
    return length;
}

static char lower_ascii(char ch)
{
    return ch >= 'A' && ch <= 'Z' ? (char)(ch + ('a' - 'A')) : ch;
}

static int name_compare(const char *left, const char *right)
{
    while (*left && *left == *right) {
        ++left;
        ++right;
    }
    unsigned char a = (unsigned char)*left;
    unsigned char b = (unsigned char)*right;
    return a < b ? -1 : a > b ? 1 : 0;
}

static void put_u16(uint8_t *out, uint32_t value)
{
    out[0] = (uint8_t)(value & 0xffu);
    out[1] = (uint8_t)((value >> 8) & 0xffu);
}

static void put_u32(uint8_t *out, uint32_t value)
{
    out[0] = (uint8_t)(value & 0xffu);
    out[1] = (uint8_t)((value >> 8) & 0xffu);
    out[2] = (uint8_t)((value >> 16) & 0xffu);
    out[3] = (uint8_t)((value >> 24) & 0xffu);
}

static void put_u64(uint8_t *out, uint64_t value)
{
    for (uint32_t i = 0u; i < 8u; ++i)
        out[i] = (uint8_t)((value >> (8u * i)) & 0xffu);
}

static uint32_t crc32(const uint8_t *bytes, uint32_t length)
{
    uint32_t crc = UINT32_MAX;
    for (uint32_t i = 0u; i < length; ++i) {
        crc ^= bytes[i];
        for (uint32_t bit = 0u; bit < 8u; ++bit) {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1u));
            crc = (crc >> 1) ^ (UINT32_C(0xedb88320) & mask);
        }
    }
    return ~crc;
}

int pxs_allowed(int master_on, int gate_allowed)
{
    return master_on && gate_allowed ? 1 : 0;
}

int pxs_editable(int master_on, int gate_allowed, int busy)
{
    return pxs_allowed(master_on, gate_allowed) && !busy ? 1 : 0;
}

int pxs_supported_group(uint32_t group_size)
{
    return group_size == 4u || group_size == 8u ||
           group_size == 16u || group_size == 32u;
}

uint32_t pxs_effective_group(uint32_t stored_size)
{
    return pxs_supported_group(stored_size) ? stored_size : PXS_GROUP_DEFAULT;
}

uint32_t pxs_next_group(uint32_t stored_size)
{
    uint32_t current = pxs_effective_group(stored_size);
    if (current == 4u) return 8u;
    if (current == 8u) return 16u;
    if (current == 16u) return 32u;
    return 4u;
}

uint32_t pxs_preferred_group(uint32_t firmware_preference)
{
    return firmware_preference <= 3u
               ? PXS_GROUP_DEFAULT << firmware_preference
               : 0u;
}

uint32_t pxs_selected_count(uint32_t mask)
{
    uint32_t count = 0u;
    while (mask) {
        count += mask & 1u;
        mask >>= 1;
    }
    return count;
}

int pxs_cycle_group(uint32_t stored_size, int editable,
                    uint32_t *next_size, uint32_t *next_mask)
{
    if (!editable || !next_size || !next_mask)
        return 0;
    *next_size = pxs_next_group(stored_size);
    *next_mask = 0u;
    return 1;
}

int pxs_toggle_frame(uint32_t mask, uint32_t index, uint32_t frame_count,
                     int editable, uint32_t *next_mask)
{
    if (!editable || !next_mask || index >= PXS_MAX_FRAMES ||
        index >= frame_count)
        return 0;
    *next_mask = mask ^ (UINT32_C(1) << index);
    return 1;
}

int pxs_clear_frames(int editable, uint32_t *next_mask)
{
    if (!editable || !next_mask)
        return 0;
    *next_mask = 0u;
    return 1;
}

int pxs_group_valid(int allowed, uint32_t stored_size, uint32_t mask,
                    uint32_t frame_count, uint32_t *selected_count)
{
    if (selected_count)
        *selected_count = 0u;
    if (!allowed)
        return 0;
    uint32_t size = pxs_effective_group(stored_size);
    uint32_t selected = pxs_selected_count(mask);
    if (selected_count)
        *selected_count = selected;
    return selected == size && frame_count <= PXS_MAX_FRAMES &&
           (frame_count == PXS_MAX_FRAMES || (mask >> frame_count) == 0u);
}

int pxs_merge_request_valid(int allowed, uint32_t stored_size, uint32_t mask,
                            uint32_t frame_count, uint32_t job_frame_count,
                            uint32_t *selected_count)
{
    uint32_t selected = 0u;
    if (selected_count)
        *selected_count = 0u;
    if (!pxs_group_valid(allowed, stored_size, mask, frame_count, &selected))
        return 0;
    if (selected_count)
        *selected_count = selected;
    return job_frame_count == selected;
}

pxs_run_result pxs_run_preflight(int allowed, uint32_t stored_size,
                                 uint32_t mask, uint32_t frame_count, int busy,
                                 int runner_present,
                                 uint32_t *selected_count)
{
    uint32_t selected = 0u;
    if (selected_count)
        *selected_count = 0u;
    if (!pxs_group_valid(allowed, stored_size, mask, frame_count, &selected) ||
        busy)
        return PXS_RUN_STATE;
    if (selected_count)
        *selected_count = selected;
    return runner_present ? PXS_RUN_OK : PXS_RUN_CAPABILITY;
}

uint32_t pxs_merge_state(int result_ok, int result_cancelled)
{
    if (result_ok) return PXS_MERGE_DONE;
    return result_cancelled ? PXS_MERGE_CANCELLED : PXS_MERGE_FAILED;
}

uint32_t pxs_run_state(int result_ok)
{
    return result_ok ? PXS_MERGE_DONE : PXS_MERGE_FAILED;
}

uint32_t pxs_on_complete_state(uint32_t status, int busy,
                               uint32_t current_state)
{
    if (busy) return current_state;
    return status == 0u ? PXS_MERGE_IDLE : PXS_MERGE_FAILED;
}

uint32_t pxs_reset_state(int busy, uint32_t current_state)
{
    return busy ? current_state : PXS_MERGE_IDLE;
}

int pxs_progress_total(uint32_t width, uint32_t height, uint32_t *pixels)
{
    if (!width || !height || !pixels)
        return 0;
    uint64_t total = (uint64_t)width * height;
    if (total > UINT32_MAX)
        return 0;
    *pixels = (uint32_t)total;
    return 1;
}

int pxs_frame_path_valid(const char *path)
{
    if (!path)
        return 0;
    size_t length = text_len(path);
    return length > 0u && length < PXS_PATH_BYTES;
}

int pxs_is_nef_name(const char *name)
{
    if (!name)
        return 0;
    size_t length = text_len(name);
    if (length < 5u || length >= PXS_PATH_BYTES)
        return 0;
    const char *tail = name + length - 4u;
    return tail[0] == '.' && lower_ascii(tail[1]) == 'n' &&
           lower_ascii(tail[2]) == 'e' && lower_ascii(tail[3]) == 'f';
}

int pxs_output_path(const char *input, char *out, uint32_t capacity)
{
    static const char suffix[] = PXS_NEFX_SUFFIX;
    if (!input || !out || capacity < 14u)
        return 0;
    size_t length = text_len(input);
    if (length < 5u || length >= PXS_PATH_BYTES || !pxs_is_nef_name(input))
        return 0;
    size_t stem = length - 4u;
    if (stem + sizeof(suffix) > capacity)
        return 0;
    memcpy(out, input, stem);
    memcpy(out + stem, suffix, sizeof(suffix));
    return 1;
}

int pxs_set_frames(pxs_frame *frames, const char *const *paths,
                   const uint64_t *bytes, uint32_t count,
                   uint32_t *frame_count)
{
    if (!frame_count || count > PXS_MAX_FRAMES ||
        (count && (!frames || !paths || !bytes)))
        return 0;
    for (uint32_t i = 0u; i < count; ++i)
        if (!pxs_frame_path_valid(paths[i]))
            return 0;
    for (uint32_t i = 0u; i < count; ++i) {
        size_t length = text_len(paths[i]);
        memcpy(frames[i].path, paths[i], length + 1u);
        frames[i].bytes = bytes[i];
        frames[i].scan_index = i;
    }
    *frame_count = count;
    return 1;
}

int pxs_sort_frames(pxs_frame *frames, uint32_t count)
{
    if (count > PXS_MAX_FRAMES || (count && !frames))
        return 0;
    for (uint32_t i = 0u; i < count; ++i)
        if (!pxs_frame_path_valid(frames[i].path)) return 0;
    for (uint32_t i = 1u; i < count; ++i) {
        pxs_frame key = frames[i];
        uint32_t j = i;
        while (j > 0u &&
               name_compare(frames[j - 1u].path, key.path) > 0) {
            frames[j] = frames[j - 1u];
            --j;
        }
        frames[j] = key;
    }
    return 1;
}

static int nefx_metadata_valid(const pxs_nefx_metadata *metadata)
{
    if (!metadata || !pxs_supported_group(metadata->frame_count) ||
        metadata->width == 0u || metadata->height == 0u ||
        (metadata->sample_bits != 14u && metadata->sample_bits != 16u) ||
        metadata->ref_x > UINT16_MAX || metadata->ref_y > UINT16_MAX ||
        metadata->cfa > 3u)
        return 0;
    if (metadata->layout == 0u) {
        if (metadata->channels != 1u)
            return 0;
    } else if (metadata->layout == 1u || (metadata->layout == 2u && metadata->frame_count >= 16u)) {
        if (metadata->channels != 3u)
            return 0;
    } else {
        return 0;
    }
    uint64_t pixels = (uint64_t)metadata->width * metadata->height;
    uint64_t bytes_per_pixel = (uint64_t)metadata->channels * 2u;
    if (pixels > UINT64_MAX / bytes_per_pixel)
        return 0;
    return metadata->byte_count == pixels * bytes_per_pixel;
}

int pxs_nefx_header_encode(const pxs_nefx_metadata *metadata,
                           uint8_t out[PXS_NEFX_HEADER_BYTES])
{
    if (!out || !nefx_metadata_valid(metadata))
        return 0;
    uint8_t header[PXS_NEFX_HEADER_BYTES];
    memset(header, 0, sizeof(header));
    memcpy(header, PXS_NEFX_MAGIC, 4u);
    put_u32(header + 4u, PXS_NEFX_VERSION);
    put_u32(header + 8u, PXS_NEFX_HEADER_BYTES);
    put_u32(header + 12u, 0u);
    put_u32(header + 16u, metadata->width);
    put_u32(header + 20u, metadata->height);
    put_u32(header + 24u, metadata->frame_count);
    put_u16(header + 28u, metadata->sample_bits);
    put_u16(header + 30u, metadata->channels);
    put_u16(header + 32u, metadata->ref_x);
    put_u16(header + 34u, metadata->ref_y);
    put_u16(header + 36u, metadata->cfa);
    put_u16(header + 38u, metadata->layout);
    put_u64(header + 40u, metadata->byte_count);
    put_u32(header + 48u, crc32(header, 48u));
    memcpy(out, header, sizeof(header));
    return 1;
}

int pxs_sink_prepare_paths(const char *final_path, uint32_t frame_count,
                           char *final_copy, uint32_t final_capacity,
                           char *temp_path, uint32_t temp_capacity)
{
    static const char suffix[] = PXS_NEFX_TEMP_SUFFIX;
    if (!final_path || !final_copy || !temp_path ||
        !pxs_supported_group(frame_count))
        return 0;
    size_t length = text_len(final_path);
    if (length < sizeof(PXS_NEFX_SUFFIX) || length >= PXS_PATH_BYTES ||
        memcmp(final_path + length + 1u - sizeof(PXS_NEFX_SUFFIX),
               PXS_NEFX_SUFFIX, sizeof(PXS_NEFX_SUFFIX)) != 0 ||
        length >= final_capacity ||
        length + sizeof(suffix) > temp_capacity)
        return 0;
    memcpy(final_copy, final_path, length + 1u);
    memcpy(temp_path, final_path, length);
    memcpy(temp_path + length, suffix, sizeof(suffix));
    return 1;
}

int pxs_sink_can_begin(int has_ops, int has_output, uint32_t state)
{
    return has_ops && has_output && state == 0u ? 1 : 0;
}

int pxs_sink_stage_length(const pxs_sink_state *state, int has_ops,
                          int has_bytes, uint32_t pixels,
                          uint32_t *out_length)
{
    if (!state || !out_length || !has_ops || !has_bytes ||
        state->state != 1u || !state->fd_valid || pixels == 0u ||
        state->channels == 0u || state->channels > 3u)
        return 0;
    uint64_t length64 = (uint64_t)pixels * state->channels * 2u;
    if (length64 > UINT32_MAX || state->written > state->payload_bytes)
        return 0;
    uint32_t length = (uint32_t)length64;
    if ((uint64_t)length > state->payload_bytes - state->written)
        return 0;
    *out_length = length;
    return 1;
}

int pxs_sink_can_commit(const pxs_sink_state *state, int has_ops,
                        int final_exists)
{
    return state && has_ops && state->state == 1u && state->fd_valid &&
                   !final_exists &&
                   state->written == state->payload_bytes
               ? 1
               : 0;
}

int pxs_sink_abort_removes_temp(uint32_t state)
{
    return state == 1u ? 1 : 0;
}
