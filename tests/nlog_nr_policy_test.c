#include "nlog_nr_policy.h"

#include <stdint.h>
#include <stdio.h>

static uint32_t checks_run;
static uint32_t checks_failed;

static void check(int ok, const char *name)
{
    ++checks_run;
    if (!ok) {
        ++checks_failed;
        printf("FAIL %s\n", name);
    }
}

#define CHECK(expr) check(!!(expr), #expr)

static nlog_nr_state make_state(void)
{
    nlog_nr_state state = {0};
    state.master = 1u;
    state.allow_nlog_nr = 1u;
    state.allow_log_type = 1u;
    state.log_type = NLOG_NR_LOG_NLOG;
    state.nlog_nr = NLOG_NR_TIER_OFF;
    return state;
}

static void test_validity_and_log_effective(void)
{
    nlog_nr_state state = make_state();
    uint32_t log = 99u;
    uint32_t kept;

    for (uint32_t tier = 0u; tier < NLOG_NR_TIER_COUNT; ++tier)
        CHECK(nlog_nr_tier_valid(tier));
    CHECK(!nlog_nr_tier_valid(NLOG_NR_TIER_COUNT));
    CHECK(!nlog_nr_tier_valid(5u));
    CHECK(!nlog_nr_tier_valid(UINT32_MAX));

    CHECK(nlog_nr_file_type_supported(NLOG_NR_FILE_H265));
    CHECK(nlog_nr_file_type_supported(NLOG_NR_FILE_PRORES));
    CHECK(!nlog_nr_file_type_supported(0u));
    CHECK(!nlog_nr_file_type_supported(1u));
    CHECK(!nlog_nr_file_type_supported(2u));
    CHECK(!nlog_nr_file_type_supported(5u));
    CHECK(!nlog_nr_file_type_supported(6u));
    CHECK(!nlog_nr_file_type_supported(7u));
    CHECK(!nlog_nr_file_type_supported(UINT32_MAX));

    CHECK(!nlog_nr_log_type_effective(NULL, &log));
    CHECK(!nlog_nr_log_type_effective(&state, NULL));
    CHECK(!nlog_nr_log_type_effective(&state, &log));
    CHECK(log == 99u);

    state.log_type_selected = 1u;
    CHECK(nlog_nr_log_type_effective(&state, &log));
    CHECK(log == NLOG_NR_LOG_NLOG);
    state.log_type = NLOG_NR_LOG_SLOG3;
    CHECK(nlog_nr_log_type_effective(&state, &log));
    CHECK(log == NLOG_NR_LOG_SLOG3);
    state.log_type = NLOG_NR_LOG_LOG3G10;
    CHECK(nlog_nr_log_type_effective(&state, &log));
    CHECK(log == NLOG_NR_LOG_LOG3G10);

    kept = log;
    state.log_type = NLOG_NR_LOG_COUNT;
    CHECK(!nlog_nr_log_type_effective(&state, &log));
    CHECK(log == kept);
    state.log_type = UINT32_MAX;
    CHECK(!nlog_nr_log_type_effective(&state, &log));
    CHECK(log == kept);

    state.log_type = NLOG_NR_LOG_SLOG3;
    state.allow_log_type = 0u;
    CHECK(!nlog_nr_log_type_effective(&state, &log));
    state.allow_log_type = 1u;
    state.master = 0u;
    CHECK(!nlog_nr_log_type_effective(&state, &log));
}

static void test_active(void)
{
    nlog_nr_state state;

    CHECK(!nlog_nr_active(NULL));

    state = make_state();
    CHECK(nlog_nr_active(&state));

    state.log_type_selected = 1u;
    state.log_type = NLOG_NR_LOG_NLOG;
    CHECK(nlog_nr_active(&state));
    state.log_type = NLOG_NR_LOG_SLOG3;
    CHECK(!nlog_nr_active(&state));
    state.log_type = NLOG_NR_LOG_LOG3G10;
    CHECK(!nlog_nr_active(&state));
    state.log_type = NLOG_NR_LOG_COUNT;
    CHECK(nlog_nr_active(&state));
    state.log_type = UINT32_MAX;
    CHECK(nlog_nr_active(&state));

    /* Log getter unavailable (not allowed) falls back to the N-Log default. */
    state.log_type = NLOG_NR_LOG_SLOG3;
    state.allow_log_type = 0u;
    CHECK(nlog_nr_active(&state));

    state = make_state();
    state.log_type_selected = 1u;
    state.log_type = NLOG_NR_LOG_SLOG3;
    state.master = 0u;
    CHECK(!nlog_nr_active(&state));
    state = make_state();
    state.allow_nlog_nr = 0u;
    CHECK(!nlog_nr_active(&state));
    state.master = 0u;
    CHECK(!nlog_nr_active(&state));
}

