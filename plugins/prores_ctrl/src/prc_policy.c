#include "prc_policy.h"

static const char prc_names[PRC_GRADE_COUNT][23] = {
    "Apple ProRes 422 HQ",
    "Apple ProRes 422",
    "Apple ProRes 422 LT",
    "Apple ProRes 422 Proxy",
};
static const uint8_t prc_name_len[PRC_GRADE_COUNT] = {19u, 16u, 19u, 22u};
static const char prc_fourcc_tail[PRC_GRADE_COUNT] = {'h', 'n', 's', 'o'};

int prc_grade_valid(uint32_t grade)
{
    return grade < PRC_GRADE_COUNT;
}

int prc_prores_selection_active(uint32_t file_type, uint32_t tone)
{
    return file_type == PRC_FILE_TYPE_PRO_RES && tone <= PRC_TONE_MAX;
}

uint32_t prc_effective_grade(const prc_state *state)
{
    if (!state || !state->master ||
        !prc_prores_selection_active(state->file_type, state->tone))
        return PRC_GRADE_HQ;
    return prc_writer_type_value(state->grade);
}

prc_row_status prc_read_row(const prc_state *state)
{
    prc_row_status row = {0u, 0, 0};
    if (!state) return row;

    const uint32_t grade = prc_effective_grade(state);
    row.readable = 1;
    row.value = grade;
    row.writable = state->master &&
                   (grade == PRC_GRADE_HQ ||
                    prc_writer_route_available(state)) &&
                   state->movie == 0u && state->admitted ? 1 : 0;
    return row;
}

prc_apply_plan prc_plan_apply(const prc_state *state, uint32_t grade)
{
    prc_apply_plan plan = {0};
    if (!state || !prc_grade_valid(grade)) {
        plan.result = PRC_ERR_ARGUMENT;
        return plan;
    }
    if (!state->master) {
        plan.result = PRC_ERR_CAPABILITY;
        return plan;
    }
    if (state->movie != 0u) {
        plan.result = PRC_ERR_BUSY;
        return plan;
    }
    if (!state->admitted) {
        plan.result = PRC_ERR_INTERRUPTED;
        return plan;
    }
    if (grade != PRC_GRADE_HQ && !state->writer_ready) {
        plan.result = PRC_ERR_CAPABILITY;
        return plan;
    }

    plan.result = PRC_OK;
    plan.capture = !state->captured;
    plan.set_type = state->file_type != PRC_FILE_TYPE_PRO_RES;
    plan.reset_tone = state->tone > PRC_TONE_MAX;
    if (grade == PRC_GRADE_HQ)
        plan.writer_restore = 1;
    else
        plan.writer_install = 1;
    return plan;
}

void prc_capture_before_apply(prc_state *state)
{
    if (!state || state->captured) return;
    state->saved_type = state->file_type;
    state->saved_tone = state->tone;
    state->captured = 1;
}

void prc_commit_apply(prc_state *state, uint32_t grade)
{
    if (!state || !prc_grade_valid(grade)) return;
    state->file_type = PRC_FILE_TYPE_PRO_RES;
    if (state->tone > PRC_TONE_MAX) state->tone = PRC_TONE_SDR;
    state->grade = prc_writer_type_value(grade);
    state->pending = 0;
}

void prc_fail_apply(prc_state *state)
{
    if (!state) return;
    if (state->captured) state->pending = 1;
}

prc_result prc_verify_after_apply(uint32_t file_type, uint32_t tone)
{
    return file_type == PRC_FILE_TYPE_PRO_RES && tone <= PRC_TONE_MAX
               ? PRC_OK
               : PRC_ERR_INTEGRITY;
}

prc_restore_plan prc_plan_restore(const prc_state *state)
{
    prc_restore_plan plan = {0};
    if (!state) return plan;
    if (state->movie != 0u) {
        plan.result = PRC_ERR_BUSY;
        return plan;
    }

    plan.result = PRC_OK;
    plan.writer_restore = 1;
    if (state->captured) {
        plan.restore_type = state->saved_type <= PRC_FILE_TYPE_MAX &&
                            state->file_type != state->saved_type;
        plan.restore_tone = state->saved_tone <= PRC_TONE_MAX &&
                            state->tone != state->saved_tone;
        plan.clear_capture = 1;
        plan.reset_grade = 1;
    }
    return plan;
}

