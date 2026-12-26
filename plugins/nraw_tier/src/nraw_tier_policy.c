#include "nraw_tier_policy.h"

static const uint32_t nraw_tier_factors[NRAW_TIER_INDEX_MAX + 1u] = {
    10u, 20u, 30u, 40u, 50u, 60u, 70u, 15u, 25u
};

uint32_t nraw_tier_factor10(uint32_t index)
{
    return index <= NRAW_TIER_INDEX_MAX ? nraw_tier_factors[index] : 0u;
}

uint32_t nraw_tier_bytes(uint32_t index, uint32_t dims)
{
    if (index > NRAW_TIER_INDEX_MAX)
        return 0u;
    uint64_t width = dims & UINT32_C(0xffff);
    uint64_t rows = dims >> 16;
    uint64_t bytes = (uint64_t)nraw_tier_factors[index] * width * rows /
                     NRAW_TIER_FACTOR_DEN;
    bytes = (bytes + NRAW_TIER_BYTES_ALIGN - 1u) &
            ~(uint64_t)(NRAW_TIER_BYTES_ALIGN - 1u);
    return bytes > UINT32_MAX ? UINT32_MAX : (uint32_t)bytes;
}

int nraw_tier_is_open_6k(uint32_t dims)
{
    uint32_t width = dims & UINT32_C(0xffff);
    uint32_t rows = dims >> 16;
    return rows == NRAW_TIER_6K_ROWS && width >= NRAW_TIER_6K_WIDTH_MIN &&
           width <= NRAW_TIER_6K_WIDTH_MAX;
}

uint32_t nraw_tier_cap_open_6k(uint32_t index, uint32_t dims)
{
    if (nraw_tier_is_open_6k(dims) && index <= NRAW_TIER_INDEX_MAX &&
        nraw_tier_bytes(index, dims) > NRAW_TIER_OPEN_USABLE)
        return NRAW_TIER_FINE;
    return index;
}

static uint32_t nraw_tier_plan_cap(uint32_t next, uint32_t dims, int *capped)
{
    uint32_t capped_index = nraw_tier_cap_open_6k(next, dims);
    if (capped_index != next) {
        if (capped)
            *capped = 1;
        return capped_index;
    }
    return next;
}

uint32_t nraw_tier_plan(uint32_t type, uint32_t dims, uint32_t index,
                        uint32_t tier, int *capped)
{
    if (capped)
        *capped = 0;
    if (tier > NRAW_TIER_HIGH || type != NRAW_TIER_TYPE_NRAW)
        return index;
    uint32_t next = index;
    if (tier == NRAW_TIER_FINE && index == 2u)
        next = 1u;
    else if (tier == NRAW_TIER_BASIC && index == 7u)
        next = 0u;
    else if (tier == NRAW_TIER_HIGH && index == 2u &&
             nraw_tier_is_open_6k(dims))
        next = 8u;
    return nraw_tier_plan_cap(next, dims, capped);
}

uint32_t nraw_tier_menu_plan(uint32_t type, uint32_t dims, uint32_t tier,
                             int *capped)
{
    if (capped)
        *capped = 0;
    if (tier > NRAW_TIER_HIGH || type != NRAW_TIER_TYPE_NRAW || !dims)
        return NRAW_TIER_NONE;
    uint32_t next = tier == NRAW_TIER_BASIC ? 0u :
                    tier == NRAW_TIER_FINE ? 1u :
                    tier == NRAW_TIER_NORMAL ? 7u : 2u;
    if (tier == NRAW_TIER_HIGH && nraw_tier_is_open_6k(dims))
        next = 8u;
    return nraw_tier_plan_cap(next, dims, capped);
}

