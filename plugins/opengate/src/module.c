/* Open Gate policy plugin for C2.01.
 *
 * The plugin owns the format/tier policy and state machine (opengate_policy.c,
 * opengate_config.c). At runtime it opens z63.opengate/v2, reads the Port's
 * policy revision, publishes the compact policy set once, and takes the
 * revision returned by the reply. On stop it closes the binding, which makes
 * the Port detach the policy and restore the stock geometry. The Port keeps
 * the native geometry/AF tables, fixed firmware addresses, hooks, buffer
 * occupancy/release and restore primitives; no pointer or firmware address
 * crosses this ABI. */
#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "opengate_config.h"
#include "opengate_policy.h"
#include "m6ga_menu2_toggle.h"

static M6gaMenu2Toggle m2;
static const M6gaMenu2Spec k_m2_spec = {
    .row_id = "opengate.mode",
    .gate_id = "nraw_opengate",
    .place = FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE,
    .order = 60,
    .title_zh = u"Open Gate 3:2",
    .title_en = u"Open Gate 3:2",
    .help_zh = u"使用完整 3:2 面积录像，方便横竖屏裁剪。",
    .help_en = u"Full 3:2 open gate video.",
};

#include <stdint.h>

_Static_assert(sizeof(og_policy_config_t) + sizeof(uint32_t) ==
               sizeof(FxZ63OpenGatePolicySet), "Open Gate policy wire layout");

static const char *const opengate_services[] = {
    "z63.opengate",
    "z63.menu",
    "z63.gate",
};

enum {
    PH_BOOT = 0,
    PH_OPEN_WAIT,
    PH_STATUS_WAIT,
    PH_POLICY_WAIT,
    PH_READY,
    PH_RETRY_STATUS,
    PH_CLOSE_ERROR_WAIT,
    PH_STOP_CLOSE_WAIT,
    PH_STOPPED,
};

static FxSdkClient client;
static uint64_t binding;
static uint32_t phase;
static uint32_t revision;
static uint64_t next_retry_ms;
static uint32_t stop_requested;
static uint32_t ext_handle;
static uint32_t ext_val;
static uint32_t ext_state; /* 0=need reg, 1=ready, 2=skip */
static uint32_t ext_wait;  /* 0=none, 1=reg, 2=event, 3=gate_set, 4=update */
static uint32_t ext_pending_val;
static uint64_t ext_poll_at;

static void og_ext_copy_id(char *dst, const char *src) {
    uint32_t i = 0u;
    while (i + 1u < FX_Z63_MENU2_ID_BYTES && src[i]) { dst[i] = src[i]; ++i; }
    while (i < FX_Z63_MENU2_ID_BYTES) dst[i++] = '\0';
}
static void og_ext_copy_u16(uint16_t *dst, uint32_t cap, const uint16_t *src) {
    uint32_t i = 0u;
    while (i + 1u < cap && src[i]) { dst[i] = src[i]; ++i; }
    while (i < cap) dst[i++] = 0u;
}
static int og_ext_step(const FxServiceModule *api) {
    if (!m2.menu_open || !m2.gate_open || !m2.feature_code || !m2.value_ready ||
        !m2.row_registered || ext_state == 2u)
        return 0;
    if (!ext_handle && ext_state == 0u) {
        FxZ63Menu2Row row = {0};
        row.size = (uint32_t)sizeof(row);
        row.version = FX_Z63_MENU2_VERSION;
        og_ext_copy_id(row.id, "opengate.gate");
        row.place = FX_Z63_MENU_PLACE_CAT_VIDEO;
        row.control = FX_Z63_MENU2_CONTROL_TOGGLE;
        row.order = 60;
        og_ext_copy_u16(row.title_zh, FX_Z63_MENU2_TEXT_UTF16, u"Open Gate 3:2");
        og_ext_copy_u16(row.title_en, FX_Z63_MENU2_TEXT_UTF16, u"Open Gate 3:2");
        og_ext_copy_u16(row.help_zh, FX_Z63_MENU2_HELP_UTF16, u"开关完整 3:2 面积录像功能。");
        og_ext_copy_u16(row.help_en, FX_Z63_MENU2_HELP_UTF16, u"Toggle 3:2 open gate video.");
        row.value = m2.gate_value ? 1u : 0u;
        row.visible = 1u;
        row.enabled = 1u;
        ext_val = row.value;
        if (fx_sdk_z63_menu2_register(&client, api, m2.menu_binding, &row) == FX_OK) {
            ext_wait = 1u;
            return 1;
        }
        ext_state = 2u;
        return 0;
    }
    if (ext_handle && ext_val != (m2.gate_value ? 1u : 0u)) {
        FxZ63Menu2Update upd = {0};
        upd.handle = ext_handle;
        upd.value = m2.gate_value ? 1u : 0u;
        upd.visible = 1u;
        upd.enabled = 1u;
        ext_pending_val = upd.value;
        if (fx_sdk_z63_menu2_update(&client, api, m2.menu_binding, &upd) == FX_OK) {
            ext_wait = 4u;
            return 1;
        }
        return 0;
    }
    if (ext_handle && api->time_ms >= ext_poll_at) {
        ext_poll_at = api->time_ms + 500u;
        if (fx_sdk_z63_menu2_event(&client, api, m2.menu_binding, ext_handle) == FX_OK) {
            ext_wait = 2u;
            return 1;
        }
    }
    return 0;
}
static int og_ext_reply(const FxServiceModule *api, FxServiceReply *reply) {
    uint32_t w = ext_wait;
    ext_wait = 0u;
    if (w == 1u) {
        uint32_t h = 0u;
        if (fx_sdk_z63_menu2_take_register(reply, &h) == FX_OK && h) {
            ext_handle = h;
            ext_state = 1u;
        } else {
            ext_state = 2u;
        }
        return 1;
    }
    if (w == 2u) {
        FxZ63Menu2Event ev;
        FxResult r = fx_sdk_z63_menu2_take_event(reply, &ev);
        if (r == FX_STALE) { ext_handle = 0u; ext_state = 0u; return 1; }
        if (r == FX_OK && ev.handle == ext_handle &&
            ev.event == FX_Z63_MENU2_CONTROL_TOGGLE && ev.value <= 1u) {
            ext_pending_val = ev.value;
            if (fx_sdk_z63_gate_set(&client, api, m2.gate_binding,
                                    m2.feature_code, ev.value) == FX_OK) {
                ext_wait = 3u;
                return 1;
            }
        }
        return 1;
    }
    if (w == 3u) {
        if (reply->result == FX_OK) {
            ext_val = ext_pending_val;
            m2.gate_value = ext_pending_val;
            m2.update_pending = 1u;
        }
        return 1;
    }
    if (w == 4u) {
        if (reply->result == FX_OK) ext_val = ext_pending_val;
        else if (reply->result == FX_STALE) { ext_handle = 0u; ext_state = 0u; }
        return 1;
    }
    return 0;
}