static void test_r115(void)
{
    nlog_nr_state state = make_state();

    CHECK(nlog_nr_r115_result(NULL, NLOG_NR_TONE_H265,
                              NLOG_NR_STOCK_TONE_SHARED) ==
          NLOG_NR_STOCK_TONE_SHARED);
    CHECK(nlog_nr_r115_result(&state, NLOG_NR_TONE_H265,
                              NLOG_NR_STOCK_TONE_SHARED) == 0u);
    CHECK(nlog_nr_r115_result(&state, NLOG_NR_TONE_PRORES,
                              NLOG_NR_STOCK_TONE_SHARED) == 0u);
    CHECK(nlog_nr_r115_result(&state, NLOG_NR_TONE_OTHER,
                              NLOG_NR_STOCK_TONE_SHARED) ==
          NLOG_NR_STOCK_TONE_SHARED);

    for (uint32_t stock = 0u; stock <= 3u; ++stock) {
        if (stock == NLOG_NR_STOCK_TONE_SHARED)
            continue;
        CHECK(nlog_nr_r115_result(&state, NLOG_NR_TONE_H265, stock) == stock);
        CHECK(nlog_nr_r115_result(&state, NLOG_NR_TONE_PRORES, stock) == stock);
        CHECK(nlog_nr_r115_result(&state, NLOG_NR_TONE_OTHER, stock) == stock);
    }
    CHECK(nlog_nr_r115_result(&state, NLOG_NR_TONE_H265, UINT32_MAX) ==
          UINT32_MAX);

    state.master = 0u;
    CHECK(nlog_nr_r115_result(&state, NLOG_NR_TONE_H265,
                              NLOG_NR_STOCK_TONE_SHARED) ==
          NLOG_NR_STOCK_TONE_SHARED);
    state = make_state();
    state.allow_nlog_nr = 0u;
    CHECK(nlog_nr_r115_result(&state, NLOG_NR_TONE_PRORES,
                              NLOG_NR_STOCK_TONE_SHARED) ==
          NLOG_NR_STOCK_TONE_SHARED);

    state = make_state();
    state.log_type_selected = 1u;
    state.log_type = NLOG_NR_LOG_SLOG3;
    CHECK(nlog_nr_r115_result(&state, NLOG_NR_TONE_H265,
                              NLOG_NR_STOCK_TONE_SHARED) ==
          NLOG_NR_STOCK_TONE_SHARED);
    CHECK(nlog_nr_r115_result(&state, NLOG_NR_TONE_PRORES,
                              NLOG_NR_STOCK_TONE_SHARED) ==
          NLOG_NR_STOCK_TONE_SHARED);
    state.log_type = NLOG_NR_LOG_LOG3G10;
    CHECK(nlog_nr_r115_result(&state, NLOG_NR_TONE_H265,
                              NLOG_NR_STOCK_TONE_SHARED) ==
          NLOG_NR_STOCK_TONE_SHARED);
    state.log_type = NLOG_NR_LOG_NLOG;
    CHECK(nlog_nr_r115_result(&state, NLOG_NR_TONE_H265,
                              NLOG_NR_STOCK_TONE_SHARED) == 0u);
    state.log_type = NLOG_NR_LOG_COUNT;
    CHECK(nlog_nr_r115_result(&state, NLOG_NR_TONE_H265,
                              NLOG_NR_STOCK_TONE_SHARED) == 0u);
}