void nraw_tier_budget_plan(const nraw_tier_budget_input_t *input,
                           const nraw_tier_request_t *request,
                           nraw_tier_budget_decision_t *out)
{
    if (!out)
        return;
    *out = (nraw_tier_budget_decision_t){0};
    if (!input || !request)
        return;
    out->index = request->index;
    out->pass_through = 1;
    if (!input->master_on || request->type != NRAW_TIER_TYPE_NRAW)
        return;
    const int tier_active = input->feature_allowed &&
        (input->menu_active ||
         (input->lease_bound && input->lease_tier != NRAW_TIER_NONE));
    if (!tier_active && !input->open_gate)
        return;
    if (input->menu_active && !request->has_primary &&
        !request->has_secondary)
        return;
    uint32_t dims = request->has_primary ? request->primary_dims :
                    request->has_secondary ? request->secondary_dims : 0u;
    uint32_t next = request->index;
    int capped = 0;
    if (tier_active) {
        next = input->menu_active
            ? nraw_tier_menu_plan(request->type, dims, input->menu_tier,
                                  &capped)
            : nraw_tier_plan(request->type, dims, request->index,
                             input->lease_tier, &capped);
    }
    if (next == NRAW_TIER_NONE)
        return;
    if (input->open_gate) {
        uint32_t capped_index = nraw_tier_cap_open_6k(next, dims);
        if (capped_index != next) {
            next = capped_index;
            capped = 1;
        }
    }
    out->index = next;
    out->pass_through = next == request->index;
    out->copy_request = next != request->index;
    out->update_status = tier_active || next != request->index;
    out->capped = capped;
    if (out->update_status)
        out->bytes = nraw_tier_bytes(next, dims);
}

int nraw_tier_row_pair_rows(uint32_t row_index, uint32_t *high_row,
                            uint32_t *norm_row)
{
    if (row_index >= NRAW_TIER_ROW_COUNT)
        return 0;
    uint32_t base = row_index < NRAW_TIER_ROW_PAIR
        ? row_index : row_index - NRAW_TIER_ROW_PAIR;
    if (high_row)
        *high_row = base;
    if (norm_row)
        *norm_row = base + NRAW_TIER_ROW_PAIR;
    return 1;
}

uint64_t nraw_tier_scale_row_bps(uint64_t stock_bps, uint64_t high_bps,
                                 uint64_t norm_bps, uint32_t factor)
{
    if (!stock_bps || !high_bps || !norm_bps || high_bps <= norm_bps ||
        !factor)
        return stock_bps;
    int64_t delta = (int64_t)high_bps - (int64_t)norm_bps;
    int64_t scaled = delta * ((int64_t)factor - 15) / 15;
    int64_t result = (int64_t)norm_bps + scaled;
    return result > 0 ? (uint64_t)result : stock_bps;
}

static uint32_t nraw_tier_row_factor10(uint32_t index)
{
    switch (index) {
    case 8u: return 25u;
    case 2u: return 30u;
    case 1u: return 20u;
    case 7u: return 15u;
    case 0u: return 10u;
    default: return 0u;
    }
}

uint64_t nraw_tier_row_bps(const nraw_tier_row_input_t *input)
{
    if (!input)
        return 0u;
    if (input->row_index >= NRAW_TIER_ROW_COUNT || !input->master_on ||
        !input->feature_allowed)
        return input->stock_bps;
    if (!input->file_type_ok ||
        input->file_type != NRAW_TIER_MOVIE_FILE_TYPE)
        return input->stock_bps;
    if (!input->menu_active &&
        (!input->lease_bound || input->lease_tier > NRAW_TIER_HIGH))
        return input->stock_bps;
    uint32_t width = input->row_dims & UINT32_C(0xffff);
    uint32_t rows = input->row_dims >> 16;
    if (!width || !rows)
        return input->stock_bps;
    int capped = 0;
    uint32_t next;
    if (input->menu_active) {
        next = nraw_tier_menu_plan(NRAW_TIER_TYPE_NRAW, input->row_dims,
                                   input->menu_tier, &capped);
    } else {
        uint32_t base_index = input->row_index < NRAW_TIER_ROW_PAIR
            ? 2u : 7u;
        next = nraw_tier_plan(NRAW_TIER_TYPE_NRAW, input->row_dims,
                              base_index, input->lease_tier, &capped);
    }
    (void)capped;
    if (next == NRAW_TIER_NONE)
        return input->stock_bps;
    uint32_t factor = nraw_tier_row_factor10(next);
    if (!factor)
        return input->stock_bps;
    return nraw_tier_scale_row_bps(input->stock_bps, input->high_bps,
                                   input->norm_bps, factor);
}

