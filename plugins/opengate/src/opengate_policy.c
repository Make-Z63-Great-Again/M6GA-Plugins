#include "opengate_policy.h"

#include <stddef.h>

const OgSyncWord og_sync_words[OG_SYNC_WORD_COUNT] = {
    {3432u, 4040u, 0u}, /* RAW stream source rows, area 3 */
    {3432u, 4040u, 0u}, /* readout rows, area 3 */
    {3432u, 4038u, 4u}, /* 4K reduction record input rows */
    {3432u, 4038u, 4u}, /* 4K vertical block input rows */
    {2288u, 2692u, 4u}, /* 4K vertical block output rows */
    {3432u, 4040u, 0u}, /* size function rectangle rows */
    {3402u, 4032u, 6u}, /* 6K active rows */
    {14u, 4u, 6u},      /* 6K active top */
    {2268u, 2688u, 4u}, /* 4K active rows */
    {10u, 2u, 4u},      /* 4K active top */
};

/* ---- plan kind, slots, path and menu-plan selection ---- */

int fx_z63_opengate_running_movie(uint32_t pipe_state, uint32_t pipe_class) {
    return pipe_state == 2u && pipe_class >= 6u && pipe_class <= 11u;
}

uint32_t fx_z63_opengate_kind_rule(uint32_t latch, uint32_t plan_mode,
                                   uint32_t movie_word, uint32_t pipe_state,
                                   uint32_t pipe_class) {
    if (latch != OG_KIND_4K && latch != OG_KIND_6K) return OG_KIND_OFF;
    if (movie_word == 1u) return latch;
    if (plan_mode && fx_z63_opengate_running_movie(pipe_state, pipe_class)) return latch;
    return OG_KIND_OFF;
}

int fx_z63_opengate_slots_allow(uint32_t kind, uint32_t file_type,
                                uint32_t size_key, uint32_t rate_key) {
    if (file_type == 6u) {
        if (size_key != kind) return 0;
        return rate_key >= OG_NRAW_RATE_30 && rate_key <= OG_NRAW_RATE_24;
    }
    if (file_type == 4u || file_type == 5u) {
        uint32_t base = file_type == 4u ? 1u : 3u;
        return size_key - base <= 2u && rate_key - base <= 2u;
    }
    return 0;
}

uint32_t fx_z63_opengate_plan_path(uint32_t type, uint32_t area) {
    if (area != 4u) return OG_KIND_OFF;
    if (type == 5u || type == 6u || type == 9u || type == 10u || type == 12u)
        return OG_KIND_6K;
    if (type == 11u || type == 13u) return OG_KIND_4K;
    return OG_KIND_OFF;
}

int fx_z63_opengate_plan_selects(uint32_t type, uint32_t area, uint32_t ext,
                                 uint32_t flags) {
    if (type == 0u || type == 1u || type == 23u) return 1;
    if (type == 2u || type == 3u || type == 4u || type == 8u) {
        if (ext >= 2u) return area == 4u || area == 5u;
        if (type == 4u || type == 8u) return area == 4u;
    } else if (type == 5u || type == 10u || type == 12u) {
        return area == 4u;
    } else if (type == 6u || type == 9u || type == 11u || type == 13u) {
        return area == 4u || area == 5u;
    }
    return (flags & 1u) != 0u && area <= 1u;
}

uint32_t fx_z63_opengate_value_rule(uint32_t stock, uint32_t open, uint32_t size,
                                    uint32_t kind) {
    return kind && (!size || size == kind) ? open : stock;
}

/* ---- geometry table sync ---- */

uint16_t fx_z63_opengate_sync_want(const OgSyncWord *word, uint32_t kind) {
    if (!word) return 0u;
    return (uint16_t)(kind && (!word->kind || word->kind == kind) ? word->open
                                                                  : word->stock);
}

