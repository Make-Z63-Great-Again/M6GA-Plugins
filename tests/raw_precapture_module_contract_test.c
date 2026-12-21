#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"

#include <stdio.h>
#include <string.h>

#define GATE_TOKEN UINT64_C(0x1111)
#define RAW_TOKEN UINT64_C(0x2222)
#define FEATURE_ID 16u

extern int fenestra_module_entry(const FxModuleServices *);

static FxServiceModule api;
static FxServiceExchange exchange;
static FxZ63RawPrecaptureInputs raw_inputs;
static FxZ63RawPrecapturePlan raw_plan;
static FxZ63RawPrecaptureStatus raw_status;
static uint32_t generation = 1u;
static uint32_t gate_state;
static uint32_t fail_gate_open;
static uint32_t fail_raw_open;
static uint32_t gate_get_calls;
static uint32_t gate_set_calls;
static uint32_t gate_persist_calls;
static uint32_t raw_open_calls;
static uint32_t raw_status_calls;
static uint32_t raw_snapshot_calls;
static uint32_t raw_configure_calls;
static uint32_t raw_bad_mode_valid, raw_bad_mode;
static uint32_t last_gate_set;
static uint32_t failures;
static uint32_t checks;

static void check(int condition, const char *name)
{
    ++checks;
    if (condition)
        printf("PASS %s\n", name);
    else {
        ++failures;
        printf("FAIL %s\n", name);
    }
}

static void reset_module(void)
{
    memset(&api, 0, sizeof(api));
    memset(&exchange, 0, sizeof(exchange));
    memset(&raw_inputs, 0, sizeof(raw_inputs));
    memset(&raw_plan, 0, sizeof(raw_plan));
    memset(&raw_status, 0, sizeof(raw_status));
    ++generation;
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.owner = 17u;
    api.generation = generation;
    api.capabilities = FX_SDK_CAPS;
    api.exchange = &exchange;
    raw_inputs.control_on = 1u;
    raw_inputs.hdr_mode = 1u;
    raw_inputs.raw_lossless = 0u;
    raw_inputs.release = 6u;
    raw_inputs.quality = 0u;
    raw_inputs.compression = 4u;
    raw_inputs.jpeg_tier = 0u;
    raw_inputs.star = 0u;
    raw_status.ring_used = 2u;
    raw_status.ring_rejected = 1u;
    raw_status.admitted = 9u;
    raw_status.kept = 8u;
    raw_status.published = 7u;
    raw_status.refused = 3u;
    raw_status.last_refused = 5u;
    gate_state = 0u;
    fail_gate_open = 0u;
    fail_raw_open = 0u;
    gate_get_calls = 0u;
    gate_set_calls = 0u;
    gate_persist_calls = 0u;
    raw_open_calls = 0u;
    raw_status_calls = 0u;
    raw_snapshot_calls = 0u;
    raw_configure_calls = 0u;
    raw_bad_mode_valid = 0u;
    raw_bad_mode = 0u;
    last_gate_set = UINT32_MAX;
}

static int text_eq(const char *left, const char *right)
{
    while (*left && *left == *right) {
        ++left;
        ++right;
    }
    return *left == *right;
}