void prc_commit_restore(prc_state *state, prc_result result)
{
    if (!state || result != PRC_OK) return;
    if (state->captured) {
        if (state->saved_type <= PRC_FILE_TYPE_MAX)
            state->file_type = state->saved_type;
        if (state->saved_tone <= PRC_TONE_MAX) state->tone = state->saved_tone;
    }
    state->captured = 0;
    state->owner = 0u;
    state->token = 0u;
    state->grade = PRC_GRADE_HQ;
    state->pending = 0;
}

prc_master_off_plan prc_plan_master_off(const prc_state *state)
{
    prc_master_off_plan plan = {0};
    if (!state) return plan;

    if (state->movie != 0u) {
        plan.defer = state->captured ? 1 : 0;
        plan.writer_restore = 1;
        return plan;
    }
    plan.settings_restore = 1;
    plan.writer_restore = 1;
    return plan;
}

uint32_t prc_writer_type_value(uint32_t grade)
{
    return grade < PRC_GRADE_COUNT ? grade : PRC_GRADE_HQ;
}

int prc_writer_type_rewrite(uint32_t *type_field, uint32_t grade)
{
    if (!type_field || grade < PRC_GRADE_422 || grade > PRC_GRADE_PROXY ||
        *type_field != 0u)
        return 0;
    *type_field = grade;
    return 1;
}

int prc_writer_template(const uint8_t *stock, uint8_t *out, uint32_t length,
                        uint32_t grade)
{
    if (!stock || !out || length != PRC_TEMPLATE_LEN ||
        !prc_grade_valid(grade))
        return 0;
    for (uint32_t i = 0u; i < PRC_TEMPLATE_LEN; ++i) out[i] = stock[i];
    if (grade == PRC_GRADE_HQ) return 0;

    out[7] = (uint8_t)prc_fourcc_tail[grade];
    out[PRC_TEMPLATE_NAME_LEN_OFF] = prc_name_len[grade];
    for (uint32_t i = 0u; i < PRC_TEMPLATE_NAME_BYTES; ++i)
        out[PRC_TEMPLATE_NAME_OFF + i] =
            i < (uint32_t)prc_name_len[grade] ? (uint8_t)prc_names[grade][i] : 0u;
    return 1;
}

uint32_t prc_writer_nctg(uint32_t grade, uint32_t file_type,
                         uint32_t current_class)
{
    return grade == PRC_GRADE_HQ && file_type == PRC_FILE_TYPE_PRO_RES &&
                   current_class == 0u
               ? 1u
               : current_class;
}

uint32_t prc_writer_fourcc(uint32_t fourcc)
{
    if (fourcc == 0x6170636eu || fourcc == 0x61706373u ||
        fourcc == 0x6170636fu)
        return 0x61706368u;
    return fourcc;
}

int prc_writer_active(const prc_state *state)
{
    return state && state->master && state->writer_ready &&
                   state->writer_active
               ? 1
               : 0;
}

void prc_writer_probe(prc_state *state, prc_slot slot)
{
    if (!state) return;
    state->writer_slot = slot;
    state->writer_active = 0;
    state->writer_ready = slot == PRC_SLOT_STOCK || slot == PRC_SLOT_OWN ? 1 : 0;
}

prc_result prc_writer_install(prc_state *state, int *need_swap)
{
    if (need_swap) *need_swap = 0;
    if (!state) return PRC_ERR_ARGUMENT;

    if (state->writer_slot == PRC_SLOT_OWN) {
        state->writer_ready = 1;
        state->writer_active = 1;
        return PRC_OK;
    }
    if (state->writer_slot != PRC_SLOT_STOCK) {
        state->writer_ready = 0;
        state->writer_active = 0;
        return PRC_ERR_CAPABILITY;
    }
    if (need_swap) *need_swap = 1;
    return PRC_OK;
}