int nraw_tier_policy_config(nraw_tier_policy_config_t *out)
{
    if (!out)
        return 0;
    nraw_tier_policy_config_t config = {0};
    config.type = NRAW_TIER_TYPE_NRAW;
    config.index_count = NRAW_TIER_MAP_INDICES;
    config.factor_den = NRAW_TIER_FACTOR_DEN;
    config.bytes_align = NRAW_TIER_BYTES_ALIGN;
    config.open_rows = NRAW_TIER_6K_ROWS;
    config.open_width_min = NRAW_TIER_6K_WIDTH_MIN;
    config.open_width_max = NRAW_TIER_6K_WIDTH_MAX;
    config.open_usable_bytes = NRAW_TIER_OPEN_USABLE;
    config.cap_index = NRAW_TIER_FINE;
    config.row_count = NRAW_TIER_ROW_COUNT;
    config.row_pair = NRAW_TIER_ROW_PAIR;
    config.row_high_index = 2u;
    config.row_norm_index = 7u;
    config.row_bias = 15u;
    config.row_den = 15u;
    for (uint32_t i = 0u; i < NRAW_TIER_MAP_INDICES; ++i)
        config.factor10[i] = nraw_tier_factors[i];
    static const uint32_t target_index[NRAW_TIER_TIER_COUNT] = {
        0u, /* BASIC  -> factor 10 */
        1u, /* FINE   -> factor 20 */
        7u, /* NORMAL -> factor 15 */
        2u, /* HIGH   -> factor 30 (stock High on non-open-gate 6K) */
    };
    for (uint32_t tier = 0u; tier < NRAW_TIER_TIER_COUNT; ++tier) {
        for (uint32_t i = 0u; i < NRAW_TIER_MAP_INDICES; ++i) {
            uint32_t next = target_index[tier];
            uint32_t open_next = (tier == NRAW_TIER_HIGH) ? 8u : next;
            config.lease_map[tier][i] = next;
            config.open_lease_map[tier][i] = open_next;
        }
    }
    *out = config;
    return 1;
}

uint32_t nraw_tier_ui_option(uint32_t observed_tier)
{
    return observed_tier < NRAW_TIER_TIER_COUNT ? observed_tier : 0u;
}

int nraw_tier_set_tier_valid(uint32_t tier)
{
    return tier <= NRAW_TIER_HIGH;
}

int nraw_tier_config_restore(int loaded, uint32_t saved_tier,
                             uint32_t observed_tier, int writable)
{
    return loaded && saved_tier < NRAW_TIER_TIER_COUNT &&
           saved_tier != observed_tier && writable;
}

int nraw_tier_retry_busy(uint32_t *attempts)
{
    if (!attempts || *attempts >= NRAW_TIER_BUSY_RETRY_LIMIT)
        return 0;
    ++*attempts;
    return 1;
}

const char *nraw_tier_label(uint32_t tier)
{
    static const char *const labels[NRAW_TIER_TIER_COUNT] = {
        "基础", "精细", "标准", "高画质"
    };
    return tier < NRAW_TIER_TIER_COUNT ? labels[tier] : 0;
}

nraw_tier_ui_action_t nraw_tier_ui_event(uint32_t control, uint32_t event,
                                         uint32_t value,
                                         uint32_t observed_tier, int writable,
                                         uint32_t *selected_tier)
{
    if (selected_tier)
        *selected_tier = nraw_tier_ui_option(observed_tier);
    if (control == NRAW_TIER_UI_OPTION_ID &&
        (event == NRAW_TIER_UI_INPUT_CHANGE ||
         event == NRAW_TIER_UI_INPUT_ACCEPT)) {
        if (value >= NRAW_TIER_TIER_COUNT)
            return NRAW_TIER_UI_REFRESH;
        if (!writable)
            return NRAW_TIER_UI_READONLY;
        if (value == observed_tier)
            return NRAW_TIER_UI_REFRESH;
        if (selected_tier)
            *selected_tier = value;
        return NRAW_TIER_UI_SELECT;
    }
    if (control == NRAW_TIER_UI_ACTION_ID &&
        event == NRAW_TIER_UI_INPUT_ACTIVATE)
        return NRAW_TIER_UI_REFRESH;
    return NRAW_TIER_UI_REDRAW;
}