static void test_frame_policy(void)
{
    nlog_nr_state state = make_state();
    nlog_nr_frame_result result;

    CHECK(nlog_nr_frame_should_apply(&state, 1, 1, 2u, 1,
                                     NLOG_NR_FILE_H265));
    CHECK(nlog_nr_frame_should_apply(&state, 1, 1, 2u, 1,
                                     NLOG_NR_FILE_PRORES));
    CHECK(!nlog_nr_frame_should_apply(NULL, 1, 1, 2u, 1,
                                      NLOG_NR_FILE_H265));
    CHECK(!nlog_nr_frame_should_apply(&state, 0, 1, 2u, 1,
                                      NLOG_NR_FILE_H265));
    CHECK(!nlog_nr_frame_should_apply(&state, 1, 0, 2u, 1,
                                      NLOG_NR_FILE_H265));
    CHECK(!nlog_nr_frame_should_apply(&state, 1, 1, 0u, 1,
                                      NLOG_NR_FILE_H265));
    CHECK(!nlog_nr_frame_should_apply(&state, 1, 1, 1u, 1,
                                      NLOG_NR_FILE_H265));
    CHECK(!nlog_nr_frame_should_apply(&state, 1, 1, 3u, 1,
                                      NLOG_NR_FILE_H265));
    CHECK(!nlog_nr_frame_should_apply(&state, 1, 1, UINT32_MAX, 1,
                                      NLOG_NR_FILE_H265));

    CHECK(!nlog_nr_frame_should_apply(&state, 1, 1, 2u, 0,
                                      NLOG_NR_FILE_H265));
    for (uint32_t file_type = 0u; file_type <= 7u; ++file_type) {
        int expected = file_type == NLOG_NR_FILE_H265 ||
                       file_type == NLOG_NR_FILE_PRORES;
        CHECK(nlog_nr_frame_should_apply(&state, 1, 1, 2u, 1, file_type) ==
              expected);
    }
    CHECK(!nlog_nr_frame_should_apply(&state, 1, 1, 2u, 1, UINT32_MAX));

    state.master = 0u;
    CHECK(!nlog_nr_frame_should_apply(&state, 1, 1, 2u, 1,
                                      NLOG_NR_FILE_H265));
    state = make_state();
    state.allow_nlog_nr = 0u;
    CHECK(!nlog_nr_frame_should_apply(&state, 1, 1, 2u, 1,
                                      NLOG_NR_FILE_H265));
    state = make_state();
    state.log_type_selected = 1u;
    state.log_type = NLOG_NR_LOG_SLOG3;
    CHECK(!nlog_nr_frame_should_apply(&state, 1, 1, 2u, 1,
                                      NLOG_NR_FILE_H265));
    state.log_type = NLOG_NR_LOG_LOG3G10;
    CHECK(!nlog_nr_frame_should_apply(&state, 1, 1, 2u, 1,
                                      NLOG_NR_FILE_PRORES));
    state.log_type = NLOG_NR_LOG_NLOG;
    CHECK(nlog_nr_frame_should_apply(&state, 1, 1, 2u, 1,
                                     NLOG_NR_FILE_H265));

    result = nlog_nr_frame_result_for(NLOG_NR_TIER_OFF);
    CHECK(result.level == NLOG_NR_TIER_OFF && result.nr_enabled == 0u);
    result = nlog_nr_frame_result_for(NLOG_NR_TIER_LOW);
    CHECK(result.level == NLOG_NR_TIER_LOW && result.nr_enabled == 1u);
    result = nlog_nr_frame_result_for(NLOG_NR_TIER_NORMAL);
    CHECK(result.level == NLOG_NR_TIER_NORMAL && result.nr_enabled == 1u);
    result = nlog_nr_frame_result_for(NLOG_NR_TIER_HIGH);
    CHECK(result.level == NLOG_NR_TIER_HIGH && result.nr_enabled == 1u);
    result = nlog_nr_frame_result_for(NLOG_NR_TIER_COUNT);
    CHECK(result.level == NLOG_NR_TIER_OFF && result.nr_enabled == 0u);
    result = nlog_nr_frame_result_for(5u);
    CHECK(result.level == NLOG_NR_TIER_OFF && result.nr_enabled == 0u);
    result = nlog_nr_frame_result_for(UINT32_MAX);
    CHECK(result.level == NLOG_NR_TIER_OFF && result.nr_enabled == 0u);
}

