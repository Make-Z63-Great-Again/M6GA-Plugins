#include "raw_pc_policy.h"

int raw_pc_release_in_hsfc(uint32_t release)
{
    return (release - RAW_PC_C30) < 4u;
}

int raw_pc_he_release(uint32_t release, uint32_t compression)
{
    return raw_pc_release_in_hsfc(release) &&
           (compression == RAW_PC_COMP_HE_STAR ||
            compression == RAW_PC_COMP_HE);
}

int raw_pc_selection(uint32_t release, uint32_t quality,
                     uint32_t compression, uint32_t *frame_mode)
{
    uint32_t mode;
    if (!frame_mode || !raw_pc_he_release(release, compression))
        return 0;
    if (quality == RAW_PC_TYPE_RAWJPEG)
        mode = RAW_PC_FRAME_MODE_RAWJPEG;
    else if (quality == RAW_PC_TYPE_RAW)
        mode = RAW_PC_FRAME_MODE_RAW;
    else
        return 0;
    *frame_mode = mode;
    return 1;
}

int raw_pc_combo_enabled(uint32_t release,
                         const raw_pc_quality_shadow_t *shadow,
                         int control_on)
{
    return shadow && control_on &&
           (shadow->type == RAW_PC_TYPE_RAWJPEG || shadow->type == RAW_PC_TYPE_RAW) &&
           raw_pc_he_release(release, shadow->compression) &&
           shadow->jpeg_tier <= RAW_PC_JPEG_TIER_MAX &&
           shadow->star <= RAW_PC_STAR_MAX;
}

uint32_t raw_pc_stock_hsfc(uint32_t hdr_mode, uint32_t raw_lossless,
                           uint32_t release)
{
    return (hdr_mode == 1u && raw_lossless == 0u &&
            raw_pc_release_in_hsfc(release)) ? 1u : 0u;
}

uint32_t raw_pc_hsfc(uint32_t stock_hsfc, int control_on,
                     uint32_t release, uint32_t compression)
{
    if (control_on && raw_pc_he_release(release, compression))
        return 0u;
    return stock_hsfc;
}

uint32_t raw_pc_combo(uint32_t hsfc, uint32_t candidate)
{
    return hsfc ? RAW_PC_COMBO_JPEG : candidate;
}

int raw_pc_exit_restore_needed(uint32_t release, uint32_t effective)
{
    return !raw_pc_release_in_hsfc(release) &&
           effective != RAW_PC_COMBO_JPEG;
}

uint32_t raw_pc_display_quality(uint32_t release, uint32_t type,
                                uint32_t compression, uint32_t jpeg_tier,
                                int control_on)
{
    if (!control_on || !raw_pc_he_release(release, compression) ||
        jpeg_tier > RAW_PC_JPEG_TIER_MAX)
        return RAW_PC_DISPLAY_NONE;
    if (type == RAW_PC_TYPE_RAW)
        return RAW_PC_EFF_RAW;
    if (type == RAW_PC_TYPE_JPEG)
        return RAW_PC_EFF_JPEG_BASE + jpeg_tier;
    if (type == RAW_PC_TYPE_RAWJPEG)
        return jpeg_tier;
    return RAW_PC_DISPLAY_NONE;
}

uint32_t raw_pc_quality_read(uint32_t key, uint32_t stock_value,
                             uint32_t display)
{
    if (key != RAW_PC_KEY_EFF_QUALITY)
        return stock_value;
    return display == RAW_PC_DISPLAY_NONE ? stock_value : display;
}

int32_t raw_pc_quality_batch(int32_t stock_result, const uint32_t *keys,
                             int32_t *values, uint32_t count,
                             uint32_t display)
{
    uint32_t limit;
    if (stock_result != 0 || !keys || !values ||
        display == RAW_PC_DISPLAY_NONE)
        return stock_result;
    limit = count < RAW_PC_BATCH_SCAN ? count : RAW_PC_BATCH_SCAN;
    for (uint32_t i = 0u; i < limit; ++i) {
        if (keys[i] != RAW_PC_KEY_EFF_QUALITY)
            continue;
        values[i] = (int32_t)display;
        break;
    }
    return stock_result;
}