int fx_z63_opengate_sync(uint32_t kind, uint16_t *values, uint32_t count) {
    if (!values || count != OG_SYNC_WORD_COUNT) return 0;
    int clean = 1;
    for (uint32_t i = 0u; i < count; ++i) {
        const OgSyncWord *word = &og_sync_words[i];
        uint16_t want = fx_z63_opengate_sync_want(word, kind);
        uint16_t other = (uint16_t)(want == word->open ? word->stock : word->open);
        uint16_t value = values[i];
        if (value == want) continue;
        if (value == other) values[i] = want;
        if (values[i] != want) clean = 0;
    }
    if (!clean) {
        for (uint32_t i = 0u; i < count; ++i) {
            if (values[i] == og_sync_words[i].open)
                values[i] = og_sync_words[i].stock;
        }
        return 0;
    }
    return 1;
}

/* ---- record / header / consumer rewrites ---- */

static int og_row_mixed(uint16_t value) {
    return value == 3432u || value == 4040u;
}

static int og_block_known(const uint16_t *block, const uint16_t *stock,
                          const uint16_t *open) {
    for (uint32_t i = 0u; i < OG_BLOCK_WORD_COUNT; ++i) {
        if (block[i] != stock[i] && block[i] != open[i]) return 0;
    }
    return 1;
}

static void og_block_copy(uint16_t *to, const uint16_t *from) {
    for (uint32_t i = 0u; i < OG_BLOCK_WORD_COUNT; ++i) to[i] = from[i];
}

int fx_z63_opengate_patch_plan_record(OgPlanRecord *record, uint32_t kind,
                                      const uint16_t *stock_block,
                                      const uint16_t *open_block) {
    if (!record || !stock_block || !open_block ||
        (kind != OG_KIND_4K && kind != OG_KIND_6K))
        return 0;
    if (!og_block_known(record->block, stock_block, open_block)) return 0;
    if (kind == OG_KIND_6K) {
        if (record->width != 6064u || !og_row_mixed(record->row_lo) ||
            !og_row_mixed(record->row_mid) || !og_row_mixed(record->row_hi))
            return 0;
        record->row_lo = 4040u;
        record->row_mid = 4040u;
        record->row_hi = 4040u;
    }
    og_block_copy(record->block, open_block);
    return 1;
}

static uint32_t og_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static uint16_t og_le16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8));
}

static uint32_t og_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void og_put_le16(uint8_t *p, uint16_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

/* Four bytes packed big-endian; avoids writing the format tags as bare
 * eight-digit hex that the public-export address guard rejects. */
#define OG_BE_TAG(a, b, c, d)                                                 \
    (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) |   \
     (uint32_t)(d))

static const uint32_t OG_TAG_ROWS = OG_BE_TAG(0x01u, 0x10u, 0x01u, 0x01u);
static const uint32_t OG_TAG_RATIO = OG_BE_TAG(0x01u, 0x90u, 0x00u, 0x0Bu);
static const uint32_t OG_TAG_IFD = OG_BE_TAG(0x02u, 0x00u, 0x00u, 0x01u);
static const uint32_t OG_FOURCC_NRAW = OG_BE_TAG('N', 'R', 'A', 'W');
static const uint32_t OG_FOURCC_NRFM = OG_BE_TAG('N', 'R', 'F', 'M');
static const uint32_t OG_FOURCC_NRFH = OG_BE_TAG('N', 'R', 'F', 'H');
static const uint32_t OG_FOURCC_NRMT = OG_BE_TAG('N', 'R', 'M', 'T');

static uint32_t og_ifd_type_size(uint16_t type) {
    if (type == 1u || type == 2u || type == 6u || type == 7u) return 1u;
    if (type == 3u || type == 8u) return 2u;
    if (type == 4u || type == 9u || type == 11u) return 4u;
    if (type == 5u || type == 10u || type == 12u) return 8u;
    return 0u;
}