static void test_apply_plan_and_write(void)
{
    nlog_nr_state state = make_state();
    nlog_nr_apply_plan plan;

    plan = nlog_nr_plan_apply(NULL, NLOG_NR_TIER_NORMAL, 0);
    CHECK(plan.result == NLOG_NR_ERR_ARGUMENT);
    CHECK(plan.read_current == 0u);
    CHECK(plan.tier == 0u);

    for (uint32_t tier = 0u; tier < NLOG_NR_TIER_COUNT; ++tier) {
        plan = nlog_nr_plan_apply(&state, tier, 0);
        CHECK(plan.result == NLOG_NR_OK);
        CHECK(plan.read_current == 1u);
        CHECK(plan.tier == tier);
    }

    plan = nlog_nr_plan_apply(&state, NLOG_NR_TIER_COUNT, 0);
    CHECK(plan.result == NLOG_NR_ERR_LEVEL);
    CHECK(plan.read_current == 0u);
    plan = nlog_nr_plan_apply(&state, UINT32_MAX, 0);
    CHECK(plan.result == NLOG_NR_ERR_LEVEL);

    /* Precondition order matches the runtime: level, active, then busy. */
    state.master = 0u;
    plan = nlog_nr_plan_apply(&state, NLOG_NR_TIER_COUNT, 1);
    CHECK(plan.result == NLOG_NR_ERR_LEVEL);
    plan = nlog_nr_plan_apply(&state, NLOG_NR_TIER_NORMAL, 1);
    CHECK(plan.result == NLOG_NR_ERR_INACTIVE);
    state.master = 1u;
    state.allow_nlog_nr = 0u;
    plan = nlog_nr_plan_apply(&state, NLOG_NR_TIER_NORMAL, 1);
    CHECK(plan.result == NLOG_NR_ERR_INACTIVE);

    state = make_state();
    state.log_type_selected = 1u;
    state.log_type = NLOG_NR_LOG_SLOG3;
    plan = nlog_nr_plan_apply(&state, NLOG_NR_TIER_NORMAL, 0);
    CHECK(plan.result == NLOG_NR_ERR_INACTIVE);
    state.log_type = NLOG_NR_LOG_LOG3G10;
    plan = nlog_nr_plan_apply(&state, NLOG_NR_TIER_NORMAL, 0);
    CHECK(plan.result == NLOG_NR_ERR_INACTIVE);
    state.log_type = NLOG_NR_LOG_NLOG;
    plan = nlog_nr_plan_apply(&state, NLOG_NR_TIER_NORMAL, 1);
    CHECK(plan.result == NLOG_NR_ERR_BUSY);
    CHECK(plan.read_current == 0u);
    plan = nlog_nr_plan_apply(&state, NLOG_NR_TIER_NORMAL, 0);
    CHECK(plan.result == NLOG_NR_OK);

    CHECK(nlog_nr_check_write(1, 1, NLOG_NR_TIER_NORMAL,
                              NLOG_NR_TIER_NORMAL) == NLOG_NR_OK);
    CHECK(nlog_nr_check_write(1, 1, 0u, 0u) == NLOG_NR_OK);
    CHECK(nlog_nr_check_write(0, 1, NLOG_NR_TIER_NORMAL,
                              NLOG_NR_TIER_NORMAL) == NLOG_NR_ERR_WRITE);
    CHECK(nlog_nr_check_write(0, 0, 0u, 0u) == NLOG_NR_ERR_WRITE);
    CHECK(nlog_nr_check_write(1, 0, NLOG_NR_TIER_NORMAL,
                              NLOG_NR_TIER_NORMAL) == NLOG_NR_ERR_READBACK);
    CHECK(nlog_nr_check_write(1, 1, NLOG_NR_TIER_LOW,
                              NLOG_NR_TIER_NORMAL) == NLOG_NR_ERR_READBACK);
    CHECK(nlog_nr_check_write(1, 1, UINT32_MAX, 0u) ==
          NLOG_NR_ERR_READBACK);

    CHECK(!nlog_nr_apply_rollback(NLOG_NR_OK));
    CHECK(!nlog_nr_apply_rollback(NLOG_NR_ERR_ARGUMENT));
    CHECK(!nlog_nr_apply_rollback(NLOG_NR_ERR_LEVEL));
    CHECK(!nlog_nr_apply_rollback(NLOG_NR_ERR_INACTIVE));
    CHECK(!nlog_nr_apply_rollback(NLOG_NR_ERR_BUSY));
    CHECK(nlog_nr_apply_rollback(NLOG_NR_ERR_WRITE));
    CHECK(nlog_nr_apply_rollback(NLOG_NR_ERR_READBACK));
    CHECK(nlog_nr_apply_rollback(NLOG_NR_ERR_SELECT));
}

