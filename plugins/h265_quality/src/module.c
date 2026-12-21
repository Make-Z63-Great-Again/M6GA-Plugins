#include "fenestra_sdk.h"
#include "h265_quality_policy.h"
#include "h265_quality_service.h"

#define H265_PAGE_ID 1u
#define H265_CHOICE_ID 2u
#define H265_FEATURE_ID 6u
#define H265_RETRY_MS 250u
#define H265_STATUS_MS 1000u
#define H265_BUSY_RETRY_MS 250u
#define H265_APPLY_RETRIES 4u
#define H265_STOP_ATTEMPTS 4u

enum h265_phase {
    H265_PH_IDLE = 0,
    H265_PH_MENU_OPEN_REPLY,
    H265_PH_MENU_REGISTER_REPLY,
    H265_PH_MENU_SHOW_REPLY,
    H265_PH_OPEN_REPLY,
    H265_PH_STATUS_REPLY,
    H265_PH_APPLY_REPLY,
    H265_PH_PAGE_REPLY,
    H265_PH_CHOICE_REPLY,
    H265_PH_POLL_REPLY,
    H265_PH_STOP_CLEAR_REPLY,
    H265_PH_STOP_HIDE_REPLY,
    H265_PH_STOP_UNREGISTER_REPLY,
    H265_PH_STOP_MENU_CLOSE_REPLY,
    H265_PH_STOP_CLOSE_REPLY,
    H265_PH_STOPPED,
};

static FxSdkClient client;
static uint64_t binding;
static uint64_t menu_binding;
static uint32_t menu_handle;
static uint32_t menu_visible;
static uint64_t retry_at;
static uint64_t next_status_at;
static uint32_t phase;
static uint32_t stopping;
static uint32_t policy_checked;
static uint32_t ui_ready;
static uint32_t shown_value;
static uint32_t shown_enabled;
static uint32_t want_value;
static uint32_t want_enabled;
static uint32_t revision;
static uint32_t observed_tier;
static uint32_t observed_active;
static uint32_t desired_tier;
static uint32_t plugin_owned;
static uint32_t external_owner;
static uint32_t owned_before_apply;
static uint32_t restore_after_disable;
static uint32_t apply_pending;
static uint32_t apply_attempts;
static uint32_t stop_clear_attempts;
static uint32_t stop_close_attempts;
static uint32_t stop_cleared;

static uint32_t read_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void decode_status(const FxServiceReply *reply, FxH265QualityStatus *out) {
    const uint8_t *p = reply->data;
    out->revision = read_u32(p + 0u);
    out->readable = read_u32(p + 4u);
    out->writable = read_u32(p + 8u);
    out->tier = read_u32(p + 12u);
    out->active = read_u32(p + 16u);
    out->last_index = read_u32(p + 20u);
    out->last_source_bps = read_u32(p + 24u);
    out->last_target_bps = read_u32(p + 28u);
    out->last_result = read_u32(p + 32u);
    out->applied = read_u32(p + 36u);
}

static void copy_text(char *destination, uint32_t capacity, const char *source) {
    uint32_t i = 0u;
    if (!destination || !capacity) return;
    while (source && source[i] && i + 1u < capacity) {
        destination[i] = source[i];
        ++i;
    }
    destination[i] = '\0';
}

static void schedule(const FxServiceModule *api, uint32_t delay_ms) {
    if (api->time_ms > UINT64_MAX - (uint64_t)delay_ms)
        retry_at = UINT64_MAX;
    else
        retry_at = api->time_ms + delay_ms;
    phase = H265_PH_IDLE;
}

static void schedule_status(const FxServiceModule *api) {
    if (api->time_ms > UINT64_MAX - (uint64_t)H265_STATUS_MS)
        next_status_at = UINT64_MAX;
    else
        next_status_at = api->time_ms + H265_STATUS_MS;
}

