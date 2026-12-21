#include "cfgmenu_switch_policy.h"

#ifdef FX_FREESTANDING
#include "fenestra_memory.h"
#else
#include <string.h>
#endif

static int gate_valid(const cfgmenu_gate_t *gate)
{
    return gate && gate->initialized != 0u;
}

static int id_equal(const char *left, const char *right)
{
    while (*left && *left == *right) {
        ++left;
        ++right;
    }
    return *left == *right;
}

static int feature_valid(const cfgmenu_feature_t *feature)
{
    if (!feature || !feature->id || !feature->id[0] ||
        feature->id_code == 0u) {
        return 0;
    }
    if ((feature->flags & ~CFGMENU_FEATURE_FLAGS_ALL) != 0u) {
        return 0;
    }
    if ((feature->flags & CFGMENU_FEATURE_DEFAULT_ON) != 0u &&
        (feature->flags & CFGMENU_FEATURE_DEFAULT_OFF) != 0u) {
        return 0;
    }
    return 1;
}

static uint64_t registered_mask(const cfgmenu_gate_t *gate)
{
    if (!gate || gate->count == 0u) {
        return 0u;
    }
    if (gate->count >= 64u) {
        return UINT64_MAX;
    }
    return (UINT64_C(1) << gate->count) - 1u;
}

static uint64_t hidden_mask(const cfgmenu_gate_t *gate)
{
    uint64_t mask = 0u;
    if (!gate) {
        return mask;
    }
    for (uint32_t i = 0u; i < gate->count; ++i) {
        if ((gate->features[i].flags & CFGMENU_FEATURE_HIDDEN) != 0u) {
            mask |= cfgmenu_feature_bit(i);
        }
    }
    return mask;
}

uint64_t cfgmenu_feature_bit(uint32_t slot)
{
    return slot < 64u ? (UINT64_C(1) << slot) : 0u;
}

int cfgmenu_feature_default_on(const cfgmenu_feature_t *feature)
{
    if (!feature ||
        (feature->flags &
         (CFGMENU_FEATURE_HIDDEN | CFGMENU_FEATURE_DEFAULT_OFF)) != 0u) {
        return 0;
    }
    return (feature->flags & CFGMENU_FEATURE_DEFAULT_ON) != 0u ? 1 : 0;
}

int cfgmenu_gate_init(cfgmenu_gate_t *gate, int default_master_on)
{
    if (!gate) {
        return CFGMENU_GATE_ERR_INVALID;
    }
    memset(gate, 0, sizeof(*gate));
    gate->default_master_on = default_master_on ? 1u : 0u;
    gate->master_on = gate->default_master_on;
    gate->initialized = 1u;
    gate->last_result = CFGMENU_GATE_OK;
    return CFGMENU_GATE_OK;
}

int cfgmenu_gate_register(cfgmenu_gate_t *gate,
                          const cfgmenu_feature_t *feature)
{
    uint32_t slot;
    if (!gate_valid(gate) || !feature_valid(feature)) {
        return CFGMENU_GATE_ERR_INVALID;
    }
    for (uint32_t i = 0u; i < gate->count; ++i) {
        if (gate->features[i].id_code == feature->id_code ||
            id_equal(gate->features[i].id, feature->id)) {
            return CFGMENU_GATE_ERR_DUPLICATE;
        }
    }
    if (gate->count >= CFGMENU_GATE_MAX_FEATURES) {
        return CFGMENU_GATE_ERR_FULL;
    }
    slot = gate->count++;
    gate->features[slot] = *feature;
    if (cfgmenu_feature_default_on(feature)) {
        gate->enabled_mask |= cfgmenu_feature_bit(slot);
    }
    return (int)slot;
}

uint32_t cfgmenu_gate_find_code(const cfgmenu_gate_t *gate, uint32_t id_code)
{
    if (!gate_valid(gate)) {
        return CFGMENU_GATE_NO_SLOT;
    }
    for (uint32_t i = 0u; i < gate->count; ++i) {
        if (gate->features[i].id_code == id_code) {
            return i;
        }
    }
    return CFGMENU_GATE_NO_SLOT;
}

int cfgmenu_gate_find_id(const cfgmenu_gate_t *gate, const char *id)
{
    if (!gate_valid(gate) || !id) {
        return -1;
    }
    for (uint32_t i = 0u; i < gate->count; ++i) {
        if (id_equal(gate->features[i].id, id)) {
            return (int)i;
        }
    }
    return -1;
}

