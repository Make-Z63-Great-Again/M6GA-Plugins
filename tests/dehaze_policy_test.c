#include "dehaze_policy.h"

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int total;
static int failed;

static void check_true(const char *name, int ok)
{
    ++total;
    if (ok) {
        printf("PASS %s\n", name);
        return;
    }
    ++failed;
    printf("FAIL %s\n", name);
}

static void check_u32(const char *name, uint32_t actual, uint32_t expected)
{
    ++total;
    if (actual == expected) {
        printf("PASS %s\n", name);
        return;
    }
    ++failed;
    printf("FAIL %s: got %" PRIu32 ", want %" PRIu32 "\n",
           name, actual, expected);
}

static void check_i32(const char *name, int actual, int expected)
{
    ++total;
    if (actual == expected) {
        printf("PASS %s\n", name);
        return;
    }
    ++failed;
    printf("FAIL %s: got %d, want %d\n", name, actual, expected);
}

static dehaze_state_t fresh_state(void)
{
    dehaze_state_t state;
    dehaze_reset(&state);
    return state;
}

static dehaze_arm_inputs_t arm_inputs(int available, dehaze_result_t result,
                                      int setting_ok, uint32_t current)
{
    dehaze_arm_inputs_t inputs;
    inputs.preimage_available = available;
    inputs.preimage_result = result;
    inputs.setting_preimage_ok = setting_ok;
    inputs.current_value = current;
    return inputs;
}

static void arm_success(dehaze_state_t *state, uint32_t original)
{
    dehaze_arm_inputs_t inputs =
        arm_inputs(1, DEHAZE_OK, 1, original);
    (void)dehaze_arm_prepare(state, &inputs);
    dehaze_arm_finish(state, DEHAZE_OK);
}