static void reset_active_state(void) {
    revision = 0u;
    observed_tier = Z63_H265_TIER_100;
    observed_active = 0u;
    desired_tier = Z63_H265_TIER_100;
    plugin_owned = 0u;
    external_owner = 0u;
    owned_before_apply = 0u;
    apply_pending = 0u;
    apply_attempts = 0u;
    ui_ready = 0u;
    shown_value = 0u;
    shown_enabled = 0u;
    want_value = 0u;
    want_enabled = 0u;
}

static void observe_disabled(void) {
    uint32_t was_owned = plugin_owned || owned_before_apply;
    reset_active_state();
    if (was_owned) restore_after_disable = 1u;
}

/* Keep the extracted decisions linked and fail closed if the policy build is
 * inconsistent with the Port service contract. */
static int policy_self_check(void) {
    uint32_t row[9] = {0};
    char label[8];
    row[0] = 1u;
    row[1] = (5376u << 16) | 8u;
    row[2] = 3024u;
    row[7] = 100u;
    if (!fx_z63_h265_label(Z63_H265_TIER_60, label, (uint32_t)sizeof(label)) ||
        label[0] != '6' || label[1] != '0' || label[2] != '%' || label[3] != '\0')
        return 0;
    if (fx_z63_h265_target_bps(100u, Z63_H265_TIER_60) != 60u) return 0;
    if (!fx_z63_h265_quality_row(Z63_H265_FIRST_ROW, Z63_H265_TIER_60,
                                 row, Z63_H265_ROW_BYTES) || row[7] != 60u)
        return 0;
    if (fx_z63_h265_menu_index(2u, 7u, 4u) != Z63_H265_FIRST_ROW) return 0;
    if (!fx_z63_h265_rate_rule(0x3a900u, 1u, 1u)) return 0;
    FxZ63H265PolicyConfig config;
    if (!fx_z63_h265_policy_config(Z63_H265_TIER_60, &config) ||
        config.scale_numerator != 60u || config.scale_denominator != 100u ||
        config.rate_min_inclusive != 200000u || config.rate_max_exclusive != 240000u ||
        config.selector_key_expected != 1u ||
        (config.eligible_rows & (UINT64_C(1) << Z63_H265_FIRST_ROW)) == 0u ||
        (config.eligible_rows & (UINT64_C(1) << (Z63_H265_FIRST_ROW + 5u))) != 0u)
        return 0;
    return 1;
}

static int status_policy_ok(const FxH265QualityStatus *status) {
    char label[8];
    if (!status->readable) return 0;
    if (!fx_z63_h265_label(status->tier, label, (uint32_t)sizeof(label)))
        return 0;
    if (!status->last_index && !status->last_source_bps) return 1;
    if (!status->last_result || !status->last_source_bps) return 0;
    uint32_t expected = fx_z63_h265_target_bps(status->last_source_bps, status->tier);
    if (!expected || status->last_target_bps != expected) return 0;
    if (status->last_index < Z63_H265_FIRST_ROW ||
        status->last_index > Z63_H265_LAST_ROW)
        return 0;
    uint32_t local = (status->last_index - Z63_H265_FIRST_ROW) % 24u;
    if (local >= 5u && local <= 7u) return 0;
    uint32_t width = local < 5u ? 5376u : local < 15u ? 3840u : 1920u;
    uint32_t height = local < 5u ? 3024u : local < 15u ? 2160u : 1080u;
    uint32_t depth = status->last_index < 37u ? 8u : 10u;
    uint32_t row[9] = {0};
    row[0] = 1u;
    row[1] = (width << 16) | depth;
    row[2] = height;
    row[7] = status->last_source_bps;
    if (!fx_z63_h265_quality_row(status->last_index, status->tier,
                                 row, Z63_H265_ROW_BYTES))
        return 0;
    if (status->applied &&
        (status->tier == Z63_H265_TIER_100 || row[7] == status->last_source_bps))
        return 0;
    return row[7] == status->last_target_bps;
}

static int queue_menu_open(const FxServiceModule *api) {
    FxResult result = fx_sdk_open(&client, api, FX_Z63_MENU_BINDING,
                                  FX_Z63_MENU_VERSION);
    if (result != FX_OK) return (int)result;
    phase = H265_PH_MENU_OPEN_REPLY;
    return 0;
}