static void test_commit_apply(void)
{
    nlog_nr_state state = make_state();
    nlog_nr_state pre_saved;

    state.nlog_nr = NLOG_NR_TIER_LOW;
    state.saved_valid = 0u;
    state.saved_level = 99u;
    nlog_nr_commit_apply(&state, NLOG_NR_TIER_LOW, NLOG_NR_TIER_NORMAL);
    CHECK(state.nlog_nr == NLOG_NR_TIER_NORMAL);
    CHECK(state.nlog_nr_selected == 1u);
    CHECK(state.saved_valid == 1u);
    CHECK(state.saved_level == NLOG_NR_TIER_LOW);

    /* Later changes keep the first captured pre-feature value. */
    nlog_nr_commit_apply(&state, NLOG_NR_TIER_NORMAL, NLOG_NR_TIER_HIGH);
    CHECK(state.nlog_nr == NLOG_NR_TIER_HIGH);
    CHECK(state.nlog_nr_selected == 1u);
    CHECK(state.saved_valid == 1u);
    CHECK(state.saved_level == NLOG_NR_TIER_LOW);
    nlog_nr_commit_apply(&state, NLOG_NR_TIER_HIGH, NLOG_NR_TIER_OFF);
    CHECK(state.nlog_nr == NLOG_NR_TIER_OFF);
    CHECK(state.nlog_nr_selected == 1u);
    CHECK(state.saved_valid == 1u);
    CHECK(state.saved_level == NLOG_NR_TIER_LOW);

    /* Invalid tiers and null state are rejected without mutation. */
    nlog_nr_commit_apply(&state, NLOG_NR_TIER_LOW, NLOG_NR_TIER_COUNT);
    CHECK(state.nlog_nr == NLOG_NR_TIER_OFF);
    CHECK(state.nlog_nr_selected == 1u);
    CHECK(state.saved_level == NLOG_NR_TIER_LOW);
    nlog_nr_commit_apply(&state, NLOG_NR_TIER_LOW, UINT32_MAX);
    CHECK(state.nlog_nr == NLOG_NR_TIER_OFF);
    nlog_nr_commit_apply(NULL, NLOG_NR_TIER_LOW, NLOG_NR_TIER_HIGH);

    pre_saved = make_state();
    pre_saved.saved_valid = 1u;
    pre_saved.saved_level = NLOG_NR_TIER_HIGH;
    nlog_nr_commit_apply(&pre_saved, NLOG_NR_TIER_LOW, NLOG_NR_TIER_NORMAL);
    CHECK(pre_saved.nlog_nr == NLOG_NR_TIER_NORMAL);
    CHECK(pre_saved.nlog_nr_selected == 1u);
    CHECK(pre_saved.saved_valid == 1u);
    CHECK(pre_saved.saved_level == NLOG_NR_TIER_HIGH);
}