uint64_t cfgmenu_gate_default_mask(const cfgmenu_gate_t *gate)
{
    uint64_t mask = 0u;
    if (!gate_valid(gate)) {
        return mask;
    }
    for (uint32_t i = 0u; i < gate->count; ++i) {
        if (cfgmenu_feature_default_on(&gate->features[i])) {
            mask |= cfgmenu_feature_bit(i);
        }
    }
    return mask;
}

uint64_t cfgmenu_gate_eligible_mask(const cfgmenu_gate_t *gate)
{
    if (!gate_valid(gate)) {
        return 0u;
    }
    return gate->enabled_mask & registered_mask(gate) &
           ~hidden_mask(gate);
}

uint64_t cfgmenu_gate_persist_mask(const cfgmenu_gate_t *gate)
{
    return cfgmenu_gate_eligible_mask(gate);
}

int cfgmenu_gate_boot(cfgmenu_gate_t *gate, int load_state,
                      int stored_master_on, uint64_t stored_enabled_mask)
{
    if (!gate_valid(gate) ||
        (load_state != CFGMENU_LOAD_ERROR &&
         load_state != CFGMENU_LOAD_MISSING &&
         load_state != CFGMENU_LOAD_OK)) {
        return CFGMENU_GATE_ERR_INVALID;
    }
    gate->armed_mask = 0u;
    gate->failed_arm_mask = 0u;
    gate->failed_rollback_mask = 0u;
    gate->booted = 1u;
    gate->last_result = CFGMENU_GATE_OK;
    if (load_state == CFGMENU_LOAD_ERROR) {
        gate->master_on = 0u;
        gate->enabled_mask = cfgmenu_gate_default_mask(gate);
        gate->last_result = CFGMENU_GATE_ERR_STATE;
        return CFGMENU_GATE_ERR_STATE;
    }
    if (load_state == CFGMENU_LOAD_MISSING) {
        gate->master_on = gate->default_master_on;
        gate->enabled_mask = cfgmenu_gate_default_mask(gate);
        return CFGMENU_GATE_OK;
    }
    gate->master_on = stored_master_on ? 1u : 0u;
    gate->enabled_mask = stored_enabled_mask & registered_mask(gate) &
                         ~hidden_mask(gate);
    return CFGMENU_GATE_OK;
}

cfgmenu_feature_action_t cfgmenu_gate_feature_action(
    const cfgmenu_gate_t *gate, uint32_t id_code, int on)
{
    uint32_t slot;
    uint64_t bit;
    int enabled;
    int want = on ? 1 : 0;

    if (!gate_valid(gate)) {
        return CFGMENU_FEATURE_ACTION_INVALID;
    }
    if (!gate->master_on) {
        return CFGMENU_FEATURE_ACTION_GATED;
    }
    slot = cfgmenu_gate_find_code(gate, id_code);
    if (slot == CFGMENU_GATE_NO_SLOT) {
        return CFGMENU_FEATURE_ACTION_NOT_FOUND;
    }
    if ((gate->features[slot].flags & CFGMENU_FEATURE_HIDDEN) != 0u) {
        return CFGMENU_FEATURE_ACTION_GATED;
    }
    bit = cfgmenu_feature_bit(slot);
    enabled = (gate->enabled_mask & bit) != 0u ? 1 : 0;
    if (enabled == want) {
        return CFGMENU_FEATURE_ACTION_NONE;
    }
    return want ? CFGMENU_FEATURE_ACTION_ARM
                : CFGMENU_FEATURE_ACTION_DISABLE;
}

int cfgmenu_gate_set_master(cfgmenu_gate_t *gate, int on)
{
    if (!gate_valid(gate)) {
        return CFGMENU_GATE_ERR_INVALID;
    }
    gate->booted = 1u;
    gate->master_on = on ? 1u : 0u;
    gate->armed_mask = 0u;
    gate->failed_arm_mask = 0u;
    gate->failed_rollback_mask = 0u;
    gate->last_result = CFGMENU_GATE_OK;
    return CFGMENU_GATE_OK;
}