static int queue_menu_register(const FxServiceModule *api) {
    FxResult result = fx_sdk_z63_menu_register(
        &client, api, menu_binding, H265_FEATURE_ID);
    if (result != FX_OK) return (int)result;
    phase = H265_PH_MENU_REGISTER_REPLY;
    return 0;
}

static int queue_menu_show(const FxServiceModule *api) {
    FxResult result = fx_sdk_z63_menu_show(
        &client, api, menu_binding, menu_handle, 1u);
    if (result != FX_OK) return (int)result;
    phase = H265_PH_MENU_SHOW_REPLY;
    return 0;
}

static int queue_open(const FxServiceModule *api) {
    FxResult result = fx_sdk_open(&client, api, FX_H265_QUALITY_BINDING,
                                  FX_H265_QUALITY_VERSION);
    if (result != FX_OK) return (int)result;
    phase = H265_PH_OPEN_REPLY;
    return 0;
}

static int queue_binding(const FxServiceModule *api, uint32_t command,
                         const void *data, uint32_t bytes, uint32_t next_phase) {
    FxResult result = fx_sdk_platform(&client, api, FX_BIND_CALL, binding,
                                      command, 0u, data, bytes);
    if (result != FX_OK) return (int)result;
    phase = next_phase;
    return 0;
}

static int queue_status(const FxServiceModule *api) {
    return queue_binding(api, FX_H265_QUALITY_STATUS, 0, 0u,
                         H265_PH_STATUS_REPLY);
}

static int submit_apply(const FxServiceModule *api, uint32_t tier) {
    desired_tier = tier;
    plugin_owned = tier != Z63_H265_TIER_100 ? 1u : 0u;
    if (tier == Z63_H265_TIER_100)
        return queue_binding(api, FX_H265_QUALITY_CLEAR, 0, 0u,
                             H265_PH_APPLY_REPLY);
    FxZ63H265PolicyConfig policy;
    if (!fx_z63_h265_policy_config(tier, &policy))
        return (int)FX_INTEGRITY;
    FxH265QualitySet set = {
        .expected_revision = revision,
        .tier = policy.tier,
        .reserved = 0u,
        .scale_numerator = policy.scale_numerator,
        .scale_denominator = policy.scale_denominator,
        .rate_min_inclusive = policy.rate_min_inclusive,
        .rate_max_exclusive = policy.rate_max_exclusive,
        .selector_key_expected = policy.selector_key_expected,
        .eligible_rows = policy.eligible_rows,
    };
    return queue_binding(api, FX_H265_QUALITY_SET, &set,
                         (uint32_t)sizeof(set), H265_PH_APPLY_REPLY);
}

static int begin_apply(const FxServiceModule *api, uint32_t tier) {
    owned_before_apply = plugin_owned;
    apply_pending = 1u;
    apply_attempts = 1u;
    return submit_apply(api, tier);
}

static int queue_page(const FxServiceModule *api) {
    FxUiControl control = {0};
    control.abi = FX_PLATFORM_ABI;
    control.bytes = (uint32_t)sizeof(control);
    control.id = H265_PAGE_ID;
    control.kind = FX_UI_PAGE;
    control.flags = FX_UI_VISIBLE | FX_UI_ENABLED;
    copy_text(control.label, (uint32_t)sizeof(control.label), "H.265 quality");
    FxResult result = fx_sdk_ui(&client, api, &control);
    if (result != FX_OK) return (int)result;
    phase = H265_PH_PAGE_REPLY;
    return 0;
}