static void respond(const FxServiceRequest *request)
{
    FxServiceReply reply;
    memset(&reply, 0, sizeof(reply));
    reply.sequence = request->sequence;

    if (request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_OPEN) {
        check(request->bytes == 64u, "open uses copied 64-byte name");
        if (text_eq((const char *)request->data, FX_Z63_GATE_BINDING)) {
            if (fail_gate_open) {
                reply.result = FX_CAPABILITY;
            } else {
                reply.result = FX_OK;
                reply.value[0] = GATE_TOKEN;
            }
        } else if (text_eq((const char *)request->data,
                           FX_Z63_RAW_PRECAPTURE_BINDING)) {
            ++raw_open_calls;
            if (fail_raw_open || !gate_state) {
                reply.result = FX_CAPABILITY;
            } else {
                reply.result = FX_OK;
                reply.value[0] = RAW_TOKEN;
            }
        } else {
            reply.result = FX_CAPABILITY;
        }
        exchange.reply = reply;
        return;
    }
    if (request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_CALL &&
        request->arg[1] == GATE_TOKEN) {
        uint32_t op = (uint32_t)request->arg[2];
        if (op == FX_Z63_GATE_GET) {
            FxZ63GateRequest gate_request;
            memcpy(&gate_request, request->data, sizeof(gate_request));
            ++gate_get_calls;
            reply.result = gate_request.id_code == FEATURE_ID &&
                                   gate_request.value == 0u ?
                               FX_OK : FX_ARGUMENT;
            reply.value[0] = gate_state;
        } else if (op == FX_Z63_GATE_SET) {
            FxZ63GateRequest gate_request;
            memcpy(&gate_request, request->data, sizeof(gate_request));
            ++gate_set_calls;
            last_gate_set = gate_request.value;
            reply.result = gate_request.id_code == FEATURE_ID &&
                                   gate_request.value <= 1u ?
                               FX_OK : FX_ARGUMENT;
            if (reply.result == FX_OK)
                gate_state = gate_request.value;
        } else if (op == FX_Z63_GATE_PERSIST) {
            ++gate_persist_calls;
            check(gate_get_calls != 0u,
                  "gate persist only after a ready gate query");
            reply.result = request->bytes == 0u ? FX_OK : FX_ARGUMENT;
        } else {
            reply.result = FX_ARGUMENT;
        }
        exchange.reply = reply;
        return;
    }
    if (request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_CALL &&
        request->arg[1] == RAW_TOKEN) {
        uint32_t op = (uint32_t)request->arg[2];
        if (op == FX_Z63_RAW_PRECAPTURE_SNAPSHOT) {
            ++raw_snapshot_calls;
            reply.result = request->bytes == 0u ? FX_OK : FX_ARGUMENT;
            if (reply.result == FX_OK) {
                memcpy(reply.data, &raw_inputs, sizeof(raw_inputs));
                reply.bytes = (uint32_t)sizeof(raw_inputs);
            }
        } else if (op == FX_Z63_RAW_PRECAPTURE_CONFIGURE) {
            ++raw_configure_calls;
            reply.result = request->bytes == (uint32_t)sizeof(raw_plan) ?
                               FX_OK : FX_ARGUMENT;
            if (reply.result == FX_OK) {
                memcpy(&raw_plan, request->data, sizeof(raw_plan));
                const uint32_t ring_used = raw_status.ring_used;
                const uint32_t ring_rejected = raw_status.ring_rejected;
                const uint32_t admitted = raw_status.admitted;
                const uint32_t kept = raw_status.kept;
                const uint32_t published = raw_status.published;
                const uint32_t refused = raw_status.refused;
                const uint32_t last_refused = raw_status.last_refused;
                memset(&raw_status, 0, sizeof(raw_status));
                raw_status.allowed = raw_inputs.control_on;
                raw_status.release = raw_inputs.release;
                raw_status.quality = raw_inputs.quality;
                raw_status.compression = raw_inputs.compression;
                raw_status.frame_mode = raw_bad_mode_valid ?
                    raw_bad_mode : raw_plan.status_frame_mode;
                raw_status.hsfc = raw_plan.status_hsfc;
                raw_status.ring_used = ring_used;
                raw_status.ring_rejected = ring_rejected;
                raw_status.admitted = admitted;
                raw_status.kept = kept;
                raw_status.published = published;
                raw_status.refused = refused;
                raw_status.last_refused = last_refused;
            }
        } else if (op == FX_Z63_RAW_PRECAPTURE_STATUS) {
            ++raw_status_calls;
            reply.result = request->bytes == 0u ? FX_OK : FX_ARGUMENT;
            if (reply.result == FX_OK) {
                memcpy(reply.data, &raw_status, sizeof(raw_status));
                reply.bytes = (uint32_t)sizeof(raw_status);
            }
        } else {
            reply.result = FX_ARGUMENT;
        }
        exchange.reply = reply;
        return;
    }
    reply.result = FX_ARGUMENT;
    exchange.reply = reply;
}

static FxServiceRequest next_request(uint32_t event, uint32_t event_value)
{
    FxServiceRequest failed;
    memset(&failed, 0, sizeof(failed));
    for (uint32_t attempt = 0u; attempt < 16u; ++attempt) {
        uint32_t previous = exchange.request.sequence;
        api.event = event;
        api.event_value = event_value;
        if (fenestra_module_entry(&api.base) != 0) {
            check(0, "module entry returns zero");
            return failed;
        }
        if (exchange.request.sequence != previous) {
            FxServiceRequest submitted = exchange.request;
            respond(&submitted);
            return submitted;
        }
    }
    check(0, "module submits bounded request");
    return failed;
}

static int is_open(const FxServiceRequest *request, const char *name)
{
    return request->operation == FX_S_PLATFORM &&
           request->arg[0] == FX_BIND_OPEN &&
           request->arg[1] == 1u && request->bytes == 64u &&
           text_eq((const char *)request->data, name);
}

static int is_call(const FxServiceRequest *request, uint64_t binding,
                   uint32_t op)
{
    return request->operation == FX_S_PLATFORM &&
           request->arg[0] == FX_BIND_CALL &&
           request->arg[1] == binding &&
           request->arg[2] == op;
}

static void quiesce_stop(void)
{
    uint32_t sequence = exchange.request.sequence;
    api.event = FX_EVENT_STOP;
    api.event_value = 0u;
    check(fenestra_module_entry(&api.base) == 0,
          "stopped module entry returns zero");
    check(exchange.request.sequence == sequence,
          "stopped module issues no further service request");
}