static void copy_bytes(uint8_t *dst, const uint8_t *src, uint32_t bytes) {
    for (uint32_t i = 0u; i < bytes; ++i)
        dst[i] = src[i];
}

static void schedule_boot(const FxServiceModule *api, uint32_t delay) {
    binding = 0u;
    phase = PH_BOOT;
    next_retry_ms = api->time_ms + delay;
}

static void schedule_retry_status(const FxServiceModule *api, uint32_t delay) {
    phase = PH_RETRY_STATUS;
    next_retry_ms = api->time_ms + delay;
}

static int submit_open(const FxServiceModule *api) {
    if (fx_sdk_open(&client, api, FX_Z63_OPENGATE_BINDING,
                    FX_Z63_OPENGATE_VERSION) != FX_OK)
        return 0;
    phase = PH_OPEN_WAIT;
    return 1;
}

static int submit_status(const FxServiceModule *api) {
    if (fx_sdk_z63_opengate_status(&client, api, binding, 0u) != FX_OK)
        return 0;
    phase = PH_STATUS_WAIT;
    return 1;
}

static int submit_policy(const FxServiceModule *api) {
    og_policy_config_t config;
    if (!og_policy_config(&config))
        return 0;
    FxZ63OpenGatePolicySet set = {0};
    set.expected_revision = revision;
    copy_bytes((uint8_t *)&set + sizeof(set.expected_revision),
               (const uint8_t *)&config, (uint32_t)sizeof(config));
    if (fx_sdk_z63_opengate_policy(&client, api, binding, &set) != FX_OK)
        return 0;
    phase = PH_POLICY_WAIT;
    return 1;
}

static int parse_status(const FxServiceReply *reply) {
    if (reply->result != (uint32_t)FX_OK ||
        reply->bytes != (uint32_t)sizeof(FxZ63OpenGateStatus))
        return 0;
    FxZ63OpenGateStatus status;
    copy_bytes((uint8_t *)&status, reply->data, (uint32_t)sizeof(status));
    /* This is the file-neutral revision query. A saturated revision cannot advance. */
    if (status.file_type || status.allowed || status.kind || status.rate ||
        status.reserved || status.revision == UINT32_MAX)
        return 0;
    revision = status.revision;
    return 1;
}

static int take_revision(const FxServiceReply *reply) {
    if (reply->bytes || reply->value[0] != (uint64_t)revision + 1u)
        return 0;
    revision = (uint32_t)reply->value[0];
    return 1;
}

static int begin_close(const FxServiceModule *api, uint32_t wait_phase) {
    if (!binding) {
        phase = wait_phase == PH_STOP_CLOSE_WAIT ? PH_STOPPED : PH_BOOT;
        if (phase == PH_BOOT)
            next_retry_ms = api->time_ms + 500u;
        return 0;
    }
    if (fx_sdk_platform(&client, api, FX_BIND_CLOSE, binding,
                        0u, 0u, 0, 0u) != FX_OK)
        return 0;
    phase = wait_phase;
    return 1;
}