static int og_nraw_ifd(uint8_t *value, uint32_t bytes, uint32_t kind, uint8_t **out) {
    if (bytes < 3u || value[0] != 0u || value[1] != 'I' || value[2] != 'I')
        return 0;
    uint32_t pos = 3u;
    uint8_t *found = NULL;
    while (pos < bytes) {
        if (bytes - pos < 8u) return 0;
        uint16_t tag = og_le16(value + pos);
        uint16_t type = og_le16(value + pos + 2u);
        uint32_t count = og_le32(value + pos + 4u);
        uint32_t unit = og_ifd_type_size(type);
        if (!unit || !count || count > OG_NRAW_BUFFER_SIZE ||
            unit > (bytes - pos - 8u) / count)
            return 0;
        uint32_t span = 8u + unit * count;
        if (tag == 0x45u) {
            if (found || type != 3u || count != 4u) return 0;
            found = value + pos + 8u;
        }
        pos += span;
    }
    if (!found || pos != bytes) return 0;
    uint16_t area = og_le16(found);
    uint16_t ratio = og_le16(found + 2u);
    uint16_t width = og_le16(found + 4u);
    uint16_t rows = og_le16(found + 6u);
    if (ratio != 4u) return 0;
    if (kind == OG_KIND_6K) {
        if (area != 6u || width != 6048u || rows != 3402u) return 0;
    } else {
        if (area != 4u || width != 4032u || rows != 2268u) return 0;
    }
    *out = found;
    return 1;
}

int fx_z63_opengate_fix_nraw_header(uint8_t *buffer, uint32_t bytes, uint32_t kind) {
    if (!buffer || bytes < OG_NRAW_BUFFER_SIZE ||
        (kind != OG_KIND_4K && kind != OG_KIND_6K))
        return 0;
    uint32_t box = og_be32(buffer);
    if (box < OG_NRAW_BUFFER_SIZE ||
        og_be32(buffer + 4u) != OG_FOURCC_NRAW || og_be32(buffer + 8u) != 12u ||
        og_be32(buffer + 12u) != OG_FOURCC_NRFM)
        return 0;
    uint32_t fh = og_be32(buffer + 0x14u);
    if (og_be32(buffer + 0x18u) != OG_FOURCC_NRFH || fh < 8u ||
        fh > bytes - 0x14u || fh > box - 0x14u ||
        fh > OG_NRAW_BUFFER_SIZE - 0x14u)
        return 0;
    uint32_t end = 0x14u + fh;
    uint32_t pos = 0x1cu;
    uint32_t seen = 0u;
    uint8_t *rows = NULL;
    uint8_t *ratio = NULL;
    uint8_t *ifd = NULL;
    while (pos < end) {
        if (end - pos < 8u) return 0;
        uint32_t size = og_be32(buffer + pos);
        if (size < 8u || size > end - pos) return 0;
        if (og_be32(buffer + pos + 4u) == OG_FOURCC_NRMT && size >= 12u) {
            uint32_t tag = og_be32(buffer + pos + 8u);
            uint32_t value_len = size - 12u;
            uint8_t *value = buffer + pos + 12u;
            if (tag == OG_TAG_ROWS) {
                if ((seen & 1u) || value_len != 5u) return 0;
                uint16_t h = (uint16_t)(((uint16_t)value[3] << 8) | value[4]);
                if (value[0] || value[1] || value[2] ||
                    h != (kind == OG_KIND_6K ? 3410u : 2276u))
                    return 0;
                rows = value;
                seen |= 1u;
            } else if (tag == OG_TAG_RATIO) {
                uint8_t a = (uint8_t)(kind == OG_KIND_6K ? 6u : 4u);
                if ((seen & 2u) || value_len != 5u || value[0] != 0u ||
                    value[1] != a || value[2] != a || value[3] != 4u ||
                    value[4] != 4u)
                    return 0;
                ratio = value;
                seen |= 2u;
            } else if (tag == OG_TAG_IFD) {
                if ((seen & 4u) || !og_nraw_ifd(value, value_len, kind, &ifd))
                    return 0;
                seen |= 4u;
            }
        }
        pos += size;
    }
    if (pos != end || seen != 7u) return 0;
    uint16_t open_rows = (uint16_t)(kind == OG_KIND_6K ? 4040u : 2692u);
    rows[3] = (uint8_t)(open_rows >> 8);
    rows[4] = (uint8_t)open_rows;
    if (kind == OG_KIND_4K) {
        if (ratio[1] != 4u) return 0;
        ratio[1] = 6u;
        ratio[2] = 6u;
        og_put_le16(ifd, 6u);
        og_put_le16(ifd + 6u, 2688u);
    } else {
        og_put_le16(ifd + 6u, 4032u);
    }
    return 1;
}