prc_result prc_writer_install_verify(prc_state *state, prc_slot after)
{
    if (!state) return PRC_ERR_ARGUMENT;
    state->writer_slot = after;
    if (after == PRC_SLOT_OWN) {
        state->writer_ready = 1;
        state->writer_active = 1;
        return PRC_OK;
    }
    state->writer_ready = 0;
    state->writer_active = 0;
    return PRC_ERR_INTEGRITY;
}

void prc_writer_restore(prc_state *state, int *need_restore)
{
    if (need_restore) *need_restore = 0;
    if (!state) return;
    if (state->writer_slot == PRC_SLOT_OWN) {
        if (need_restore) *need_restore = 1;
        state->writer_slot = PRC_SLOT_STOCK;
    }
    state->writer_active = 0;
}

int prc_writer_route_available(const prc_state *state)
{
    if (!state || !state->writer_ready) return 0;
    return state->writer_slot == PRC_SLOT_STOCK ||
                   state->writer_slot == PRC_SLOT_OWN
               ? 1
               : 0;
}

int prc_type_gate_should_write(const prc_type_gate *gate)
{
    if (!gate || !gate->writer_active) return 0;
    return gate->grade >= PRC_GRADE_422 && gate->grade <= PRC_GRADE_PROXY &&
                   gate->mode == 0u &&
                   (uint32_t)(gate->range1 - 1u) < 3u &&
                   (uint32_t)(gate->range2 - 1u) < 3u && gate->value == 0u &&
                   gate->x8 == gate->passed && gate->out == 0u
               ? 1
               : 0;
}

int prc_template_gate_should_rewrite(int writer_active, uint32_t grade,
                                     int address_matches, uint32_t length)
{
    if (!writer_active || grade < PRC_GRADE_422 || grade > PRC_GRADE_PROXY)
        return 0;
    return address_matches && length == PRC_TEMPLATE_LEN ? 1 : 0;
}

int prc_nctg_gate_should_set_class(const prc_nctg_gate *gate)
{
    if (!gate || !gate->writer_active) return 0;
    return gate->grade == PRC_GRADE_HQ && gate->stock_result == 1u &&
                   gate->in_range && gate->guard == 0u &&
                   gate->request_type == PRC_FILE_TYPE_PRO_RES &&
                   gate->current_class == 0u
               ? 1
               : 0;
}

int prc_row_bps_eligible(const prc_state *state, int row_matches_stock)
{
    if (!state || !row_matches_stock) return 0;
    if (!state->master || !prc_writer_active(state) ||
        !prc_writer_route_available(state))
        return 0;
    if (state->file_type != PRC_FILE_TYPE_PRO_RES ||
        state->tone > PRC_TONE_MAX)
        return 0;
    return state->grade >= PRC_GRADE_422 && state->grade <= PRC_GRADE_PROXY ? 1
                                                                               : 0;
}

uint64_t prc_scale_row_bps(uint64_t stock_bps, uint32_t grade)
{
    static const uint32_t rate_num[PRC_GRADE_COUNT] = {220u, 147u, 102u, 45u};
    if (stock_bps == 0u || grade == PRC_GRADE_HQ ||
        !prc_grade_valid(grade))
        return stock_bps;

    const uint64_t den = PRC_RATE_DEN;
    const uint64_t scaled =
        ((stock_bps * (uint64_t)rate_num[grade] + (den << 19)) / (den << 20))
        << 20;
    return scaled != 0u ? scaled : stock_bps;
}

int prc_retire_identity_matches(const prc_state *state, uint32_t owner,
                                uint64_t token)
{
    if (!state || !state->captured || state->owner != owner) return 0;
    if (token != 0u && state->token != 0u && token != state->token) return 0;
    return 1;
}