int raw_pc_has_raw(const raw_pc_id_list_t *ids)
{
    int found = 0;
    if (!ids || !ids->groups || ids->groups > RAW_PC_ID_GROUPS_MAX)
        return 0;
    for (uint32_t i = 0u; i < ids->groups; ++i) {
        uint32_t count = ids->counts[i];
        if (count > RAW_PC_IDS_PER_GROUP_MAX)
            return 0;
        for (uint32_t k = 0u; k < count; ++k) {
            if ((ids->ids[i][k] & 0x0fu) == RAW_PC_RAW_ID_NIBBLE)
                found = 1;
        }
    }
    return found;
}

int raw_pc_frame_meta_ok(uint32_t kind, uint32_t mode, uint32_t write)
{
    return kind == RAW_PC_FRAME_KIND && mode == RAW_PC_FRAME_MODE_JPEG &&
           write == 0u;
}

int raw_pc_sequence_ok(uint32_t request_sequence, uint32_t meta_sequence)
{
    return request_sequence != 0u && request_sequence == meta_sequence;
}

int raw_pc_marked_ok(uint32_t kind, uint32_t mode, uint32_t write,
                     int has_raw)
{
    return raw_pc_frame_meta_ok(kind, mode, write) && has_raw;
}

uint32_t raw_pc_strip_check(const raw_pc_strip_t *strip, uint32_t *reason)
{
    uint32_t width;
    uint32_t height;
    uint32_t bytes;
    uint64_t bound;

    if (!strip) {
        if (reason)
            *reason = RAW_PC_REFUSE_STRIP_ADDRESS;
        return 0u;
    }
    if (strip->format0 != RAW_PC_STRIP_FORMAT0 ||
        strip->format1 != RAW_PC_STRIP_FORMAT1) {
        if (reason)
            *reason = RAW_PC_REFUSE_STRIP_FORMAT;
        return 0u;
    }
    width = strip->dims & UINT32_C(0xffff);
    height = strip->dims >> 16;
    if (!width || !height || width > RAW_PC_MAX_WIDTH ||
        height > RAW_PC_MAX_HEIGHT) {
        if (reason)
            *reason = RAW_PC_REFUSE_STRIP_DIMS;
        return 0u;
    }
    bytes = strip->bytes;
    bound = (uint64_t)width * height * 3u / 8u;
    if (!bytes || bytes > RAW_PC_HE_MAX_BYTES || (uint64_t)bytes > bound) {
        if (reason)
            *reason = RAW_PC_REFUSE_STRIP_LENGTH;
        return 0u;
    }
    if (!strip->payload ||
        (strip->payload & (uint64_t)(RAW_PC_PAYLOAD_ALIGN - 1u)) != 0u ||
        !strip->payload_window_ok) {
        if (reason)
            *reason = RAW_PC_REFUSE_STRIP_PAYLOAD;
        return 0u;
    }
    if (reason)
        *reason = RAW_PC_REFUSE_OK;
    return bytes;
}

void raw_pc_admit_plan(const raw_pc_admit_input_t *input,
                       const raw_pc_frame_view_t *view,
                       raw_pc_admit_decision_t *out)
{
    uint32_t mode = RAW_PC_FRAME_MODE_RAWJPEG;

    if (!out)
        return;
    out->admitted = 0;
    out->frame_mode = RAW_PC_FRAME_MODE_RAWJPEG;
    out->refuse_reason = RAW_PC_REFUSE_OK;
    if (!input || !view || !input->control_on)
        return;
    if (!raw_pc_selection(input->release, input->quality, input->compression,
                          &mode))
        return;
    if (!view->links_ok ||
        !raw_pc_frame_meta_ok(view->meta_kind, view->meta_mode,
                              view->meta_write) ||
        !raw_pc_sequence_ok(view->request_sequence, view->meta_sequence)) {
        out->refuse_reason = RAW_PC_REFUSE_FRAME;
        return;
    }
    if (!view->strip_ok || view->strip_reason != RAW_PC_REFUSE_OK) {
        out->refuse_reason = view->strip_reason
            ? view->strip_reason : RAW_PC_REFUSE_STRIP_ADDRESS;
        return;
    }
    out->admitted = 1;
    out->frame_mode = mode;
}