static int queue_choice(const FxServiceModule *api, uint32_t value,
                        uint32_t enabled) {
    if (value >= Z63_H265_TIER_COUNT) value = 0u;
    enabled = enabled ? 1u : 0u;
    FxUiControl control = {0};
    control.abi = FX_PLATFORM_ABI;
    control.bytes = (uint32_t)sizeof(control);
    control.id = H265_CHOICE_ID;
    control.parent = H265_PAGE_ID;
    control.kind = FX_UI_CHOICE;
    control.flags = FX_UI_VISIBLE | (enabled ? FX_UI_ENABLED : 0u);
    control.value = value;
    control.option_count = Z63_H265_TIER_COUNT;
    copy_text(control.label, (uint32_t)sizeof(control.label), "Target bitrate");
    for (uint32_t tier = 0u; tier < Z63_H265_TIER_COUNT; ++tier) {
        char label[8];
        if (!fx_z63_h265_label(tier, label, (uint32_t)sizeof(label)))
            return (int)FX_INTEGRITY;
        copy_text(control.options[tier],
                  (uint32_t)sizeof(control.options[tier]), label);
    }
    FxResult result = fx_sdk_ui(&client, api, &control);
    if (result != FX_OK) return (int)result;
    want_value = value;
    want_enabled = enabled;
    phase = H265_PH_CHOICE_REPLY;
    return 0;
}

static int queue_poll(const FxServiceModule *api) {
    FxResult result = fx_sdk_events(&client, api);
    if (result != FX_OK) return (int)result;
    phase = H265_PH_POLL_REPLY;
    return 0;
}

static int handle_menu_open(const FxServiceModule *api,
                            const FxServiceReply *reply) {
    if (reply->result == FX_CAPABILITY || reply->result == FX_INTERRUPTED ||
        reply->result == FX_BUSY) {
        schedule(api, reply->result == FX_BUSY ? 50u : H265_RETRY_MS);
        return 0;
    }
    if (reply->result != FX_OK || !reply->value[0])
        return reply->result != FX_OK ? (int)reply->result : (int)FX_INTEGRITY;
    menu_binding = reply->value[0];
    return queue_menu_register(api);
}

static int handle_menu_register(const FxServiceModule *api,
                                const FxServiceReply *reply) {
    if (reply->result != FX_OK || !reply->value[0]) {
        if (reply->result == FX_STATE)
            schedule(api, H265_RETRY_MS);
        else
            return reply->result != FX_OK ? (int)reply->result : (int)FX_INTEGRITY;
        return 0;
    }
    if (reply->value[0] > UINT32_MAX) return (int)FX_INTEGRITY;
    menu_handle = (uint32_t)reply->value[0];
    menu_visible = 0u;
    return queue_menu_show(api);
}

static int handle_menu_show(const FxServiceModule *api,
                            const FxServiceReply *reply) {
    if (reply->result != FX_OK) {
        schedule(api, reply->result == FX_BUSY ? 50u : H265_RETRY_MS);
        return 0;
    }
    menu_visible = 1u;
    return queue_open(api);
}

static int handle_open(const FxServiceModule *api,
                       const FxServiceReply *reply) {
    if (reply->result == FX_CAPABILITY || reply->result == FX_INTERRUPTED ||
        reply->result == FX_BUSY) {
        schedule(api, reply->result == FX_BUSY ? 50u : H265_RETRY_MS);
        return 0;
    }
    if (reply->result != FX_OK || !reply->value[0])
        return reply->result != FX_OK ? (int)reply->result : (int)FX_INTEGRITY;
    binding = reply->value[0];
    phase = H265_PH_IDLE;
    return queue_status(api);
}

