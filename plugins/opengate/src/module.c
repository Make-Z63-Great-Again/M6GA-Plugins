/* Open Gate policy plugin for C2.01.
 *
 * The plugin owns the format/tier policy tables, geometry rules and state
 * machine (opengate_policy.c, opengate_config.c). At runtime it opens
 * z63.opengate/v2, reads the Port's policy revision, publishes the core and
 * AF policy sets once, and takes the revision returned by each reply. On stop
 * it closes the binding, which makes the Port detach the policy and restore
 * the stock geometry. The Port keeps only fixed firmware addresses, hooks,
 * buffer occupancy/release and restore primitives; no pointer or firmware
 * address crosses this ABI. */
#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "opengate_config.h"
#include "opengate_policy.h"

#include <stdint.h>

_Static_assert(sizeof(og_policy_config_t) + sizeof(uint32_t) ==
               sizeof(FxZ63OpenGatePolicySet), "Open Gate policy wire layout");
_Static_assert(sizeof(og_af_policy_config_t) + sizeof(uint32_t) ==
               sizeof(FxZ63OpenGateAfPolicySet), "Open Gate AF policy wire layout");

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
    PH_AF_POLICY_WAIT,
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

static int submit_af_policy(const FxServiceModule *api) {
    og_af_policy_config_t config;
    if (!og_af_policy_config(&config))
        return 0;
    FxZ63OpenGateAfPolicySet set = {0};
    set.expected_revision = revision;
    copy_bytes((uint8_t *)&set + sizeof(set.expected_revision),
               (const uint8_t *)&config, (uint32_t)sizeof(config));
    if (fx_sdk_z63_opengate_af_policy(&client, api, binding, &set) != FX_OK)
        return 0;
    phase = PH_AF_POLICY_WAIT;
    return 1;
}

static int parse_status(const FxServiceReply *reply) {
    if (reply->result != (uint32_t)FX_OK ||
        reply->bytes != (uint32_t)sizeof(FxZ63OpenGateStatus))
        return 0;
    FxZ63OpenGateStatus status;
    copy_bytes((uint8_t *)&status, reply->data, (uint32_t)sizeof(status));
    revision = status.revision;
    return 1;
}

static int take_revision(const FxServiceReply *reply) {
    if (reply->value[0] > UINT32_MAX)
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
                schedule_boot(api, 100u);
        } else {
            schedule_boot(api, 500u);
        }
        break;
    case PH_STATUS_WAIT:
        if (parse_status(reply)) {
            if (!submit_policy(api))
                schedule_boot(api, 100u);
        } else if (reply->result == (uint32_t)FX_BUSY) {
            schedule_retry_status(api, 100u);
        } else {
            (void)begin_close(api, PH_CLOSE_ERROR_WAIT);
        }
        break;
    case PH_POLICY_WAIT:
        if (reply->result == (uint32_t)FX_OK) {
            if (!take_revision(reply) || !submit_af_policy(api))
                (void)begin_close(api, PH_CLOSE_ERROR_WAIT);
        } else if (reply->result == (uint32_t)FX_STALE) {
            if (!submit_status(api))
                (void)begin_close(api, PH_CLOSE_ERROR_WAIT);
        } else if (reply->result == (uint32_t)FX_BUSY) {
            schedule_retry_status(api, 100u);
        } else {
            (void)begin_close(api, PH_CLOSE_ERROR_WAIT);
        }
        break;
    case PH_AF_POLICY_WAIT:
        if (reply->result == (uint32_t)FX_OK) {
            if (!take_revision(reply)) {
                (void)begin_close(api, PH_CLOSE_ERROR_WAIT);
                break;
            }
            phase = PH_READY;
        } else if (reply->result == (uint32_t)FX_STALE) {
            if (!submit_status(api))
                (void)begin_close(api, PH_CLOSE_ERROR_WAIT);
        } else if (reply->result == (uint32_t)FX_BUSY) {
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
    switch (phase) {
    case PH_BOOT:
        if (api->time_ms >= next_retry_ms)
            (void)submit_open(api);
        break;
    case PH_RETRY_STATUS:
        if (api->time_ms >= next_retry_ms) {
            if (!submit_status(api))
                schedule_boot(api, 100u);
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
    if (!base || base->bytes < (uint32_t)sizeof(FxServiceModule))
        return (int)FX_ARGUMENT;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange)
        return (int)FX_ARGUMENT;
    const uint32_t required = (uint32_t)FX_SDK_QUERY |
                              (uint32_t)FX_SDK_BINDING;
    if ((api->capabilities & required) != required)
        return (int)FX_CAPABILITY;
    (void)opengate_services;
    if (api->event == (uint32_t)FX_EVENT_STOP)
        stop_requested = 1u;
    if (phase == PH_STOPPED)
        return 0;
    if (client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&client, api, &reply);
        if (taken == FX_BUSY)
            return 0;
        if (taken != FX_OK)
            return (int)taken;
        if (stop_requested) {
            (void)handle_stop_reply(api, &reply);
            return begin_stop(api);
        }
        (void)handle_reply(api, &reply);
    }
    if (stop_requested)
        return begin_stop(api);
    return drive(api);
}