static void test_restore(void)
{
    nlog_nr_state state = make_state();
    nlog_nr_restore_plan plan;

    plan = nlog_nr_plan_restore(NULL);
    CHECK(plan.result == NLOG_NR_ERR_ARGUMENT);
    CHECK(plan.needs_write == 0u);

    plan = nlog_nr_plan_restore(&state);
    CHECK(plan.result == NLOG_NR_OK);
    CHECK(plan.needs_write == 0u);
    CHECK(plan.level == 0u);

    state.saved_valid = 1u;
    state.saved_level = NLOG_NR_TIER_LOW;
    plan = nlog_nr_plan_restore(&state);
    CHECK(plan.result == NLOG_NR_OK);
    CHECK(plan.needs_write == 1u);
    CHECK(plan.level == NLOG_NR_TIER_LOW);
    state.saved_level = NLOG_NR_TIER_OFF;
    plan = nlog_nr_plan_restore(&state);
    CHECK(plan.needs_write == 1u);
    CHECK(plan.level == NLOG_NR_TIER_OFF);
    state.saved_level = NLOG_NR_TIER_HIGH;
    plan = nlog_nr_plan_restore(&state);
    CHECK(plan.needs_write == 1u);
    CHECK(plan.level == NLOG_NR_TIER_HIGH);

    state.saved_level = NLOG_NR_TIER_LOW;
    CHECK(nlog_nr_check_restore_write(NULL, 1, 1, NLOG_NR_TIER_LOW) ==
          NLOG_NR_ERR_ARGUMENT);
    CHECK(nlog_nr_check_restore_write(&state, 1, 1, NLOG_NR_TIER_LOW) ==
          NLOG_NR_OK);
    CHECK(nlog_nr_check_restore_write(&state, 0, 1, NLOG_NR_TIER_LOW) ==
          NLOG_NR_ERR_WRITE);
    CHECK(nlog_nr_check_restore_write(&state, 1, 0, NLOG_NR_TIER_LOW) ==
          NLOG_NR_ERR_READBACK);
    CHECK(nlog_nr_check_restore_write(&state, 1, 1, NLOG_NR_TIER_NORMAL) ==
          NLOG_NR_ERR_READBACK);
    state.saved_valid = 0u;
    CHECK(nlog_nr_check_restore_write(&state, 1, 1, NLOG_NR_TIER_LOW) ==
          NLOG_NR_ERR_ARGUMENT);

    state.saved_valid = 1u;
    state.saved_level = NLOG_NR_TIER_LOW;
    nlog_nr_commit_restore(NULL);
    nlog_nr_commit_restore(&state);
    CHECK(state.saved_valid == 0u);
    CHECK(state.saved_level == NLOG_NR_TIER_LOW);
    plan = nlog_nr_plan_restore(&state);
    CHECK(plan.result == NLOG_NR_OK && plan.needs_write == 0u);
}

static void test_selected_tier_and_seed(void)
{
    nlog_nr_state state = make_state();

    CHECK(nlog_nr_selected_tier(NULL) == NLOG_NR_TIER_OFF);
    CHECK(nlog_nr_selected_tier(&state) == NLOG_NR_TIER_OFF);
    state.nlog_nr_selected = 1u;
    for (uint32_t tier = 0u; tier < NLOG_NR_TIER_COUNT; ++tier) {
        state.nlog_nr = tier;
        CHECK(nlog_nr_selected_tier(&state) == tier);
    }
    state.nlog_nr = NLOG_NR_TIER_HIGH;
    state.master = 0u;
    CHECK(nlog_nr_selected_tier(&state) == NLOG_NR_TIER_OFF);
    state.master = 1u;
    state.allow_nlog_nr = 0u;
    CHECK(nlog_nr_selected_tier(&state) == NLOG_NR_TIER_OFF);
    state.allow_nlog_nr = 1u;
    state.nlog_nr = NLOG_NR_TIER_COUNT;
    CHECK(nlog_nr_selected_tier(&state) == NLOG_NR_TIER_OFF);
    state.nlog_nr = UINT32_MAX;
    CHECK(nlog_nr_selected_tier(&state) == NLOG_NR_TIER_OFF);

    state = make_state();
    state.nlog_nr_selected = 0u;
    state.nlog_nr = NLOG_NR_TIER_OFF;
    CHECK(!nlog_nr_seed_from_native(NULL, 1, NLOG_NR_TIER_LOW));
    CHECK(!nlog_nr_seed_from_native(&state, 0, NLOG_NR_TIER_LOW));
    CHECK(state.nlog_nr_selected == 0u && state.nlog_nr == NLOG_NR_TIER_OFF);
    CHECK(!nlog_nr_seed_from_native(&state, 1, NLOG_NR_TIER_COUNT));
    CHECK(state.nlog_nr_selected == 0u && state.nlog_nr == NLOG_NR_TIER_OFF);

    CHECK(nlog_nr_seed_from_native(&state, 1, NLOG_NR_TIER_LOW));
    CHECK(state.nlog_nr_selected == 1u);
    CHECK(state.nlog_nr == NLOG_NR_TIER_LOW);
    CHECK(nlog_nr_selected_tier(&state) == NLOG_NR_TIER_LOW);

    /* Seeding from the native Off value still marks the menu value selected. */
    state = make_state();
    CHECK(nlog_nr_seed_from_native(&state, 1, NLOG_NR_TIER_OFF));
    CHECK(state.nlog_nr_selected == 1u);
    CHECK(state.nlog_nr == NLOG_NR_TIER_OFF);

    /* Enabling unlocks reason 115 before any menu pick. */
    state = make_state();
    state.master = 0u;
    state.allow_nlog_nr = 0u;
    CHECK(nlog_nr_seed_from_native(&state, 1, NLOG_NR_TIER_LOW));
    state.master = 1u;
    state.allow_nlog_nr = 1u;
    CHECK(nlog_nr_r115_result(&state, NLOG_NR_TONE_H265,
                              NLOG_NR_STOCK_TONE_SHARED) == 0u);
    CHECK(nlog_nr_r115_result(&state, NLOG_NR_TONE_PRORES,
                              NLOG_NR_STOCK_TONE_SHARED) == 0u);
    CHECK(nlog_nr_r115_result(&state, NLOG_NR_TONE_OTHER,
                              NLOG_NR_STOCK_TONE_SHARED) ==
          NLOG_NR_STOCK_TONE_SHARED);
}