static int handle_status(const FxServiceModule *api,
                         const FxServiceReply *reply) {
    if (reply->result == FX_CAPABILITY || reply->result == FX_INTERRUPTED) {
        observe_disabled();
        schedule(api, 500u);
        return 0;
    }
    if (reply->result == FX_BUSY) {
        schedule(api, 100u);
        return 0;
    }
    if (reply->result != FX_OK ||
        reply->bytes != (uint32_t)sizeof(FxH265QualityStatus))
        return reply->result != FX_OK ? (int)reply->result : (int)FX_INTEGRITY;
    FxH265QualityStatus status;
    decode_status(reply, &status);
    if (!status.revision || status.tier >= Z63_H265_TIER_COUNT)
        return (int)FX_INTEGRITY;
    revision = status.revision;
    observed_tier = status.tier;
    observed_active = status.active;
    if (!status_policy_ok(&status)) {
        if (status.writable) {
            if (!apply_pending) {
                owned_before_apply = plugin_owned;
                apply_pending = 1u;
                apply_attempts = 0u;
                desired_tier = Z63_H265_TIER_100;
            }
            if (apply_attempts < H265_APPLY_RETRIES) {
                ++apply_attempts;
                return submit_apply(api, Z63_H265_TIER_100);
            }
            apply_pending = 0u;
            plugin_owned = owned_before_apply;
        }
        schedule(api, H265_STATUS_MS);
        return 0;
    }
    if (restore_after_disable) {
        if (!status.active) {
            restore_after_disable = 0u;
        } else if (status.writable) {
            restore_after_disable = 0u;
            return begin_apply(api, Z63_H265_TIER_100);
        } else {
            schedule(api, 100u);
            return 0;
        }
    }
    if (!status.active) {
        plugin_owned = 0u;
        external_owner = 0u;
        if (!apply_pending) desired_tier = status.tier;
    } else if (status.tier == Z63_H265_TIER_100) {
        external_owner = 0u;
    } else if (!plugin_owned && !apply_pending) {
        external_owner = 1u;
        desired_tier = status.tier;
    }
    if (plugin_owned && !apply_pending &&
        (!status.active || status.tier != desired_tier)) {
        plugin_owned = 0u;
        external_owner = status.active &&
                         status.tier != Z63_H265_TIER_100 ? 1u : 0u;
        desired_tier = status.tier;
    }
    schedule_status(api);
    if (apply_pending) {
        int satisfied = desired_tier == Z63_H265_TIER_100
            ? !status.active
            : status.active && status.tier == desired_tier;
        if (satisfied) {
            apply_pending = 0u;
            external_owner = 0u;
            plugin_owned = desired_tier != Z63_H265_TIER_100 ? 1u : 0u;
        } else if (apply_attempts < H265_APPLY_RETRIES && status.writable &&
            !external_owner) {
            ++apply_attempts;
            return submit_apply(api, desired_tier);
        } else {
            apply_pending = 0u;
            plugin_owned = owned_before_apply;
            desired_tier = status.tier;
        }
    }
    want_value = plugin_owned ? desired_tier : status.tier;
    if (want_value >= Z63_H265_TIER_COUNT) want_value = 0u;
    want_enabled = status.writable && !external_owner ? 1u : 0u;
    if (!ui_ready) return queue_page(api);
    if (shown_value != want_value || shown_enabled != want_enabled)
        return queue_choice(api, want_value, want_enabled);
    return queue_poll(api);
}

static int handle_apply(const FxServiceModule *api,
                        const FxServiceReply *reply) {
    if (reply->result == FX_CAPABILITY || reply->result == FX_INTERRUPTED) {
        observe_disabled();
        schedule(api, 500u);
        return 0;
    }
    if (reply->result == FX_BUSY) {
        if (apply_pending && apply_attempts < H265_APPLY_RETRIES) {
            schedule(api, H265_BUSY_RETRY_MS);
            return 0;
        }
        apply_pending = 0u;
        plugin_owned = owned_before_apply;
        desired_tier = observed_tier;
        schedule(api, 100u);
        return 0;
    }
    if (reply->result == FX_STALE) {
        if (apply_pending && apply_attempts < H265_APPLY_RETRIES) {
            phase = H265_PH_IDLE;
            return queue_status(api);
        }
        apply_pending = 0u;
        plugin_owned = owned_before_apply;
        desired_tier = observed_tier;
        schedule(api, 100u);
        return 0;
    }
    if (reply->result != FX_OK) {
        apply_pending = 0u;
        plugin_owned = owned_before_apply;
        desired_tier = observed_tier;
        schedule(api, 500u);
        return 0;
    }
    apply_pending = 0u;
    external_owner = 0u;
    plugin_owned = desired_tier != Z63_H265_TIER_100 ? 1u : 0u;
    return queue_status(api);
}