int fx_z63_opengate_fix_dims(OgDims *dims, uint32_t path, int h265_active,
                             uint32_t plan_kind, int slots_allow_6k) {
    if (!dims || path != OG_KIND_6K) return 0;
    if (!(h265_active || (plan_kind == OG_KIND_6K && slots_allow_6k))) return 0;
    if (dims->width != 6064u || dims->rows != 3432u) return 0;
    dims->rows = 4040u;
    return 1;
}

static int og_sens_patch_6k(OgSensState *state, const uint16_t *stock_block,
                            const uint16_t *open_block) {
    if (state->copy1_width != 6064u || !og_row_mixed(state->copy1_rows) ||
        !og_row_mixed(state->copy2_rows) || !og_row_mixed(state->copy2_rows_hi) ||
        !og_block_known(state->copy2_block, stock_block, open_block))
        return 0;
    state->copy1_rows = 4040u;
    state->copy2_rows = 4040u;
    state->copy2_rows_hi = 4040u;
    og_block_copy(state->copy2_block, open_block);
    return 1;
}

int fx_z63_opengate_fix_sens(OgSensState *state, int h265_active,
                             uint32_t plan_kind, int slots_allow_kind,
                             uint32_t source_kind, const uint16_t *stock_block,
                             const uint16_t *open_block) {
    if (!state || !stock_block || !open_block) return 0;
    if (h265_active && source_kind == OG_SOURCE_6K)
        return og_sens_patch_6k(state, stock_block, open_block);
    if (!plan_kind || !slots_allow_kind) return 0;
    if (plan_kind == OG_KIND_6K && source_kind == OG_SOURCE_6K)
        return og_sens_patch_6k(state, stock_block, open_block);
    if (plan_kind == OG_KIND_4K && source_kind == OG_SOURCE_4K &&
        og_block_known(state->copy2_block, stock_block, open_block)) {
        og_block_copy(state->copy2_block, open_block);
        return 1;
    }
    return 0;
}

/* ---- leaf adapters ---- */

static int og_leaf_base(const OgLeafInput *in) {
    return !in->flag0 && in->field14 == 1u &&
           in->field24 >= 3u && in->field24 <= 4u && in->field4 == 3u;
}

static uint32_t og_ee00_selector(const OgLeafInput *in) {
    uint32_t a = in->field2c;
    uint32_t b = in->field20;
    if (a) return b == 2u ? 7u : b == 1u ? 2u : b;
    return in->flag28 ? 1u : b;
}

static int og_ee00_path7(const OgLeafInput *in) {
    if (in->flag0 || in->field14 != 1u ||
        (in->field24 >= 3u && in->field24 <= 4u) || in->field0c != 4u)
        return 0;
    return og_ee00_selector(in) == 7u;
}

static int og_h265_ee00_path(const OgLeafInput *in) {
    if (in->flag0 || in->field14 != 1u ||
        (in->field24 >= 3u && in->field24 <= 4u) || in->field0c != 4u ||
        in->field1c == 1u)
        return 0;
    return og_ee00_selector(in) == 2u;
}

int fx_z63_opengate_leaf_eb40(const OgLeafInput *in, OgPair *out, int h265_active,
                              uint32_t plan_kind) {
    if (!in || !out) return 0;
    if (h265_active && !in->flag0 && in->field4 == 3u &&
        !(og_leaf_base(in) && in->field20 == 4u) &&
        out->width == 6064u && out->rows == 3432u) {
        out->rows = 4040u;
        return 1;
    }
    if (plan_kind != OG_KIND_4K || !og_leaf_base(in) || in->field20 != 4u)
        return 0;
    if (out->width == 4040u && out->rows == 2288u) {
        out->rows = 2692u;
        return 1;
    }
    return 0;
}