int main(void)
{
    dehaze_state_t state;
    dehaze_arm_inputs_t inputs;
    dehaze_menu_plan_t plan;
    dehaze_result_t result;
    int preimage = 0;
    int provider = 0;
    int error = 0;
    uint32_t strength = 0u;
    const char *route = NULL;

    check_true("constants: feature, route and setting key",
               strcmp(DEHAZE_FEATURE_ID, "dehaze") == 0 &&
               strcmp(DEHAZE_ROUTE_NAME, "picture_control") == 0 &&
               DEHAZE_PICTURE_CONTROL_KEY == UINT32_C(0x05000590));
    check_true("constants: strength levels",
               DEHAZE_STRENGTH_OFF == 0u &&
               DEHAZE_STRENGTH_LOW == 1u &&
               DEHAZE_STRENGTH_MEDIUM == 2u &&
               DEHAZE_STRENGTH_HIGH == 3u &&
               DEHAZE_STRENGTH_COUNT == 4u);
    check_true("constants: service bindings",
               strcmp(DEHAZE_BINDING, "z63.dehaze") == 0 &&
               strcmp(DEHAZE_GATE_BINDING, "z63.gate") == 0 &&
               strcmp(DEHAZE_MENU_BINDING, "z63.menu") == 0);
    check_true("ABI: result values match FxResult ordering",
               DEHAZE_OK == 0 && DEHAZE_ARGUMENT == 1 &&
               DEHAZE_STATE == 2 && DEHAZE_CAPABILITY == 3 &&
               DEHAZE_BUDGET == 4 && DEHAZE_BUSY == 5 &&
               DEHAZE_STALE == 6 && DEHAZE_TIMEOUT == 7 &&
               DEHAZE_IO == 8 && DEHAZE_BOUNDS == 9 &&
               DEHAZE_INTEGRITY == 10 && DEHAZE_CLOSE == 11 &&
               DEHAZE_EMPTY == 12 && DEHAZE_INTERRUPTED == 13);

    state = fresh_state();
    {
        dehaze_state_t initial = DEHAZE_STATE_INITIALIZER;
        check_true("state initializer matches fresh reset",
                   initial.preimage_checked == 0 &&
                   initial.preimage_ok == 0 &&
                   initial.setting_preimage_ok == 0 &&
                   initial.original_value == 0u &&
                   initial.applied_value == 0u &&
                   initial.strength == DEHAZE_STRENGTH_OFF &&
                   initial.active == 0 &&
                   initial.last_error == DEHAZE_CAPABILITY &&
                   state.preimage_checked == 0 &&
                   state.preimage_ok == 0 &&
                   state.setting_preimage_ok == 0 &&
                   state.original_value == 0u &&
                   state.applied_value == 0u &&
                   state.strength == DEHAZE_STRENGTH_OFF &&
                   state.active == 0 &&
                   state.last_error == DEHAZE_CAPABILITY);
    }

    arm_success(&state, 2u);
    dehaze_select_finish(&state, DEHAZE_STRENGTH_HIGH, DEHAZE_OK);
    dehaze_reset(&state);
    check_true("reset restores closed defaults after active use",
               state.preimage_checked == 0 && state.preimage_ok == 0 &&
               state.setting_preimage_ok == 0 &&
               state.original_value == 0u && state.applied_value == 0u &&
               state.strength == DEHAZE_STRENGTH_OFF &&
               state.active == 0 && state.last_error == DEHAZE_CAPABILITY);

    dehaze_reset(NULL);
    check_true("reset accepts null state safely", 1);

    check_true("selector maps low/medium/high identity",
               dehaze_selector_value(DEHAZE_STRENGTH_LOW) == 1u &&
               dehaze_selector_value(DEHAZE_STRENGTH_MEDIUM) == 2u &&
               dehaze_selector_value(DEHAZE_STRENGTH_HIGH) == 3u);

    state = fresh_state();
    state.strength = DEHAZE_STRENGTH_HIGH;
    check_u32("strength of inactive state is off",
              dehaze_strength_of(&state), DEHAZE_STRENGTH_OFF);
    state.active = 1;
    check_u32("strength of active state reports level",
              dehaze_strength_of(&state), DEHAZE_STRENGTH_HIGH);
    check_u32("strength of null state is off",
              dehaze_strength_of(NULL), DEHAZE_STRENGTH_OFF);

    check_i32("verify write success",
              (int)dehaze_verify_write(1u, 2u, 2u), DEHAZE_OK);
    check_i32("verify write setter zero is IO",
              (int)dehaze_verify_write(0u, 2u, 2u), DEHAZE_IO);
    check_i32("verify write setter non-one is IO",
              (int)dehaze_verify_write(2u, 2u, 2u), DEHAZE_IO);
    check_i32("verify write mismatch is integrity",
              (int)dehaze_verify_write(1u, 1u, 2u), DEHAZE_INTEGRITY);
    check_i32("verify write prioritizes setter failure over readback",
              (int)dehaze_verify_write(0u, 1u, 2u), DEHAZE_IO);

    check_i32("allowed requires port and gate",
              dehaze_allowed(1, 1), 1);
    check_i32("allowed rejects null port",
              dehaze_allowed(0, 1), 0);
    check_i32("allowed rejects closed gate",
              dehaze_allowed(1, 0), 0);
    check_i32("allowed rejects both missing",
              dehaze_allowed(0, 0), 0);
    check_i32("allowed normalizes truthy flags",
              dehaze_allowed(7, 9), 1);

    state = fresh_state();
    check_true("fresh state has unknown preimage and fixed route",
               dehaze_preimage_status(&state) == 0 &&
               dehaze_preimage_status(NULL) == 0 &&
               strcmp(dehaze_route(), "picture_control") == 0);

    inputs = arm_inputs(1, DEHAZE_OK, 1, 0u);
    check_i32("arm prepare rejects null state",
              (int)dehaze_arm_prepare(NULL, &inputs), DEHAZE_ARGUMENT);
    state = fresh_state();
    check_i32("arm prepare rejects null inputs",
              (int)dehaze_arm_prepare(&state, NULL), DEHAZE_ARGUMENT);

    state = fresh_state();
    state.last_error = DEHAZE_OK;
    inputs = arm_inputs(0, DEHAZE_OK, 0, 9u);
    result = dehaze_arm_prepare(&state, &inputs);
    check_true("arm missing preimage hook returns capability",
               result == DEHAZE_CAPABILITY &&
               state.preimage_checked == 1 && state.preimage_ok == 0 &&
               dehaze_preimage_status(&state) == -1 &&
               state.last_error == DEHAZE_CAPABILITY &&
               state.setting_preimage_ok == 0 && state.active == 0);

    state = fresh_state();
    inputs = arm_inputs(1, DEHAZE_INTEGRITY, 0, 9u);
    result = dehaze_arm_prepare(&state, &inputs);
    check_true("arm window preimage mismatch reports integrity",
               result == DEHAZE_INTEGRITY &&
               state.preimage_checked == 1 && state.preimage_ok == 0 &&
               state.last_error == DEHAZE_INTEGRITY &&
               state.original_value == 0u);

    state = fresh_state();
    inputs = arm_inputs(1, DEHAZE_STALE, 1, 0u);
    result = dehaze_arm_prepare(&state, &inputs);
    check_true("arm propagates non-integrity preimage result",
               result == DEHAZE_STALE &&
               state.last_error == DEHAZE_STALE &&
               state.preimage_checked == 1 && state.preimage_ok == 0);

    state = fresh_state();
    state.setting_preimage_ok = 1;
    inputs = arm_inputs(1, DEHAZE_INTEGRITY, 0, 1u);
    result = dehaze_arm_prepare(&state, &inputs);
    check_true("arm checks window preimage before setter preimage",
               result == DEHAZE_INTEGRITY &&
               state.preimage_checked == 1 && state.preimage_ok == 0 &&
               state.setting_preimage_ok == 1 &&
               state.last_error == DEHAZE_INTEGRITY);

    state = fresh_state();
    inputs = arm_inputs(1, DEHAZE_OK, 0, 2u);
    result = dehaze_arm_prepare(&state, &inputs);
    check_true("arm setter preimage mismatch reports integrity",
               result == DEHAZE_INTEGRITY &&
               state.preimage_checked == 1 && state.preimage_ok == 1 &&
               dehaze_preimage_status(&state) == 1 &&
               state.setting_preimage_ok == 0 &&
               state.last_error == DEHAZE_INTEGRITY &&
               state.original_value == 0u && state.active == 0);

    state = fresh_state();
    inputs = arm_inputs(1, DEHAZE_OK, 1, DEHAZE_STRENGTH_COUNT);
    result = dehaze_arm_prepare(&state, &inputs);
    check_true("arm rejects current value at count",
               result == DEHAZE_STATE &&
               state.preimage_checked == 1 && state.preimage_ok == 1 &&
               state.setting_preimage_ok == 1 &&
               state.last_error == DEHAZE_STATE &&
               state.original_value == 0u && state.active == 0);

    state = fresh_state();
    inputs = arm_inputs(1, DEHAZE_OK, 1, UINT32_MAX);
    result = dehaze_arm_prepare(&state, &inputs);
    check_true("arm rejects UINT32_MAX current value",
               result == DEHAZE_STATE &&
               state.last_error == DEHAZE_STATE &&
               state.original_value == 0u);

    state = fresh_state();
    state.last_error = DEHAZE_BUSY;
    inputs = arm_inputs(1, DEHAZE_OK, 1, 3u);
    result = dehaze_arm_prepare(&state, &inputs);
    check_true("arm prepare saves original and plans low before commit",
               result == DEHAZE_OK &&
               state.preimage_checked == 1 && state.preimage_ok == 1 &&
               state.setting_preimage_ok == 1 &&
               state.original_value == 3u &&
               state.applied_value == DEHAZE_STRENGTH_LOW &&
               state.strength == DEHAZE_STRENGTH_LOW &&
               state.active == 0 &&
               state.last_error == DEHAZE_BUSY);

    dehaze_arm_finish(&state, DEHAZE_OK);
    check_true("arm finish success activates low and clears error",
               state.active == 1 &&
               state.strength == DEHAZE_STRENGTH_LOW &&
               state.applied_value == DEHAZE_STRENGTH_LOW &&
               state.original_value == 3u &&
               state.last_error == DEHAZE_OK &&
               dehaze_strength_of(&state) == DEHAZE_STRENGTH_LOW);

    state = fresh_state();
    inputs = arm_inputs(1, DEHAZE_OK, 1, 2u);
    (void)dehaze_arm_prepare(&state, &inputs);
    dehaze_arm_finish(&state, DEHAZE_INTEGRITY);
    check_true("arm finish integrity keeps inactive and restores applied",
               state.active == 0 &&
               state.strength == DEHAZE_STRENGTH_OFF &&
               state.applied_value == 2u &&
               state.original_value == 2u &&
               state.last_error == DEHAZE_INTEGRITY &&
               dehaze_strength_of(&state) == DEHAZE_STRENGTH_OFF);

    state = fresh_state();
    inputs = arm_inputs(1, DEHAZE_OK, 1, 0u);
    (void)dehaze_arm_prepare(&state, &inputs);
    dehaze_arm_finish(&state, DEHAZE_IO);
    check_true("arm finish IO keeps inactive and records IO",
               state.active == 0 &&
               state.strength == DEHAZE_STRENGTH_OFF &&
               state.applied_value == 0u &&
               state.last_error == DEHAZE_IO);

    check_i32("select rejects null state",
              (int)dehaze_select_check(NULL, 1, DEHAZE_STRENGTH_MEDIUM, 1),
              DEHAZE_STATE);

    state = fresh_state();
    arm_success(&state, 0u);
    state.last_error = DEHAZE_BUSY;
    result = dehaze_select_check(&state, 0, DEHAZE_STRENGTH_MEDIUM, 1);
    check_true("select invalid port returns state without error change",
               result == DEHAZE_STATE &&
               state.last_error == DEHAZE_BUSY &&
               state.strength == DEHAZE_STRENGTH_LOW);

    state = fresh_state();
    state.last_error = DEHAZE_BUSY;
    result = dehaze_select_check(&state, 1, DEHAZE_STRENGTH_MEDIUM, 1);
    check_true("select inactive returns state without error change",
               result == DEHAZE_STATE &&
               state.last_error == DEHAZE_BUSY &&
               state.active == 0);

    state = fresh_state();
    arm_success(&state, 0u);
    state.last_error = DEHAZE_BUSY;
    result = dehaze_select_check(&state, 1, DEHAZE_STRENGTH_OFF, 1);
    check_true("select rejects off strength without error change",
               result == DEHAZE_STATE &&
               state.last_error == DEHAZE_BUSY &&
               state.strength == DEHAZE_STRENGTH_LOW);

    result = dehaze_select_check(&state, 1, DEHAZE_STRENGTH_COUNT, 1);
    check_true("select rejects count strength without error change",
               result == DEHAZE_STATE &&
               state.last_error == DEHAZE_BUSY &&
               state.strength == DEHAZE_STRENGTH_LOW);

    result = dehaze_select_check(&state, 1, UINT32_MAX, 1);
    check_true("select rejects UINT32_MAX without error change",
               result == DEHAZE_STATE &&
               state.last_error == DEHAZE_BUSY &&
               state.strength == DEHAZE_STRENGTH_LOW);

    state = fresh_state();
    arm_success(&state, 0u);
    state.setting_preimage_ok = 0;
    result = dehaze_select_check(&state, 1, DEHAZE_STRENGTH_MEDIUM, 1);
    check_true("select stored setter preimage failure returns integrity",
               result == DEHAZE_INTEGRITY &&
               state.last_error == DEHAZE_INTEGRITY &&
               state.strength == DEHAZE_STRENGTH_LOW);

    state = fresh_state();
    arm_success(&state, 0u);
    result = dehaze_select_check(&state, 1, DEHAZE_STRENGTH_MEDIUM, 0);
    check_true("select live setter preimage failure returns integrity",
               result == DEHAZE_INTEGRITY &&
               state.last_error == DEHAZE_INTEGRITY &&
               state.strength == DEHAZE_STRENGTH_LOW);

    state = fresh_state();
    arm_success(&state, 0u);
    state.last_error = DEHAZE_BUSY;
    result = dehaze_select_check(&state, 1, DEHAZE_STRENGTH_MEDIUM, 1);
    check_true("select check success leaves state for commit",
               result == DEHAZE_OK &&
               state.last_error == DEHAZE_BUSY &&
               state.strength == DEHAZE_STRENGTH_LOW &&
               state.applied_value == DEHAZE_STRENGTH_LOW);

    dehaze_select_finish(&state, DEHAZE_STRENGTH_MEDIUM, DEHAZE_OK);
    check_true("select finish success updates medium",
               state.active == 1 &&
               state.strength == DEHAZE_STRENGTH_MEDIUM &&
               state.applied_value == DEHAZE_STRENGTH_MEDIUM &&
               state.original_value == 0u &&
               state.last_error == DEHAZE_OK);

    dehaze_select_finish(&state, DEHAZE_STRENGTH_HIGH, DEHAZE_OK);
    check_true("select finish success updates high",
               state.strength == DEHAZE_STRENGTH_HIGH &&
               state.applied_value == DEHAZE_STRENGTH_HIGH &&
               state.last_error == DEHAZE_OK);

    state = fresh_state();
    arm_success(&state, 0u);
    dehaze_select_finish(&state, DEHAZE_STRENGTH_HIGH, DEHAZE_IO);
    check_true("select finish IO keeps previous low",
               state.active == 1 &&
               state.strength == DEHAZE_STRENGTH_LOW &&
               state.applied_value == DEHAZE_STRENGTH_LOW &&
               state.last_error == DEHAZE_IO);

    state = fresh_state();
    arm_success(&state, 0u);
    dehaze_select_finish(&state, DEHAZE_STRENGTH_MEDIUM, DEHAZE_OK);
    dehaze_select_finish(&state, DEHAZE_STRENGTH_HIGH, DEHAZE_INTEGRITY);
    check_true("select finish integrity keeps previous medium",
               state.active == 1 &&
               state.strength == DEHAZE_STRENGTH_MEDIUM &&
               state.applied_value == DEHAZE_STRENGTH_MEDIUM &&
               state.last_error == DEHAZE_INTEGRITY);

    state = fresh_state();
    state.last_error = DEHAZE_BUSY;
    dehaze_select_finish(&state, DEHAZE_STRENGTH_HIGH, DEHAZE_OK);
    check_true("select finish ignores inactive success",
               state.active == 0 &&
               state.strength == DEHAZE_STRENGTH_OFF &&
               state.last_error == DEHAZE_BUSY);

    arm_success(&state, 0u);
    state.last_error = DEHAZE_BUSY;
    dehaze_select_finish(&state, DEHAZE_STRENGTH_OFF, DEHAZE_OK);
    dehaze_select_finish(&state, DEHAZE_STRENGTH_COUNT, DEHAZE_OK);
    check_true("select finish ignores invalid strength success",
               state.strength == DEHAZE_STRENGTH_LOW &&
               state.applied_value == DEHAZE_STRENGTH_LOW &&
               state.last_error == DEHAZE_BUSY);

    state = fresh_state();
    state.last_error = DEHAZE_BUSY;
    dehaze_select_finish(&state, DEHAZE_STRENGTH_MEDIUM, DEHAZE_IO);
    check_true("select finish failure on inactive is no-op",
               state.active == 0 &&
               state.strength == DEHAZE_STRENGTH_OFF &&
               state.last_error == DEHAZE_BUSY);

    check_i32("rollback rejects null state",
              (int)dehaze_rollback_check(NULL, 1, 1), DEHAZE_ARGUMENT);

    state = fresh_state();
    state.last_error = DEHAZE_BUSY;
    result = dehaze_rollback_check(&state, 0, 1);
    check_true("rollback invalid port inactive returns argument",
               result == DEHAZE_ARGUMENT &&
               state.last_error == DEHAZE_BUSY);

    state = fresh_state();
    arm_success(&state, 0u);
    state.last_error = DEHAZE_BUSY;
    result = dehaze_rollback_check(&state, 0, 1);
    check_true("rollback invalid port active returns argument",
               result == DEHAZE_ARGUMENT &&
               state.last_error == DEHAZE_BUSY &&
               state.active == 1);

    state = fresh_state();
    state.last_error = DEHAZE_BUSY;
    result = dehaze_rollback_check(&state, 1, 0);
    check_true("rollback inactive succeeds without preimage or error change",
               result == DEHAZE_OK &&
               state.last_error == DEHAZE_BUSY &&
               state.active == 0);
    dehaze_rollback_finish(&state, DEHAZE_IO);
    check_true("rollback finish inactive preserves error",
               state.last_error == DEHAZE_BUSY &&
               state.active == 0 &&
               state.strength == DEHAZE_STRENGTH_OFF);

    state = fresh_state();
    arm_success(&state, 0u);
    state.setting_preimage_ok = 0;
    result = dehaze_rollback_check(&state, 1, 1);
    check_true("rollback stored setter preimage failure returns integrity",
               result == DEHAZE_INTEGRITY &&
               state.last_error == DEHAZE_INTEGRITY &&
               state.active == 1 &&
               state.strength == DEHAZE_STRENGTH_LOW);

    state = fresh_state();
    arm_success(&state, 0u);
    result = dehaze_rollback_check(&state, 1, 0);
    check_true("rollback live setter preimage failure returns integrity",
               result == DEHAZE_INTEGRITY &&
               state.last_error == DEHAZE_INTEGRITY &&
               state.active == 1 &&
               state.strength == DEHAZE_STRENGTH_LOW);

    state = fresh_state();
    arm_success(&state, 2u);
    state.last_error = DEHAZE_BUSY;
    result = dehaze_rollback_check(&state, 1, 1);
    check_true("rollback check success leaves state for commit",
               result == DEHAZE_OK &&
               state.active == 1 &&
               state.strength == DEHAZE_STRENGTH_LOW &&
               state.last_error == DEHAZE_BUSY);

    dehaze_rollback_finish(&state, DEHAZE_IO);
    check_true("rollback finish IO keeps active for retry",
               state.active == 1 &&
               state.strength == DEHAZE_STRENGTH_LOW &&
               state.applied_value == DEHAZE_STRENGTH_LOW &&
               state.original_value == 2u &&
               state.last_error == DEHAZE_IO);

    result = dehaze_rollback_check(&state, 1, 1);
    dehaze_rollback_finish(&state, DEHAZE_OK);
    check_true("rollback retry succeeds and clears active",
               result == DEHAZE_OK &&
               state.active == 0 &&
               state.strength == DEHAZE_STRENGTH_OFF &&
               state.applied_value == 2u &&
               state.original_value == 2u &&
               state.last_error == DEHAZE_OK &&
               dehaze_strength_of(&state) == DEHAZE_STRENGTH_OFF);

    state = fresh_state();
    arm_success(&state, 3u);
    dehaze_select_finish(&state, DEHAZE_STRENGTH_HIGH, DEHAZE_OK);
    dehaze_rollback_finish(&state, DEHAZE_INTEGRITY);
    check_true("rollback finish integrity keeps high active",
               state.active == 1 &&
               state.strength == DEHAZE_STRENGTH_HIGH &&
               state.applied_value == DEHAZE_STRENGTH_HIGH &&
               state.last_error == DEHAZE_INTEGRITY);
    dehaze_rollback_finish(&state, DEHAZE_OK);
    check_true("rollback restores original high selector and disables",
               state.active == 0 &&
               state.strength == DEHAZE_STRENGTH_OFF &&
               state.applied_value == 3u &&
               state.original_value == 3u &&
               state.last_error == DEHAZE_OK);

    state = fresh_state();
    dehaze_diag(&state, &preimage, &provider, &error, &strength, &route);
    check_true("diag fresh defaults",
               preimage == 0 && provider == 0 &&
               error == (int)DEHAZE_CAPABILITY &&
               strength == DEHAZE_STRENGTH_OFF &&
               route != NULL && strcmp(route, "picture_control") == 0);

    inputs = arm_inputs(1, DEHAZE_OK, 1, 2u);
    (void)dehaze_arm_prepare(&state, &inputs);
    dehaze_arm_finish(&state, DEHAZE_OK);
    dehaze_diag(&state, &preimage, &provider, &error, &strength, &route);
    check_true("diag armed state reports preimage pass and low",
               preimage == 1 && provider == 1 && error == 0 &&
               strength == DEHAZE_STRENGTH_LOW &&
               route != NULL && strcmp(route, "picture_control") == 0);

    result = dehaze_select_check(&state, 1, DEHAZE_STRENGTH_HIGH, 1);
    check_i32("lifecycle: select high check passes",
              (int)result, DEHAZE_OK);
    dehaze_select_finish(&state, DEHAZE_STRENGTH_HIGH, result);
    dehaze_diag(&state, &preimage, &provider, &error, &strength, &route);
    check_true("diag selected high reports strength high",
               preimage == 1 && provider == 1 && error == 0 &&
               strength == DEHAZE_STRENGTH_HIGH);

    result = dehaze_rollback_check(&state, 1, 1);
    check_i32("lifecycle: rollback check passes",
              (int)result, DEHAZE_OK);
    dehaze_rollback_finish(&state, result);
    dehaze_diag(&state, &preimage, &provider, &error, &strength, &route);
    check_true("diag after rollback disables and keeps preimage pass",
               preimage == 1 && provider == 0 && error == 0 &&
               strength == DEHAZE_STRENGTH_OFF &&
               route != NULL && strcmp(route, "picture_control") == 0);

    preimage = 77;
    provider = 77;
    error = 77;
    strength = 77u;
    route = NULL;
    dehaze_diag(NULL, &preimage, &provider, &error, &strength, &route);
    check_true("diag null state uses closed defaults",
               preimage == 0 && provider == 0 &&
               error == (int)DEHAZE_CAPABILITY &&
               strength == DEHAZE_STRENGTH_OFF &&
               route != NULL && strcmp(route, "picture_control") == 0);

    {
        int only_error = 42;
        dehaze_diag(&state, NULL, NULL, &only_error, NULL, NULL);
        check_i32("diag supports partial output pointers",
                  only_error, (int)state.last_error);
    }

    state = fresh_state();
    inputs = arm_inputs(1, DEHAZE_INTEGRITY, 0, 0u);
    (void)dehaze_arm_prepare(&state, &inputs);
    dehaze_diag(&state, &preimage, &provider, &error, &strength, &route);
    check_true("diag preimage failure reports minus one and error",
               preimage == -1 && provider == 0 &&
               error == (int)DEHAZE_INTEGRITY &&
               strength == DEHAZE_STRENGTH_OFF);

    {
        dehaze_state_t a = fresh_state();
        dehaze_state_t b = fresh_state();
        arm_success(&a, 0u);
        arm_success(&b, 3u);
        dehaze_select_finish(&a, DEHAZE_STRENGTH_HIGH, DEHAZE_OK);
        check_true("policy state is caller-owned per instance",
                   a.active == 1 &&
                   a.strength == DEHAZE_STRENGTH_HIGH &&
                   a.original_value == 0u &&
                   b.active == 1 &&
                   b.strength == DEHAZE_STRENGTH_LOW &&
                   b.original_value == 3u);
    }

    plan = dehaze_menu_plan(0, DEHAZE_STRENGTH_HIGH);
    check_true("menu disabled plan enables feature",
               plan.action == DEHAZE_MENU_ENABLE_FEATURE &&
               plan.strength == DEHAZE_STRENGTH_OFF);

    plan = dehaze_menu_plan(1, DEHAZE_STRENGTH_OFF);
    check_true("menu enabled off selects low",
               plan.action == DEHAZE_MENU_SELECT_STRENGTH &&
               plan.strength == DEHAZE_STRENGTH_LOW);

    plan = dehaze_menu_plan(1, DEHAZE_STRENGTH_LOW);
    check_true("menu enabled low selects medium",
               plan.action == DEHAZE_MENU_SELECT_STRENGTH &&
               plan.strength == DEHAZE_STRENGTH_MEDIUM);

    plan = dehaze_menu_plan(1, DEHAZE_STRENGTH_MEDIUM);
    check_true("menu enabled medium selects high",
               plan.action == DEHAZE_MENU_SELECT_STRENGTH &&
               plan.strength == DEHAZE_STRENGTH_HIGH);

    plan = dehaze_menu_plan(1, DEHAZE_STRENGTH_HIGH);
    check_true("menu enabled high disables feature",
               plan.action == DEHAZE_MENU_DISABLE_FEATURE &&
               plan.strength == DEHAZE_STRENGTH_OFF);

    plan = dehaze_menu_plan(1, DEHAZE_STRENGTH_COUNT);
    check_true("menu enabled out-of-range disables feature",
               plan.action == DEHAZE_MENU_DISABLE_FEATURE &&
               plan.strength == DEHAZE_STRENGTH_OFF);

    plan = dehaze_menu_plan(1, UINT32_MAX);
    check_true("menu enabled UINT32_MAX disables feature",
               plan.action == DEHAZE_MENU_DISABLE_FEATURE &&
               plan.strength == DEHAZE_STRENGTH_OFF);

    check_true("menu strength keeps valid enabled levels",
               dehaze_menu_strength(1, DEHAZE_STRENGTH_OFF) ==
                   DEHAZE_STRENGTH_OFF &&
               dehaze_menu_strength(1, DEHAZE_STRENGTH_LOW) ==
                   DEHAZE_STRENGTH_LOW &&
               dehaze_menu_strength(1, DEHAZE_STRENGTH_MEDIUM) ==
                   DEHAZE_STRENGTH_MEDIUM &&
               dehaze_menu_strength(1, DEHAZE_STRENGTH_HIGH) ==
                   DEHAZE_STRENGTH_HIGH);

    check_true("menu strength clamps disabled and out-of-range to off",
               dehaze_menu_strength(0, DEHAZE_STRENGTH_HIGH) ==
                   DEHAZE_STRENGTH_OFF &&
               dehaze_menu_strength(1, DEHAZE_STRENGTH_COUNT) ==
                   DEHAZE_STRENGTH_OFF &&
               dehaze_menu_strength(1, UINT32_MAX) ==
                   DEHAZE_STRENGTH_OFF);

    printf("SUMMARY %d/%d passed\n", total - failed, total);
    return failed == 0 ? 0 : 1;
}