int prc_retire_enqueue(prc_retire_queue *queue, uint32_t owner, uint64_t token)
{
    if (!queue) return 0;
    for (uint32_t i = 0u; i < PRC_RETIRE_SLOTS; ++i) {
        if (queue->slots[i].used) continue;
        queue->slots[i].owner = owner;
        queue->slots[i].token = token;
        queue->slots[i].used = 1;
        return 1;
    }
    return 0;
}

int prc_retire_process(prc_retire_queue *queue, prc_state *state)
{
    if (!queue || !state) return 0;
    int processed = 0;
    for (uint32_t i = 0u; i < PRC_RETIRE_SLOTS; ++i) {
        if (!queue->slots[i].used) continue;
        if (prc_retire_identity_matches(state, queue->slots[i].owner,
                                        queue->slots[i].token))
            state->pending = 1;
        queue->slots[i].used = 0;
        queue->slots[i].owner = 0u;
        queue->slots[i].token = 0u;
        ++processed;
    }
    return processed;
}

prc_menu_action prc_menu_select(uint32_t current_grade,
                                uint32_t selected_grade, int writable,
                                int recording_active)
{
    if (!prc_grade_valid(selected_grade)) return PRC_MENU_REFRESH;
    if (!writable || recording_active) return PRC_MENU_READONLY;
    if (selected_grade == current_grade) return PRC_MENU_REFRESH;
    return PRC_MENU_SUBMIT;
}

int prc_config_restore_needed(uint32_t saved_grade, uint32_t current_grade,
                              int writable, int recording_active)
{
    return prc_grade_valid(saved_grade) && saved_grade != current_grade &&
                   writable && !recording_active
               ? 1
               : 0;
}

int prc_policy_config(prc_policy_config_t *out)
{
    if (!out)
        return 0;
    static const uint32_t rate_num[PRC_GRADE_COUNT] = {220u, 147u, 102u, 45u};
    static const uint32_t fourcc[4] = {
        0x61706368u, 0x6170636eu, 0x61706373u, 0x6170636fu
    };
    prc_policy_config_t c = {0};
    c.grade_count = PRC_GRADE_COUNT;
    c.file_type_prores = PRC_FILE_TYPE_PRO_RES;
    c.file_type_max = PRC_FILE_TYPE_MAX;
    c.tone_max = PRC_TONE_MAX;
    c.template_len = PRC_TEMPLATE_LEN;
    c.name_len_off = PRC_TEMPLATE_NAME_LEN_OFF;
    c.name_off = PRC_TEMPLATE_NAME_OFF;
    c.name_capacity = PRC_TEMPLATE_NAME_BYTES;
    for (uint32_t g = 0u; g < PRC_GRADE_COUNT; ++g) {
        c.fourcc_tail[g] = (uint32_t)(uint8_t)prc_fourcc_tail[g];
        c.type_value[g] = prc_writer_type_value(g);
        c.name_len[g] = prc_name_len[g];
        for (uint32_t i = 0u; i < 24u; ++i)
            c.names[g][i] = i < 23u && prc_names[g][i] ?
                (uint8_t)prc_names[g][i] : 0u;
    }
    c.fourcc_count = 4u;
    for (uint32_t i = 0u; i < 4u; ++i) {
        c.fourcc_from[i] = fourcc[i];
        c.fourcc_to[i] = prc_writer_fourcc(fourcc[i]);
    }
    c.rate_rows = PRC_RATE_ROWS;
    c.rate_den = PRC_RATE_DEN;
    c.rate_round = 1u << 19;
    c.rate_unit = 1u << 20;
    for (uint32_t g = 0u; g < PRC_GRADE_COUNT; ++g)
        c.rate_num[g] = rate_num[g];
    c.nctg_grade = PRC_GRADE_HQ;
    c.nctg_file_type = PRC_FILE_TYPE_PRO_RES;
    c.nctg_from_class = 0u;
    c.nctg_to_class = 1u;
    c.type_min_grade = PRC_GRADE_422;
    c.type_max_grade = PRC_GRADE_PROXY;
    c.type_stock_value = 0u;
    *out = c;
    return 1;
}