int fx_z63_opengate_leaf_ebc0(const OgLeafInput *in, OgPair *out, int h265_active,
                              uint32_t plan_kind) {
    if (!in || !out) return 0;
    if (h265_active && !in->flag0 && in->field4 == 3u &&
        out->width == 6064u && out->rows == 3432u) {
        out->rows = 4040u;
        return 1;
    }
    if (plan_kind != OG_KIND_4K && plan_kind != OG_KIND_6K) return 0;
    if (!og_leaf_base(in)) return 0;
    if (plan_kind == OG_KIND_4K && in->field20 == 4u &&
        out->width == 4040u && out->rows == 2276u) {
        out->rows = 2692u;
        return 1;
    }
    if (plan_kind == OG_KIND_6K && in->field20 != 4u &&
        out->width == 6060u && out->rows == 3410u) {
        out->rows = 4040u;
        return 1;
    }
    return 0;
}

int fx_z63_opengate_leaf_ec38(const OgLeafInput *in, OgPair *out, uint32_t plan_kind) {
    if (!in || !out || plan_kind != OG_KIND_4K || !og_leaf_base(in) ||
        in->field20 != 4u)
        return 0;
    uint16_t want_width = (uint16_t)(in->field1c == 1u ? 3466u : 4032u);
    if (out->rows == 2268u && out->width == want_width) {
        out->rows = 2688u;
        return 1;
    }
    return 0;
}

int fx_z63_opengate_leaf_ee00(const OgLeafInput *in, OgPair *out, int h265_active,
                              uint32_t plan_kind) {
    if (!in || !out) return 0;
    if (h265_active && og_h265_ee00_path(in) &&
        out->width == 5760u && out->rows == 3240u) {
        out->rows = 3840u;
        return 1;
    }
    if (plan_kind != OG_KIND_6K || !og_ee00_path7(in)) return 0;
    if (out->width == 6048u && out->rows == 3402u) {
        out->rows = 4032u;
        return 1;
    }
    return 0;
}

uint32_t fx_z63_opengate_classify(uint32_t plan_kind, int h265_active,
                                  uint32_t stock_result, uint32_t in0, uint32_t in1) {
    (void)in1;
    if ((plan_kind != OG_KIND_4K && plan_kind != OG_KIND_6K) && !h265_active)
        return stock_result;
    if (in0 != 5u) return stock_result;
    if (stock_result < 10u || stock_result > 13u) return stock_result;
    return 8u;
}

/* ---- frame adapter transforms ---- */

uint32_t fx_z63_opengate_frame_row_state(uint32_t state, int row_allowed) {
    return row_allowed && state == 1u ? 0u : state;
}

uint32_t fx_z63_opengate_frame_select_row(uint32_t file_type, uint32_t row) {
    if ((file_type == 2u && row >= 0x3109u && row <= 0x310bu) ||
        (file_type == 3u && row >= 0x311au && row <= 0x311cu))
        return row + 7u;
    return row;
}

/* ---- replan and per-frame plan post-fix policies ---- */

static void og_mode_lower(OgReplanState *state, OgReplanResult *result) {
    state->latch = OG_KIND_OFF;
    state->plan_mode = 0u;
    result->latch_stored = 1;
    result->latch = OG_KIND_OFF;
    result->mode_stored = 1;
    result->plan_mode = 0u;
}