static int handle_page(const FxServiceModule *api,
                       const FxServiceReply *reply) {
    if (reply->result != FX_OK) {
        schedule(api, 100u);
        return 0;
    }
    return queue_choice(api, want_value, want_enabled);
}

static int handle_choice(const FxServiceModule *api,
                         const FxServiceReply *reply) {
    if (reply->result != FX_OK) {
        schedule(api, 100u);
        return 0;
    }
    ui_ready = 1u;
    shown_value = want_value;
    shown_enabled = want_enabled;
    return queue_poll(api);
}

static int handle_poll(const FxServiceModule *api,
                       const FxServiceReply *reply) {
    if (reply->result == FX_CAPABILITY || reply->result == FX_INTERRUPTED) {
        observe_disabled();
        schedule(api, 500u);
        return 0;
    }
    if (reply->result == FX_BUSY) return queue_poll(api);
    if (reply->result == FX_EMPTY) {
        if (api->time_ms >= next_status_at) return queue_status(api);
        return queue_poll(api);
    }
    if (reply->result != FX_OK ||
        reply->bytes < (uint32_t)sizeof(FxUiEvent)) {
        schedule(api, 500u);
        return 0;
    }
    const uint8_t *p = reply->data;
    uint32_t control = read_u32(p + 8u);
    uint32_t event = read_u32(p + 12u);
    uint32_t value = read_u32(p + 16u);
    if (control == H265_CHOICE_ID &&
        (event == FX_INPUT_CHANGE || event == FX_INPUT_ACCEPT) &&
        value < Z63_H265_TIER_COUNT && want_enabled) {
        if (value == observed_tier &&
            (observed_active || value == Z63_H265_TIER_100)) {
            want_value = value;
            if (shown_value != want_value)
                return queue_choice(api, want_value, want_enabled);
            return queue_poll(api);
        }
        return begin_apply(api, value);
    }
    return queue_poll(api);
}

static int stop_next(const FxServiceModule *api) {
    for (;;) {
        if (!stop_cleared && binding) {
            if (++stop_clear_attempts > H265_STOP_ATTEMPTS) {
                binding = 0u;
                stop_cleared = 1u;
                continue;
            }
            FxResult result = fx_sdk_platform(&client, api, FX_BIND_CALL, binding,
                                              FX_H265_QUALITY_CLEAR, 0u, 0, 0u);
            if (result == FX_OK) {
                phase = H265_PH_STOP_CLEAR_REPLY;
                return 0;
            }
            binding = 0u;
            stop_cleared = 1u;
            continue;
        }
        if (menu_binding && menu_handle && menu_visible) {
            const FxZ63MenuShow request = {menu_handle, 0u};
            FxResult result = fx_sdk_platform(&client, api, FX_BIND_CALL, menu_binding,
                                              FX_Z63_MENU_SHOW, 0u, &request,
                                              (uint32_t)sizeof(request));
            if (result == FX_OK) {
                phase = H265_PH_STOP_HIDE_REPLY;
                return 0;
            }
            menu_visible = 0u;
            continue;
        }
        if (menu_binding && menu_handle) {
            const FxZ63MenuHandle request = {menu_handle, 0u};
            FxResult result = fx_sdk_platform(&client, api, FX_BIND_CALL, menu_binding,
                                              FX_Z63_MENU_UNREGISTER, 0u, &request,
                                              (uint32_t)sizeof(request));
            if (result == FX_OK) {
                phase = H265_PH_STOP_UNREGISTER_REPLY;
                return 0;
            }
            menu_handle = 0u;
            continue;
        }
        if (menu_binding) {
            FxResult result = fx_sdk_platform(&client, api, FX_BIND_CLOSE, menu_binding,
                                              0u, 0u, 0, 0u);
            if (result == FX_OK) {
                phase = H265_PH_STOP_MENU_CLOSE_REPLY;
                return 0;
            }
            menu_binding = 0u;
            continue;
        }
        if (binding) {
            if (++stop_close_attempts > H265_STOP_ATTEMPTS) {
                binding = 0u;
                continue;
            }
            FxResult result = fx_sdk_platform(&client, api, FX_BIND_CLOSE, binding,
                                              0u, 0u, 0, 0u);
            if (result == FX_OK) {
                phase = H265_PH_STOP_CLOSE_REPLY;
                return 0;
            }
            binding = 0u;
            continue;
        }
        phase = H265_PH_STOPPED;
        return 0;
    }
}