static uint32_t nraw_tier_read_le32(const uint8_t *data)
{
    return (uint32_t)data[0] | (uint32_t)data[1] << 8 |
           (uint32_t)data[2] << 16 | (uint32_t)data[3] << 24;
}

/* SET resets the last frame. CLEAR can keep diagnostics from the previous
 * lease. Only compare an active frame against the published absolute maps. */
static int nraw_budget_matches(const uint8_t *data, uint32_t tier)
{
    if (tier == NRAW_TIER_NONE)
        return 1;
    const uint32_t type = nraw_tier_read_le32(data + 32u);
    const uint32_t dims = nraw_tier_read_le32(data + 36u);
    const uint32_t index = nraw_tier_read_le32(data + 40u);
    const uint32_t bytes = nraw_tier_read_le32(data + 44u);
    const uint32_t capped = nraw_tier_read_le32(data + 52u);
    const uint32_t source = nraw_tier_read_le32(data + 56u);
    if (!type)
        return !(dims | index | bytes | capped | source);
    if (type != NRAW_TIER_TYPE_NRAW || !(dims & UINT16_MAX) || !(dims >> 16) ||
        source >= NRAW_TIER_MAP_INDICES)
        return 0;
    int limited = 0;
    const uint32_t expected = nraw_tier_menu_plan(type, dims, tier, &limited);
    return index == expected && capped == (uint32_t)limited &&
           bytes == nraw_tier_bytes(expected, dims);
}

int nraw_tier_parse_codec_status(const uint8_t *data, uint32_t bytes,
                                 nraw_tier_codec_status_t *out)
{
    if (!data || !out || bytes != NRAW_TIER_CODEC_STATUS_BYTES)
        return 0;
    uint32_t tier = nraw_tier_read_le32(data + 12u);
    const uint32_t bound = nraw_tier_read_le32(data + 28u);
    if (!nraw_tier_read_le32(data) || bound > 1u || nraw_tier_read_le32(data + 16u) != bound ||
        (!bound && (tier != NRAW_TIER_NONE || nraw_tier_read_le32(data + 8u))) ||
        (tier != NRAW_TIER_NONE && !nraw_tier_set_tier_valid(tier)) ||
        nraw_tier_read_le32(data + 60u) != (uint32_t)(tier != NRAW_TIER_NONE) ||
        nraw_tier_read_le32(data + 4u) != 1u || nraw_tier_read_le32(data + 8u) > 1u ||
        nraw_tier_read_le32(data + 64u) || nraw_tier_read_le32(data + 68u) ||
        !nraw_budget_matches(data, tier))
        return 0;
    out->revision = nraw_tier_read_le32(data + 0u);
    out->readable = nraw_tier_read_le32(data + 4u);
    out->writable = nraw_tier_read_le32(data + 8u);
    out->observed_tier = tier;
    out->bound = bound;
    out->owner = nraw_tier_read_le32(data + 20u);
    out->generation = nraw_tier_read_le32(data + 24u);
    return 1;
}

int nraw_tier_parse_window_status(const uint8_t *data, uint32_t bytes,
                                  nraw_tier_window_status_t *out)
{
    if (!data || !out || bytes < NRAW_TIER_WINDOW_STATUS_BYTES)
        return 0;
    out->revision = nraw_tier_read_le32(data + 0u);
    out->writable = nraw_tier_read_le32(data + 4u);
    out->x = nraw_tier_read_le32(data + 8u);
    out->y = nraw_tier_read_le32(data + 12u);
    out->w = nraw_tier_read_le32(data + 16u);
    out->h = nraw_tier_read_le32(data + 20u);
    out->applied = nraw_tier_read_le32(data + 24u);
    return 1;
}