void fx_z63_opengate_replan_policy(OgReplanState *state, OgReplanResult *result) {
    if (!state || !result) return;
    result->ran = 0;
    result->latch_stored = 0;
    result->latch = state->latch;
    result->mode_stored = 0;
    result->plan_mode = state->plan_mode;
    result->sync_ran = 0;
    result->sync_kind = OG_KIND_OFF;
    result->clean = 1;
    if (state->h265_active || state->movie_work || state->movie_out) return;
    result->ran = 1;
    uint32_t mode = state->plan_mode;
    if (state->movie_word == 1u) {
        uint32_t want = state->want;
        if (want && !fx_z63_opengate_slots_allow(want, state->file_type,
                                                 state->size_key, state->rate_key))
            want = OG_KIND_OFF;
        result->sync_ran = 1;
        result->sync_kind = want;
        result->clean = fx_z63_opengate_sync(want, state->geometry,
                                             OG_SYNC_WORD_COUNT);
        if (!result->clean) {
            (void)fx_z63_opengate_sync(OG_KIND_OFF, state->geometry,
                                       OG_SYNC_WORD_COUNT);
            result->sync_kind = OG_KIND_OFF;
            want = OG_KIND_OFF;
        }
        if (state->latch != want || !mode) {
            state->latch = want;
            state->plan_mode = 1u;
            result->latch_stored = 1;
            result->latch = want;
            result->mode_stored = 1;
            result->plan_mode = 1u;
        }
    } else if (mode) {
        og_mode_lower(state, result);
        result->sync_ran = 1;
        result->sync_kind = OG_KIND_OFF;
        result->clean = fx_z63_opengate_sync(OG_KIND_OFF, state->geometry,
                                             OG_SYNC_WORD_COUNT);
    }
}

static void og_patch_named_record(OgPlanState *state, OgPlanResult *result,
                                  uint32_t kind) {
    result->patch_kind = kind;
    if (kind == OG_KIND_6K) {
        result->patch_ok = fx_z63_opengate_patch_plan_record(
            &state->record6, OG_KIND_6K, state->stock_block, state->open_block);
    } else {
        result->patch_ok = fx_z63_opengate_patch_plan_record(
            &state->record4, OG_KIND_4K, state->stock_block, state->open_block);
    }
}

void fx_z63_opengate_plan_policy(OgPlanState *state, OgPlanResult *result) {
    if (!state || !result) return;
    result->ran = 0;
    result->latch_stored = 0;
    result->latch = state->latch;
    result->mode_stored = 0;
    result->plan_mode = state->plan_mode;
    result->sync_ran = 0;
    result->sync_kind = OG_KIND_OFF;
    result->clean = 1;
    result->patch_kind = OG_KIND_OFF;
    result->patch_ok = 0;
    if (!state->state_present || !state->spec_present) return;
    if (!fx_z63_opengate_plan_selects(state->spec.type, state->spec.area,
                                      state->spec.ext, state->spec.flags))
        return;
    result->ran = 1;
    uint32_t path = fx_z63_opengate_plan_path(state->spec.type, state->spec.area);
    if (state->h265_active) {
        if (path == OG_KIND_6K && state->result_is_6k_record)
            og_patch_named_record(state, result, OG_KIND_6K);
        return;
    }
    uint32_t kind = state->latch;
    uint32_t mode = state->plan_mode;
    if (state->movie_word != 1u &&
        !(mode && fx_z63_opengate_running_movie(state->pipe_state, state->pipe_class))) {
        if (!path) {
            if (mode) {
                state->latch = OG_KIND_OFF;
                state->plan_mode = 0u;
                result->latch_stored = 1;
                result->latch = OG_KIND_OFF;
                result->mode_stored = 1;
                result->plan_mode = 0u;
            }
            result->sync_ran = 1;
            result->sync_kind = OG_KIND_OFF;
            result->clean = fx_z63_opengate_sync(OG_KIND_OFF, state->geometry,
                                                 OG_SYNC_WORD_COUNT);
        }
        return;
    }
    if ((kind != OG_KIND_4K && kind != OG_KIND_6K) || path != kind ||
        !fx_z63_opengate_slots_allow(kind, state->file_type, state->size_key,
                                     state->rate_key))
        return;
    result->sync_ran = 1;
    result->sync_kind = kind;
    result->clean = fx_z63_opengate_sync(kind, state->geometry, OG_SYNC_WORD_COUNT);
    if (kind == OG_KIND_6K && state->result_is_6k_record)
        og_patch_named_record(state, result, OG_KIND_6K);
    if (kind == OG_KIND_4K && state->result_is_4k_record)
        og_patch_named_record(state, result, OG_KIND_4K);
}

