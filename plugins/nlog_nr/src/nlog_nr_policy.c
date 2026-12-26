#include "nlog_nr_policy.h"

static int nlog_nr_log_type_valid(uint32_t log_type)
{
    return log_type < NLOG_NR_LOG_COUNT;
}

int nlog_nr_tier_valid(uint32_t tier)
{
    return tier < NLOG_NR_TIER_COUNT;
}

int nlog_nr_file_type_supported(uint32_t file_type)
{
    return file_type == NLOG_NR_FILE_H265 ||
           file_type == NLOG_NR_FILE_PRORES;
}

int nlog_nr_log_type_effective(const nlog_nr_state *state, uint32_t *log_type)
{
    if (!state || !log_type || !state->master || !state->allow_log_type ||
        !state->log_type_selected || !nlog_nr_log_type_valid(state->log_type))
        return 0;
    *log_type = state->log_type;
    return 1;
}

int nlog_nr_active(const nlog_nr_state *state)
{
    uint32_t log = NLOG_NR_LOG_NLOG;
    if (!state || !state->master || !state->allow_nlog_nr)
        return 0;
    if (nlog_nr_log_type_effective(state, &log) && log != NLOG_NR_LOG_NLOG)
        return 0;
    return 1;
}

int nlog_nr_seed_from_native(nlog_nr_state *state, int readable,
                             uint32_t native_level)
{
    if (!state || !readable || !nlog_nr_tier_valid(native_level))
        return 0;
    state->nlog_nr = native_level;
    state->nlog_nr_selected = 1u;
    return 1;
}

uint32_t nlog_nr_selected_tier(const nlog_nr_state *state)
{
    if (!state || !state->master || !state->allow_nlog_nr ||
        !state->nlog_nr_selected || !nlog_nr_tier_valid(state->nlog_nr))
        return NLOG_NR_TIER_OFF;
    return state->nlog_nr;
}

uint32_t nlog_nr_r115_result(const nlog_nr_state *state, nlog_nr_tone_slot slot,
                             uint32_t stock_result)
{
    if (stock_result == NLOG_NR_STOCK_TONE_SHARED &&
        (slot == NLOG_NR_TONE_H265 || slot == NLOG_NR_TONE_PRORES) &&
        nlog_nr_active(state))
        return 0u;
    return stock_result;
}

int nlog_nr_frame_should_apply(const nlog_nr_state *state, int frame_valid,
                               int snapshot_valid, uint32_t snapshot_tone,
                               int file_type_readable, uint32_t file_type)
{
    if (!frame_valid || !snapshot_valid ||
        snapshot_tone != NLOG_NR_STOCK_TONE_SHARED || !nlog_nr_active(state))
        return 0;
    if (!file_type_readable || !nlog_nr_file_type_supported(file_type))
        return 0;
    return 1;
}

nlog_nr_frame_result nlog_nr_frame_result_for(uint32_t stock_level)
{
    nlog_nr_frame_result result;
    result.level = nlog_nr_tier_valid(stock_level) ? stock_level
                                                   : NLOG_NR_TIER_OFF;
    result.nr_enabled = result.level != NLOG_NR_TIER_OFF ? 1u : 0u;
    return result;
}

nlog_nr_apply_plan nlog_nr_plan_apply(const nlog_nr_state *state, uint32_t tier,
                                      int record_busy)
{
    nlog_nr_apply_plan plan = {NLOG_NR_ERR_ARGUMENT, 0u, 0u};
    if (!state)
        return plan;
    if (!nlog_nr_tier_valid(tier)) {
        plan.result = NLOG_NR_ERR_LEVEL;
        return plan;
    }
    if (!nlog_nr_active(state)) {
        plan.result = NLOG_NR_ERR_INACTIVE;
        return plan;
    }
    if (record_busy) {
        plan.result = NLOG_NR_ERR_BUSY;
        return plan;
    }
    plan.result = NLOG_NR_OK;
    plan.read_current = 1u;
    plan.tier = tier;
    return plan;
}

nlog_nr_result nlog_nr_check_write(int set_ok, int readback_ok,
                                   uint32_t readback, uint32_t expected)
{
    if (!set_ok)
        return NLOG_NR_ERR_WRITE;
    if (!readback_ok || readback != expected)
        return NLOG_NR_ERR_READBACK;
    return NLOG_NR_OK;
}

int nlog_nr_apply_rollback(nlog_nr_result result)
{
    return result == NLOG_NR_ERR_WRITE ||
           result == NLOG_NR_ERR_READBACK ||
           result == NLOG_NR_ERR_SELECT;
}

void nlog_nr_commit_apply(nlog_nr_state *state, uint32_t previous_level,
                          uint32_t tier)
{
    if (!state || !nlog_nr_tier_valid(tier))
        return;
    state->nlog_nr = tier;
    state->nlog_nr_selected = 1u;
    if (!state->saved_valid) {
        state->saved_level = previous_level;
        state->saved_valid = 1u;
    }
}

nlog_nr_restore_plan nlog_nr_plan_restore(const nlog_nr_state *state)
{
    nlog_nr_restore_plan plan = {NLOG_NR_ERR_ARGUMENT, 0u, 0u};
    if (!state)
        return plan;
    plan.result = NLOG_NR_OK;
    if (!state->saved_valid)
        return plan;
    plan.needs_write = 1u;
    plan.level = state->saved_level;
    return plan;
}

nlog_nr_result nlog_nr_check_restore_write(const nlog_nr_state *state,
                                           int set_ok, int readback_ok,
                                           uint32_t readback)
{
    if (!state || !state->saved_valid)
        return NLOG_NR_ERR_ARGUMENT;
    return nlog_nr_check_write(set_ok, readback_ok, readback,
                               state->saved_level);
}

void nlog_nr_commit_restore(nlog_nr_state *state)
{
    if (state)
        state->saved_valid = 0u;
}