static int stop_step(const FxServiceModule *api) {
    if (phase == H265_PH_STOPPED) return 0;
    if (client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&client, api, &reply);
        if (taken == FX_BUSY) return 0;
        if (taken != FX_OK) {
            binding = 0u;
            menu_binding = 0u;
            phase = H265_PH_STOPPED;
            return 0;
        }
        if (phase == H265_PH_STOP_CLEAR_REPLY) {
            if (reply.result != FX_BUSY || stop_clear_attempts >= H265_STOP_ATTEMPTS) {
                plugin_owned = 0u;
                stop_cleared = 1u;
            }
        } else if (phase == H265_PH_STOP_HIDE_REPLY) {
            menu_visible = 0u;
        } else if (phase == H265_PH_STOP_UNREGISTER_REPLY) {
            menu_handle = 0u;
        } else if (phase == H265_PH_STOP_MENU_CLOSE_REPLY) {
            menu_binding = 0u;
        } else if (phase == H265_PH_STOP_CLOSE_REPLY) {
            if (reply.result != FX_BUSY || stop_close_attempts >= H265_STOP_ATTEMPTS)
                binding = 0u;
        } else if (reply.result == FX_OK) {
            if (phase == H265_PH_MENU_OPEN_REPLY && reply.value[0])
                menu_binding = reply.value[0];
            else if (phase == H265_PH_MENU_REGISTER_REPLY && reply.value[0] &&
                     reply.value[0] <= UINT32_MAX)
                menu_handle = (uint32_t)reply.value[0];
            else if (phase == H265_PH_MENU_SHOW_REPLY)
                menu_visible = 1u;
            else if (phase == H265_PH_OPEN_REPLY && reply.value[0])
                binding = reply.value[0];
        }
        phase = H265_PH_IDLE;
    }
    return stop_next(api);
}

int fenestra_module_entry(const FxModuleServices *base) {
    if (!base || base->abi != FX_ABI ||
        base->bytes < (uint32_t)sizeof(FxServiceModule))
        return (int)FX_ARGUMENT;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange)
        return (int)FX_STATE;
    const uint32_t required = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    if ((api->capabilities & required) != required)
        return (int)FX_CAPABILITY;
    if (!policy_checked) {
        if (!policy_self_check()) return (int)FX_INTEGRITY;
        policy_checked = 1u;
    }
    if (api->event == FX_EVENT_STOP) stopping = 1u;
    if (stopping) return stop_step(api);
    if (client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&client, api, &reply);
        if (taken == FX_BUSY) return 0;
        if (taken != FX_OK) return (int)taken;
        switch (phase) {
        case H265_PH_MENU_OPEN_REPLY: return handle_menu_open(api, &reply);
        case H265_PH_MENU_REGISTER_REPLY: return handle_menu_register(api, &reply);
        case H265_PH_MENU_SHOW_REPLY: return handle_menu_show(api, &reply);
        case H265_PH_OPEN_REPLY: return handle_open(api, &reply);
        case H265_PH_STATUS_REPLY: return handle_status(api, &reply);
        case H265_PH_APPLY_REPLY: return handle_apply(api, &reply);
        case H265_PH_PAGE_REPLY: return handle_page(api, &reply);
        case H265_PH_CHOICE_REPLY: return handle_choice(api, &reply);
        case H265_PH_POLL_REPLY: return handle_poll(api, &reply);
        default: return (int)FX_STATE;
        }
    }
    if (api->time_ms < retry_at) return 0;
    if (!menu_binding) return queue_menu_open(api);
    if (!menu_handle) return queue_menu_register(api);
    if (!menu_visible) return queue_menu_show(api);
    if (!binding) return queue_open(api);
    return queue_status(api);
}