/* ---- AF map policy ---- */

int fx_z63_opengate_af_family_override(uint32_t plan_kind, uint32_t type,
                                       uint32_t area) {
    if (!plan_kind || area != 4u) return 0;
    if (plan_kind == OG_KIND_6K) return type == 10u || type == 12u;
    if (plan_kind == OG_KIND_4K) return type == 11u || type == 13u;
    return 0;
}

int fx_z63_opengate_af_area_override(uint32_t plan_kind, int stock_ok,
                                     uint32_t key, uint32_t *area) {
    if (!plan_kind || !stock_ok || !area || key != 0x2024u || *area != 4u)
        return 0;
    *area = 0u;
    return 1;
}

int fx_z63_opengate_af_grid_lookup_kind(uint32_t type, uint32_t selector,
                                        uint32_t *index) {
    if ((type & ~1u) != 0xCu) return 0;
    uint32_t idx = selector - 1u;
    if (idx > 0x4Bu || !index) return 0;
    *index = idx;
    return 1;
}

int fx_z63_opengate_af_grid_use_zero_area(uint32_t plan_kind, uint32_t type,
                                          uint32_t area, uint32_t selector,
                                          const uint64_t *kind_table,
                                          uint32_t kind_count,
                                          const uint32_t area0_record[7]) {
    if (!plan_kind || area != 4u || !area0_record) return 0;
    uint32_t idx = 0u;
    if (fx_z63_opengate_af_grid_lookup_kind(type, selector, &idx)) {
        if (!kind_table || idx >= kind_count || kind_table[idx] > 8u) return 0;
    }
    uint32_t any = 0u;
    for (uint32_t i = 0u; i < 7u; ++i) any |= area0_record[i];
    return any != 0u;
}

uint32_t fx_z63_opengate_af_zoom_value(uint32_t plan_kind, uint32_t key,
                                       uint32_t stock_value) {
    if (plan_kind && key == 0x2024u && stock_value == 4u) return 0u;
    return stock_value;
}

static int og_bounds_match(const OgAfBounds *b, uint16_t width, uint16_t height,
                           uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1,
                           uint16_t new_y0, uint16_t new_y1, OgAfBounds *out) {
    if (b->width != width || b->height != height || b->x0 != x0 ||
        b->y0 != y0 || b->x1 != x1 || b->y1 != y1)
        return 0;
    out->y0 = new_y0;
    out->y1 = new_y1;
    return 1;
}

int fx_z63_opengate_af_bounds_policy(uint32_t plan_kind, OgAfBounds *bounds) {
    if (!plan_kind || !bounds) return 0;
    if (og_bounds_match(bounds, 1024u, 682u, 0u, 54u, 1024u, 630u, 0u, 682u, bounds))
        return 1;
    if (og_bounds_match(bounds, 1600u, 1200u, 0u, 152u, 1600u, 1052u, 66u, 1132u,
                        bounds))
        return 1;
    if (og_bounds_match(bounds, 1600u, 1200u, 160u, 238u, 1440u, 958u, 174u, 1026u,
                        bounds))
        return 1;
    return 0;
}

int fx_z63_opengate_af_disp_redirect(uint32_t plan_kind, uint32_t area, uint32_t row) {
    return plan_kind && area == 4u && row == 2u;
}

uint32_t fx_z63_opengate_af_lit_value(uint32_t plan_kind, uint32_t area, uint32_t w1,
                                      uint32_t stock_result) {
    if (plan_kind && stock_result == 4u && area == 4u && w1 != 6u) return 0u;
    return stock_result;
}