raw_pc_mode_action_t raw_pc_mark_mode_action(int admitted,
                                             uint32_t frame_mode,
                                             uint32_t observed_mode)
{
    if (admitted && observed_mode == RAW_PC_FRAME_MODE_JPEG &&
        (frame_mode == RAW_PC_FRAME_MODE_RAWJPEG ||
         frame_mode == RAW_PC_FRAME_MODE_RAW))
        return RAW_PC_MODE_TEMPORARY_OVERRIDE;
    return RAW_PC_MODE_STOCK;
}

raw_pc_keep_action_t raw_pc_keep_plan(raw_pc_ring_t *ring,
                                      int strip_nonzero, int slot_nonzero,
                                      int frame_marked, int strip_matches,
                                      uintptr_t strip, uint64_t tag,
                                      uintptr_t *slot_value)
{
    raw_pc_ring_result_t pinned;

    if (!ring || !slot_value || !strip_nonzero || !slot_nonzero ||
        !frame_marked || !strip_matches)
        return RAW_PC_KEEP_STOCK_FREE;
    pinned = raw_pc_ring_pin(ring, strip, tag);
    if (pinned != RAW_PC_RING_OK && pinned != RAW_PC_RING_DUPLICATE)
        return RAW_PC_KEEP_STOCK_FREE;
    raw_pc_ring_note_kept(ring);
    *slot_value = strip;
    return RAW_PC_KEEP_PINNED;
}

int raw_pc_restore_needed(uintptr_t slot_value, int frame_marked,
                          uintptr_t frame_strip)
{
    return slot_value != 0u && frame_marked && frame_strip == 0u;
}

int raw_pc_fill_ready(int entry_wmode_ok, int entry_desc_ok, int y_ok,
                      int frame_y_ok, int frame_marked, int desc_empty,
                      const raw_pc_strip_t *strip,
                      const raw_pc_ring_t *ring, uintptr_t strip_id)
{
    if (!entry_wmode_ok || !entry_desc_ok || !y_ok || !frame_y_ok ||
        !frame_marked || !desc_empty)
        return 0;
    if (!strip || !strip_id || raw_pc_strip_check(strip, 0) == 0u)
        return 0;
    return ring && raw_pc_ring_holds(ring, strip_id);
}

int raw_pc_fill_descriptor(const raw_pc_strip_t *strip,
                           raw_pc_raw_desc_t *out)
{
    if (!strip || !out || raw_pc_strip_check(strip, 0) == 0u)
        return 0;
    out->format = (uint64_t)strip->format1 << 32 | strip->format0;
    out->dims = (uint64_t)strip->dims;
    out->payload = strip->payload;
    out->bytes = strip->bytes;
    return 1;
}

int raw_pc_previews_enabled(int full_ok, int fhd_ok, int vga_ok)
{
    return full_ok && fhd_ok && vga_ok;
}

int raw_pc_preview_ready(int dest_empty, uint32_t source_type, uint32_t dims,
                         uint32_t length, uint32_t capacity, uint64_t address,
                         int source_window_ok)
{
    uint32_t width = dims & UINT32_C(0xffff);
    uint32_t height = dims >> 16;
    if (!dest_empty || source_type != RAW_PC_PREVIEW_TYPE ||
        !width || !height || !length || length > capacity)
        return 0;
    if (!address ||
        (address & (uint64_t)(RAW_PC_PAYLOAD_ALIGN - 1u)) != 0u ||
        !source_window_ok)
        return 0;
    return 1;
}

int raw_pc_fill_complete(raw_pc_ring_t *ring, uintptr_t strip_id)
{
    if (!ring || !strip_id || !raw_pc_ring_holds(ring, strip_id))
        return 0;
    raw_pc_ring_note_published(ring);
    (void)raw_pc_ring_unpin(ring, strip_id);
    return 1;
}