int cfgmenu_gate_set_feature(cfgmenu_gate_t *gate, uint32_t id_code, int on,
                             int side_effect_ok)
{
    cfgmenu_feature_action_t action =
        cfgmenu_gate_feature_action(gate, id_code, on);
    uint32_t slot;
    uint64_t bit;

    switch (action) {
    case CFGMENU_FEATURE_ACTION_INVALID:
        return CFGMENU_GATE_ERR_INVALID;
    case CFGMENU_FEATURE_ACTION_GATED:
        return CFGMENU_GATE_ERR_GATED;
    case CFGMENU_FEATURE_ACTION_NOT_FOUND:
        return CFGMENU_GATE_ERR_NOT_FOUND;
    case CFGMENU_FEATURE_ACTION_NONE:
        gate->last_result = CFGMENU_GATE_OK;
        return CFGMENU_GATE_OK;
    case CFGMENU_FEATURE_ACTION_ARM:
    case CFGMENU_FEATURE_ACTION_DISABLE:
        break;
    }

    slot = cfgmenu_gate_find_code(gate, id_code);
    bit = cfgmenu_feature_bit(slot);
    gate->failed_arm_mask &= ~bit;
    gate->failed_rollback_mask &= ~bit;
    gate->last_result = CFGMENU_GATE_OK;

    if (action == CFGMENU_FEATURE_ACTION_ARM) {
        gate->enabled_mask |= bit;
        if (side_effect_ok) {
            gate->armed_mask |= bit;
            return CFGMENU_GATE_OK;
        }
        gate->enabled_mask &= ~bit;
        gate->armed_mask &= ~bit;
        gate->failed_arm_mask |= bit;
        gate->last_result = CFGMENU_GATE_ERR_ARM;
        return CFGMENU_GATE_ERR_ARM;
    }

    {
        int was_armed = (gate->armed_mask & bit) != 0u ? 1 : 0;
        gate->enabled_mask &= ~bit;
        gate->armed_mask &= ~bit;
        if (was_armed && !side_effect_ok) {
            gate->failed_rollback_mask |= bit;
            gate->last_result = CFGMENU_GATE_ERR_ROLLBACK;
            return CFGMENU_GATE_ERR_ROLLBACK;
        }
    }
    return CFGMENU_GATE_OK;
}

int cfgmenu_gate_record_arm(cfgmenu_gate_t *gate, uint32_t id_code, int ok)
{
    uint32_t slot;
    uint64_t bit;
    if (!gate_valid(gate)) {
        return CFGMENU_GATE_ERR_INVALID;
    }
    slot = cfgmenu_gate_find_code(gate, id_code);
    if (slot == CFGMENU_GATE_NO_SLOT) {
        return CFGMENU_GATE_ERR_NOT_FOUND;
    }
    bit = cfgmenu_feature_bit(slot);
    if (!gate->master_on ||
        (gate->features[slot].flags & CFGMENU_FEATURE_HIDDEN) != 0u ||
        (gate->enabled_mask & bit) == 0u) {
        return CFGMENU_GATE_ERR_GATED;
    }
    gate->failed_arm_mask &= ~bit;
    gate->failed_rollback_mask &= ~bit;
    if (ok) {
        gate->armed_mask |= bit;
        gate->last_result = CFGMENU_GATE_OK;
        return CFGMENU_GATE_OK;
    }
    gate->enabled_mask &= ~bit;
    gate->armed_mask &= ~bit;
    gate->failed_arm_mask |= bit;
    gate->last_result = CFGMENU_GATE_ERR_ARM;
    return CFGMENU_GATE_ERR_ARM;
}

int cfgmenu_gate_record_rollback(cfgmenu_gate_t *gate, uint32_t id_code,
                                 int ok)
{
    uint32_t slot;
    uint64_t bit;
    if (!gate_valid(gate)) {
        return CFGMENU_GATE_ERR_INVALID;
    }
    slot = cfgmenu_gate_find_code(gate, id_code);
    if (slot == CFGMENU_GATE_NO_SLOT) {
        return CFGMENU_GATE_ERR_NOT_FOUND;
    }
    bit = cfgmenu_feature_bit(slot);
    gate->armed_mask &= ~bit;
    if (ok) {
        gate->failed_rollback_mask &= ~bit;
        gate->last_result = CFGMENU_GATE_OK;
        return CFGMENU_GATE_OK;
    }
    gate->failed_rollback_mask |= bit;
    gate->last_result = CFGMENU_GATE_ERR_ROLLBACK;
    return CFGMENU_GATE_ERR_ROLLBACK;
}

int cfgmenu_gate_restore_factory(cfgmenu_gate_t *gate)
{
    if (!gate_valid(gate)) {
        return CFGMENU_GATE_ERR_INVALID;
    }
    gate->master_on = 0u;
    gate->enabled_mask = cfgmenu_gate_default_mask(gate);
    gate->armed_mask = 0u;
    gate->failed_arm_mask = 0u;
    gate->failed_rollback_mask = 0u;
    gate->booted = 1u;
    gate->last_result = CFGMENU_GATE_OK;
    return CFGMENU_GATE_OK;
}