int main(void)
{
    reset_module();
    fail_gate_open = 1u;
    FxServiceRequest request = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&request, FX_Z63_GATE_BINDING),
          "opens z63.gate v1 through FxModuleServices");
    check(raw_open_calls == 0u,
          "does not open raw status before gate is ready");
    fail_gate_open = 0u;
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&request, FX_Z63_GATE_BINDING),
          "retries z63.gate after capability refusal");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
          "queries raw_precapture gate 16 after open");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
          "polls gate while default off");
    check(raw_open_calls == 0u && raw_status_calls == 0u &&
              gate_set_calls == 0u && gate_persist_calls == 0u,
          "default off performs no raw status, gate write or card I/O");

    gate_state = 1u;
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
          "reads enabled gate state before raw service open");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&request, FX_Z63_RAW_PRECAPTURE_BINDING),
          "opens z63.raw.precapture v1 only after gate enable");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, RAW_TOKEN, FX_Z63_RAW_PRECAPTURE_SNAPSHOT),
          "requests scalar inputs through raw binding");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, RAW_TOKEN, FX_Z63_RAW_PRECAPTURE_CONFIGURE) &&
              request.arg[2] == FX_Z63_RAW_PRECAPTURE_CONFIGURE &&
              raw_configure_calls == 1u,
          "publishes plugin-owned hook plan");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, RAW_TOKEN, FX_Z63_RAW_PRECAPTURE_STATUS),
          "requests real scalar status through raw binding");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
          "returns to gate monitoring after policy evaluation");
    check(raw_snapshot_calls == 1u && raw_configure_calls == 1u &&
              raw_status_calls == 1u && gate_set_calls == 0u &&
              gate_persist_calls == 0u,
          "valid C15 RAW+JPEG status is accepted without card I/O");

    raw_bad_mode_valid = 1u;
    raw_bad_mode = FX_Z63_RAW_PRECAPTURE_FRAME_JPEG;
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, RAW_TOKEN, FX_Z63_RAW_PRECAPTURE_SNAPSHOT),
          "queries fresh inputs after gate remains enabled");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, RAW_TOKEN, FX_Z63_RAW_PRECAPTURE_CONFIGURE),
          "republishes the refreshed policy plan");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, RAW_TOKEN, FX_Z63_RAW_PRECAPTURE_STATUS),
          "queries status again after gate remains enabled");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_SET) &&
              last_gate_set == 0u,
          "inconsistent policy status fails closed by clearing gate");
    check(gate_persist_calls == 0u,
          "runtime fail-close performs no card I/O");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET) &&
              gate_state == 0u,
          "observed gate is off after fail-close");

    reset_module();
    gate_state = 1u;
    raw_inputs.control_on = 0u;
    (void)next_request(FX_EVENT_TICK, 0u);
    (void)next_request(FX_EVENT_TICK, 0u);
    (void)next_request(FX_EVENT_TICK, 0u);
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, RAW_TOKEN, FX_Z63_RAW_PRECAPTURE_SNAPSHOT),
          "master-off inputs are queried");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, RAW_TOKEN, FX_Z63_RAW_PRECAPTURE_CONFIGURE),
          "master-off policy plan is published inactive");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, RAW_TOKEN, FX_Z63_RAW_PRECAPTURE_STATUS),
          "master-off status is still queried");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET) &&
              gate_state == 1u && gate_set_calls == 0u,
          "master-off status leaves enabled feature gate untouched");

    reset_module();
    gate_state = 1u;
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&request, FX_Z63_GATE_BINDING),
          "fresh unload run opens z63.gate");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
          "fresh unload run queries enabled gate");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&request, FX_Z63_RAW_PRECAPTURE_BINDING),
          "fresh unload run opens raw status service");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, RAW_TOKEN, FX_Z63_RAW_PRECAPTURE_SNAPSHOT),
          "fresh unload run reads raw inputs");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, RAW_TOKEN, FX_Z63_RAW_PRECAPTURE_CONFIGURE),
          "fresh unload run publishes plan");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, RAW_TOKEN, FX_Z63_RAW_PRECAPTURE_STATUS),
          "fresh unload run evaluates status");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
          "fresh unload run returns to gate monitoring");

    request = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_SET) &&
              last_gate_set == 0u,
          "unload clears raw gate to restore stock");
    check(gate_persist_calls == 0u,
          "unload clears gate before any card persistence");
    request = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_PERSIST),
          "unload persists cleared gate after ready query");
    check(gate_persist_calls == 1u,
          "gate persistence is the only card I/O on unload");
    api.event = FX_EVENT_STOP;
    api.event_value = 0u;
    check(fenestra_module_entry(&api.base) == 0,
          "unload consumes final persist reply");
    quiesce_stop();
    quiesce_stop();
    check(gate_persist_calls == 1u && gate_set_calls == 1u,
          "unload is idempotent after reaching stopped state");

    reset_module();
    fail_gate_open = 1u;
    (void)next_request(FX_EVENT_TICK, 0u);
    api.event = FX_EVENT_STOP;
    api.event_value = 0u;
    (void)fenestra_module_entry(&api.base);
    api.event = FX_EVENT_STOP;
    api.event_value = 0u;
    (void)fenestra_module_entry(&api.base);
    quiesce_stop();
    check(gate_persist_calls == 0u && gate_set_calls == 0u,
          "unload without ready gate performs no gate write or card I/O");

    check(checks > 0u && failures == 0u, "all contract checks passed");
    printf("SUMMARY %u/%u passed\n", checks - failures, checks);
    return failures == 0u ? 0 : 1;
}
