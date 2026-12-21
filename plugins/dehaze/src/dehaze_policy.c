#include "dehaze_policy.h"

void dehaze_reset(dehaze_state_t *state)
{
    if (!state)
        return;
    state->preimage_checked = 0;
    state->preimage_ok = 0;
    state->setting_preimage_ok = 0;
    state->original_value = 0u;
    state->applied_value = 0u;
    state->strength = DEHAZE_STRENGTH_OFF;
    state->active = 0;
    state->last_error = DEHAZE_CAPABILITY;
}

uint32_t dehaze_selector_value(uint32_t strength)
{
    return strength;
}

dehaze_result_t dehaze_verify_write(uint32_t set_result, uint32_t readback,
                                    uint32_t expected)
{
    if (set_result != 1u)
        return DEHAZE_IO;
    return readback == expected ? DEHAZE_OK : DEHAZE_INTEGRITY;
}

int dehaze_allowed(int port_valid, int gate_allowed)
{
    return port_valid && gate_allowed ? 1 : 0;
}

const char *dehaze_route(void)
{
    return DEHAZE_ROUTE_NAME;
}

int dehaze_preimage_status(const dehaze_state_t *state)
{
    if (!state || !state->preimage_checked)
        return 0;
    return state->preimage_ok ? 1 : -1;
}

uint32_t dehaze_strength_of(const dehaze_state_t *state)
{
    return state && state->active ? state->strength : DEHAZE_STRENGTH_OFF;
}

dehaze_result_t dehaze_arm_prepare(dehaze_state_t *state,
                                   const dehaze_arm_inputs_t *inputs)
{
    if (!state || !inputs)
        return DEHAZE_ARGUMENT;
    if (!inputs->preimage_available) {
        state->preimage_checked = 1;
        state->preimage_ok = 0;
        state->last_error = DEHAZE_CAPABILITY;
        return DEHAZE_CAPABILITY;
    }
    state->preimage_checked = 1;
    state->preimage_ok = inputs->preimage_result == DEHAZE_OK ? 1 : 0;
    if (inputs->preimage_result != DEHAZE_OK) {
        state->last_error = inputs->preimage_result;
        return inputs->preimage_result;
    }
    state->setting_preimage_ok = inputs->setting_preimage_ok ? 1 : 0;
    if (!state->setting_preimage_ok) {
        state->last_error = DEHAZE_INTEGRITY;
        return DEHAZE_INTEGRITY;
    }
    if (inputs->current_value >= DEHAZE_STRENGTH_COUNT) {
        state->last_error = DEHAZE_STATE;
        return DEHAZE_STATE;
    }
    state->original_value = inputs->current_value;
    state->strength = DEHAZE_STRENGTH_LOW;
    state->applied_value = dehaze_selector_value(DEHAZE_STRENGTH_LOW);
    return DEHAZE_OK;
}

void dehaze_arm_finish(dehaze_state_t *state, dehaze_result_t write_result)
{
    if (!state)
        return;
    if (write_result == DEHAZE_OK) {
        state->applied_value = dehaze_selector_value(DEHAZE_STRENGTH_LOW);
        state->strength = DEHAZE_STRENGTH_LOW;
        state->active = 1;
        state->last_error = DEHAZE_OK;
        return;
    }
    state->applied_value = state->original_value;
    state->strength = DEHAZE_STRENGTH_OFF;
    state->last_error = write_result;
}

dehaze_result_t dehaze_select_check(dehaze_state_t *state, int port_valid,
                                    uint32_t strength,
                                    int setting_preimage_ok)
{
    if (!state || !port_valid || !state->active ||
        strength < DEHAZE_STRENGTH_LOW ||
        strength >= DEHAZE_STRENGTH_COUNT)
        return DEHAZE_STATE;
    if (!state->setting_preimage_ok || !setting_preimage_ok) {
        state->last_error = DEHAZE_INTEGRITY;
        return DEHAZE_INTEGRITY;
    }
    return DEHAZE_OK;
}

void dehaze_select_finish(dehaze_state_t *state, uint32_t strength,
                          dehaze_result_t write_result)
{
    if (!state)
        return;
    if (write_result != DEHAZE_OK) {
        if (state->active)
            state->last_error = write_result;
        return;
    }
    if (!state->active || strength < DEHAZE_STRENGTH_LOW ||
        strength >= DEHAZE_STRENGTH_COUNT)
        return;
    state->applied_value = dehaze_selector_value(strength);
    state->strength = strength;
    state->last_error = DEHAZE_OK;
}

dehaze_result_t dehaze_rollback_check(dehaze_state_t *state, int port_valid,
                                      int setting_preimage_ok)
{
    if (!state || !port_valid)
        return DEHAZE_ARGUMENT;
    if (!state->active)
        return DEHAZE_OK;
    if (!state->setting_preimage_ok || !setting_preimage_ok) {
        state->last_error = DEHAZE_INTEGRITY;
        return DEHAZE_INTEGRITY;
    }
    return DEHAZE_OK;
}

void dehaze_rollback_finish(dehaze_state_t *state,
                            dehaze_result_t write_result)
{
    if (!state || !state->active)
        return;
    if (write_result != DEHAZE_OK) {
        state->last_error = write_result;
        return;
    }
    state->applied_value = state->original_value;
    state->strength = DEHAZE_STRENGTH_OFF;
    state->active = 0;
    state->last_error = DEHAZE_OK;
}

dehaze_menu_plan_t dehaze_menu_plan(int feature_enabled,
                                    uint32_t current_strength)
{
    dehaze_menu_plan_t plan;
    plan.action = DEHAZE_MENU_DISABLE_FEATURE;
    plan.strength = DEHAZE_STRENGTH_OFF;
    if (!feature_enabled) {
        plan.action = DEHAZE_MENU_ENABLE_FEATURE;
        return plan;
    }
    if (current_strength < DEHAZE_STRENGTH_HIGH) {
        plan.action = DEHAZE_MENU_SELECT_STRENGTH;
        plan.strength = current_strength + 1u;
    }
    return plan;
}

uint32_t dehaze_menu_strength(int feature_enabled, uint32_t current_strength)
{
    if (!feature_enabled || current_strength >= DEHAZE_STRENGTH_COUNT)
        return DEHAZE_STRENGTH_OFF;
    return current_strength;
}

void dehaze_diag(const dehaze_state_t *state, int *preimage, int *provider,
                 int *error, uint32_t *strength, const char **route)
{
    if (!state) {
        if (preimage)
            *preimage = 0;
        if (provider)
            *provider = 0;
        if (error)
            *error = (int)DEHAZE_CAPABILITY;
        if (strength)
            *strength = DEHAZE_STRENGTH_OFF;
        if (route)
            *route = dehaze_route();
        return;
    }
    if (preimage)
        *preimage = dehaze_preimage_status(state);
    if (provider)
        *provider = state->active ? 1 : 0;
    if (error)
        *error = (int)state->last_error;
    if (strength)
        *strength = dehaze_strength_of(state);
    if (route)
        *route = dehaze_route();
}