int cfgmenu_gate_dispatch_allowed(const cfgmenu_gate_t *gate, uint32_t slot,
                                  int row_bound, int row_visible)
{
    uint64_t bit;
    if (!gate_valid(gate) || !gate->master_on ||
        slot >= gate->count || !row_bound || !row_visible) {
        return 0;
    }
    if ((gate->features[slot].flags & CFGMENU_FEATURE_HIDDEN) != 0u) {
        return 0;
    }
    bit = cfgmenu_feature_bit(slot);
    return (gate->enabled_mask & bit) != 0u &&
           (gate->armed_mask & bit) != 0u;
}

int cfgmenu_gate_feature_enabled(const cfgmenu_gate_t *gate, uint32_t id_code)
{
    uint32_t slot;
    uint64_t bit;
    if (!gate_valid(gate) || !gate->master_on) {
        return 0;
    }
    slot = cfgmenu_gate_find_code(gate, id_code);
    if (slot == CFGMENU_GATE_NO_SLOT ||
        (gate->features[slot].flags & CFGMENU_FEATURE_HIDDEN) != 0u) {
        return 0;
    }
    bit = cfgmenu_feature_bit(slot);
    return (gate->enabled_mask & bit) != 0u ? 1 : 0;
}

int cfgmenu_gate_feature_allowed(const cfgmenu_gate_t *gate, const char *id)
{
    int found;
    uint32_t slot;
    uint64_t bit;
    if (!gate_valid(gate) || !gate->master_on || !id) {
        return 0;
    }
    found = cfgmenu_gate_find_id(gate, id);
    if (found < 0) {
        return 0;
    }
    slot = (uint32_t)found;
    if ((gate->features[slot].flags & CFGMENU_FEATURE_HIDDEN) != 0u) {
        return 0;
    }
    bit = cfgmenu_feature_bit(slot);
    return (gate->enabled_mask & bit) != 0u &&
           (gate->armed_mask & bit) != 0u;
}

cfgmenu_config_source_t cfgmenu_gate_config_source(int gate_present,
                                                   int gate_valid,
                                                   int modules_present)
{
    if (gate_present) {
        return gate_valid ? CFGMENU_CONFIG_GATE : CFGMENU_CONFIG_INVALID;
    }
    return modules_present ? CFGMENU_CONFIG_MODULES_FALLBACK
                           : CFGMENU_CONFIG_NONE;
}

uint64_t cfgmenu_gate_developer_mode_mask(uint64_t enabled_mask, int legacy)
{
    const uint64_t debug_bit =
        cfgmenu_feature_bit(CFGMENU_GATE_DEBUG_BRIDGE_SLOT);
    const uint64_t write_bit =
        cfgmenu_feature_bit(CFGMENU_GATE_CARD_WRITE_SLOT);
    if (legacy || (enabled_mask & debug_bit) == 0u ||
        (enabled_mask & write_bit) == 0u) {
        return enabled_mask & ~(debug_bit | write_bit);
    }
    return enabled_mask;
}

int cfgmenu_gate_restore_defaults(const cfgmenu_gate_t *gate,
                                  cfgmenu_restore_plan_t *out)
{
    if (!gate_valid(gate) || !out) {
        return CFGMENU_GATE_ERR_INVALID;
    }
    out->master_on = 0u;
    out->enabled_mask = cfgmenu_gate_default_mask(gate);
    out->rollback_all = 1u;
    out->reset_all = 1u;
    return CFGMENU_GATE_OK;
}

int cfgmenu_gate_feature_reset_rule(const cfgmenu_gate_t *gate,
                                    uint32_t id_code,
                                    cfgmenu_feature_reset_rule_t *out)
{
    uint32_t slot;
    if (!gate_valid(gate) || !out) {
        return CFGMENU_GATE_ERR_INVALID;
    }
    slot = cfgmenu_gate_find_code(gate, id_code);
    if (slot == CFGMENU_GATE_NO_SLOT) {
        return CFGMENU_GATE_ERR_NOT_FOUND;
    }
    out->rollback = 1u;
    out->reset = 1u;
    out->default_enabled =
        (uint8_t)(cfgmenu_feature_default_on(&gate->features[slot]) ? 1u : 0u);
    return CFGMENU_GATE_OK;
}

int cfgmenu_gate_master_linkage(int on, cfgmenu_master_linkage_t *out)
{
    if (!out) {
        return CFGMENU_GATE_ERR_INVALID;
    }
    memset(out, 0, sizeof(*out));
    if (!on) {
        out->rollback_all = 1u;
        out->hide_rows = 1u;
        out->clear_lut_runtime = 1u;
        out->clear_debug_runtime = 1u;
    }
    return CFGMENU_GATE_OK;
}

int cfgmenu_gate_lut_restore_ready(int master_on, int lut_enabled,
                                    int already_restored)
{
    return master_on && lut_enabled && !already_restored ? 1 : 0;
}