static void test_lifecycle(void)
{
    nlog_nr_state state = make_state();
    nlog_nr_apply_plan plan;
    nlog_nr_restore_plan restore;
    nlog_nr_frame_result frame;
    nlog_nr_result result;
    uint32_t native_level = NLOG_NR_TIER_LOW;

    /* First apply: read LOW, write NORMAL, verify, select, commit. */
    plan = nlog_nr_plan_apply(&state, NLOG_NR_TIER_NORMAL, 0);
    CHECK(plan.result == NLOG_NR_OK && plan.read_current == 1u);
    result = nlog_nr_check_write(1, 1, NLOG_NR_TIER_NORMAL, plan.tier);
    CHECK(result == NLOG_NR_OK);
    CHECK(!nlog_nr_apply_rollback(result));
    native_level = plan.tier;
    nlog_nr_commit_apply(&state, NLOG_NR_TIER_LOW, plan.tier);
    CHECK(state.nlog_nr == NLOG_NR_TIER_NORMAL);
    CHECK(state.nlog_nr_selected == 1u);
    CHECK(state.saved_valid == 1u);
    CHECK(state.saved_level == NLOG_NR_TIER_LOW);
    CHECK(nlog_nr_selected_tier(&state) == NLOG_NR_TIER_NORMAL);

    /* Second and third apply retain the original LOW backup. */
    plan = nlog_nr_plan_apply(&state, NLOG_NR_TIER_HIGH, 0);
    CHECK(plan.result == NLOG_NR_OK);
    result = nlog_nr_check_write(1, 1, NLOG_NR_TIER_HIGH, plan.tier);
    CHECK(result == NLOG_NR_OK);
    native_level = plan.tier;
    nlog_nr_commit_apply(&state, NLOG_NR_TIER_NORMAL, plan.tier);
    CHECK(native_level == NLOG_NR_TIER_HIGH);
    CHECK(state.nlog_nr == NLOG_NR_TIER_HIGH);
    CHECK(state.saved_level == NLOG_NR_TIER_LOW);

    plan = nlog_nr_plan_apply(&state, NLOG_NR_TIER_OFF, 0);
    CHECK(plan.result == NLOG_NR_OK);
    result = nlog_nr_check_write(1, 1, NLOG_NR_TIER_OFF, plan.tier);
    CHECK(result == NLOG_NR_OK);
    native_level = plan.tier;
    nlog_nr_commit_apply(&state, NLOG_NR_TIER_HIGH, plan.tier);
    CHECK(native_level == NLOG_NR_TIER_OFF);
    CHECK(state.nlog_nr == NLOG_NR_TIER_OFF);
    CHECK(state.saved_level == NLOG_NR_TIER_LOW);
    CHECK(nlog_nr_selected_tier(&state) == NLOG_NR_TIER_OFF);

    /* Armed but set to Off: frame writes zero/enabled=0, r115 still redirects. */
    CHECK(nlog_nr_frame_should_apply(&state, 1, 1, 2u, 1,
                                     NLOG_NR_FILE_H265));
    frame = nlog_nr_frame_result_for(native_level);
    CHECK(frame.level == NLOG_NR_TIER_OFF && frame.nr_enabled == 0u);
    CHECK(nlog_nr_r115_result(&state, NLOG_NR_TONE_H265,
                              NLOG_NR_STOCK_TONE_SHARED) == 0u);
    CHECK(nlog_nr_r115_result(&state, NLOG_NR_TONE_PRORES,
                              NLOG_NR_STOCK_TONE_SHARED) == 0u);

    /* Rollback paths leave committed state and backup untouched. */
    result = nlog_nr_check_write(0, 1, NLOG_NR_TIER_NORMAL,
                                 NLOG_NR_TIER_NORMAL);
    CHECK(result == NLOG_NR_ERR_WRITE && nlog_nr_apply_rollback(result));
    result = nlog_nr_check_write(1, 0, NLOG_NR_TIER_NORMAL,
                                 NLOG_NR_TIER_NORMAL);
    CHECK(result == NLOG_NR_ERR_READBACK && nlog_nr_apply_rollback(result));
    result = nlog_nr_check_write(1, 1, NLOG_NR_TIER_LOW,
                                 NLOG_NR_TIER_NORMAL);
    CHECK(result == NLOG_NR_ERR_READBACK && nlog_nr_apply_rollback(result));
    CHECK(nlog_nr_apply_rollback(NLOG_NR_ERR_SELECT));
    CHECK(state.nlog_nr == NLOG_NR_TIER_OFF);
    CHECK(state.saved_level == NLOG_NR_TIER_LOW);
    CHECK(state.saved_valid == 1u);

    /* Restore verifies readback; failure keeps the backup for retry. */
    restore = nlog_nr_plan_restore(&state);
    CHECK(restore.result == NLOG_NR_OK);
    CHECK(restore.needs_write == 1u);
    CHECK(restore.level == NLOG_NR_TIER_LOW);
    CHECK(nlog_nr_check_restore_write(&state, 0, 1, restore.level) ==
          NLOG_NR_ERR_WRITE);
    CHECK(nlog_nr_check_restore_write(&state, 1, 0, restore.level) ==
          NLOG_NR_ERR_READBACK);
    CHECK(nlog_nr_check_restore_write(&state, 1, 1, NLOG_NR_TIER_NORMAL) ==
          NLOG_NR_ERR_READBACK);
    CHECK(state.saved_valid == 1u);
    native_level = NLOG_NR_TIER_HIGH;
    CHECK(nlog_nr_check_restore_write(&state, 1, 1, restore.level) ==
          NLOG_NR_OK);
    native_level = restore.level;
    nlog_nr_commit_restore(&state);
    CHECK(native_level == NLOG_NR_TIER_LOW);
    CHECK(state.saved_valid == 0u);
    restore = nlog_nr_plan_restore(&state);
    CHECK(restore.result == NLOG_NR_OK && restore.needs_write == 0u);

    /* Disabling the feature returns every hook to stock pass-through. */
    state.allow_nlog_nr = 0u;
    CHECK(!nlog_nr_frame_should_apply(&state, 1, 1, 2u, 1,
                                      NLOG_NR_FILE_H265));
    CHECK(nlog_nr_r115_result(&state, NLOG_NR_TONE_H265,
                              NLOG_NR_STOCK_TONE_SHARED) ==
          NLOG_NR_STOCK_TONE_SHARED);
    CHECK(nlog_nr_selected_tier(&state) == NLOG_NR_TIER_OFF);
    plan = nlog_nr_plan_apply(&state, NLOG_NR_TIER_NORMAL, 0);
    CHECK(plan.result == NLOG_NR_ERR_INACTIVE);
}

int main(void)
{
    test_validity_and_log_effective();
    test_active();
    test_r115();
    test_frame_policy();
    test_apply_plan_and_write();
    test_commit_apply();
    test_restore();
    test_selected_tier_and_seed();
    test_lifecycle();
    printf("nlog_nr host tests: %lu/%lu passed\n",
           (unsigned long)(checks_run - checks_failed),
           (unsigned long)checks_run);
    return checks_failed ? 1 : 0;
}