static void finish_close(const FxServiceModule *api) {
    binding = 0u;
    if (stop_requested) {
        phase = PH_STOPPED;
    } else {
        phase = PH_BOOT;
        next_retry_ms = api->time_ms + 500u;
    }
}

static int handle_reply(const FxServiceModule *api, const FxServiceReply *reply) {
    switch (phase) {
    case PH_OPEN_WAIT:
        if (reply->result == (uint32_t)FX_OK && reply->value[0] != 0u) {
            binding = reply->value[0];
            if (!submit_status(api))
                schedule_retry_status(api, 100u);
        } else {
            schedule_boot(api, 500u);
        }
        break;
    case PH_STATUS_WAIT:
        if (parse_status(reply)) {
            if (!submit_policy(api))
                schedule_retry_status(api, 100u);
        } else if (reply->result == (uint32_t)FX_BUSY) {
            schedule_retry_status(api, 100u);
        } else {
            (void)begin_close(api, PH_CLOSE_ERROR_WAIT);
        }
        break;
    case PH_POLICY_WAIT:
        if (reply->result == (uint32_t)FX_OK) {
            if (!take_revision(reply))
                (void)begin_close(api, PH_CLOSE_ERROR_WAIT);
            else
                phase = PH_READY;
        } else if (reply->result == (uint32_t)FX_STALE || reply->result == (uint32_t)FX_BUSY) {
            schedule_retry_status(api, 100u);
        } else {
            (void)begin_close(api, PH_CLOSE_ERROR_WAIT);
        }
        break;
    case PH_CLOSE_ERROR_WAIT:
    case PH_STOP_CLOSE_WAIT:
        finish_close(api);
        break;
    default:
        (void)begin_close(api, PH_CLOSE_ERROR_WAIT);
        break;
    }
    return 0;
}

static int handle_stop_reply(const FxServiceModule *api,
                             const FxServiceReply *reply) {
    if (phase == PH_OPEN_WAIT && reply->result == (uint32_t)FX_OK &&
        reply->value[0] != 0u)
        binding = reply->value[0];
    if (phase == PH_CLOSE_ERROR_WAIT || phase == PH_STOP_CLOSE_WAIT) {
        finish_close(api);
        return 0;
    }
    if (binding)
        (void)begin_close(api, PH_STOP_CLOSE_WAIT);
    else
        phase = PH_STOPPED;
    return 0;
}

static int begin_stop(const FxServiceModule *api) {
    if (phase == PH_STOPPED)
        return 0;
    if (client.pending)
        return 0;
    if (binding)
        (void)begin_close(api, PH_STOP_CLOSE_WAIT);
    else
        phase = PH_STOPPED;
    return 0;
}

static int drive(const FxServiceModule *api) {
    if (!m2.value_ready || !m2.gate_value) {
        if (binding) (void)begin_close(api, PH_CLOSE_ERROR_WAIT);
        return 0;
    }
    switch (phase) {
    case PH_BOOT:
        if (api->time_ms >= next_retry_ms)
            (void)submit_open(api);
        break;
    case PH_RETRY_STATUS:
        if (api->time_ms >= next_retry_ms) {
            if (!submit_status(api))
                schedule_retry_status(api, 100u);
        }
        break;
    case PH_READY:
    case PH_STOPPED:
    default:
        break;
    }
    return 0;
}

int fenestra_module_entry(const FxModuleServices *base) {
    if (!base || base->abi != FX_ABI || base->bytes < (uint32_t)sizeof(FxServiceModule))
        return (int)FX_ARGUMENT;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange)
        return (int)FX_ARGUMENT;
    const uint32_t required = (uint32_t)FX_SDK_QUERY |
                              (uint32_t)FX_SDK_BINDING;
    if ((api->capabilities & required) != required)
        return (int)FX_CAPABILITY;
    (void)opengate_services;
    if (!m2.ready || m2.owner != api->owner || m2.generation != api->generation) {
        mm2_reset(&m2, api->owner, api->generation);
        client = (FxSdkClient){0};
        stop_requested = 0u;
        ext_handle = ext_val = ext_state = ext_wait = ext_pending_val = 0u;
        ext_poll_at = 0u;
        schedule_boot(api, 0u);
    }
    if (api->event == (uint32_t)FX_EVENT_STOP)
        stop_requested = 1u;
    if (phase == PH_STOPPED || mm2_waiting(&m2, api))
        return 0;
    if (client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&client, api, &reply);
        if (taken == FX_BUSY)
            return 0;
        if (taken != FX_OK)
            return (int)taken;
        if (stop_requested) {
            ext_wait = 0u;
            (void)handle_stop_reply(api, &reply);
            return begin_stop(api);
        }
        if (!ext_wait || !og_ext_reply(api, &reply))
            (void)handle_reply(api, &reply);
    }
    if (stop_requested)
        return begin_stop(api);
    if (client.pending || mm2_step(&m2, &client, api, &k_m2_spec))
        return 0;
    if (og_ext_step(api))
        return 0;
    return drive(api);
}
