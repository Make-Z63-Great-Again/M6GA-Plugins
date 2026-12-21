#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define DEHAZE_TOKEN UINT64_C(0x1111)
#define GATE_TOKEN UINT64_C(0x2222)
#define MENU_TOKEN UINT64_C(0x3333)
#define MENU_HANDLE UINT32_C(0x4444)
#define FEATURE_ID 33u

extern int fenestra_module_entry(const FxModuleServices *);

static FxServiceModule api;
static FxServiceExchange exchange;
static uint32_t generation;
static uint32_t gate_state;
static uint32_t setting_value;
static uint32_t setting_preimage_ok;
static uint32_t preimage_result;
static uint32_t pending_toggle;
static uint32_t fail_readback_writes;
static uint32_t write_calls;
static uint32_t write_values[16];
static uint32_t menu_registered_id;
static uint32_t menu_shown;
static uint32_t report_active;
static uint32_t report_strength;
static uint32_t report_checked;
static uint32_t report_ok;
static int32_t report_error;
static uint32_t checks;
static uint32_t failures;

static void check(int condition, const char *name)
{
    ++checks;
    if (condition) {
        printf("PASS %s\n", name);
    } else {
        ++failures;
        printf("FAIL %s\n", name);
    }
}

static int text_eq(const char *left, const char *right)
{
    while (*left && *left == *right) {
        ++left;
        ++right;
    }
    return *left == *right;
}

static void init_case(void)
{
    memset(&api, 0, sizeof(api));
    memset(&exchange, 0, sizeof(exchange));
    ++generation;
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.owner = 77u;
    api.generation = generation;
    api.capabilities = FX_SDK_CAPS;
    api.exchange = &exchange;
    gate_state = 0u;
    setting_value = 0u;
    setting_preimage_ok = 1u;
    preimage_result = (uint32_t)FX_OK;
    pending_toggle = 0u;
    fail_readback_writes = 0u;
    write_calls = 0u;
    memset(write_values, 0, sizeof(write_values));
    menu_registered_id = 0u;
    menu_shown = 0u;
    report_active = 0u;
    report_strength = 0u;
    report_checked = 0u;
    report_ok = 0u;
    report_error = FX_CAPABILITY;
}

static void respond_dehaze(const FxServiceRequest *request,
                           FxServiceReply *reply)
{
    const uint32_t op = (uint32_t)request->arg[2];
    if (op == FX_Z63_DEHAZE_PREIMAGE) {
        reply->result = preimage_result;
        reply->value[0] = preimage_result == 0u ? 1u : 0u;
    } else if (op == FX_Z63_DEHAZE_SETTING_PREIMAGE) {
        reply->result = (uint32_t)FX_OK;
        reply->value[0] = setting_preimage_ok;
    } else if (op == FX_Z63_DEHAZE_GET) {
        reply->result = (uint32_t)FX_OK;
        reply->value[0] = setting_value;
    } else if (op == FX_Z63_DEHAZE_WRITE) {
        FxZ63DehazeWrite write;
        memcpy(&write, request->data, sizeof(write));
        if (request->bytes != sizeof(write) || write.reserved != 0u) {
            reply->result = (uint32_t)FX_ARGUMENT;
            return;
        }
        if (write_calls < sizeof(write_values) / sizeof(write_values[0]))
            write_values[write_calls] = write.value;
        ++write_calls;
        if (fail_readback_writes) {
            --fail_readback_writes;
            setting_value = 3u;
            reply->value[0] = 1u;
            reply->value[1] = 3u;
        } else {
            setting_value = write.value;
            reply->value[0] = 1u;
            reply->value[1] = setting_value;
        }
        reply->result = (uint32_t)FX_OK;
    } else if (op == FX_Z63_DEHAZE_TAKE_TOGGLE) {
        reply->result = (uint32_t)FX_OK;
        if (pending_toggle) {
            --pending_toggle;
            reply->value[0] = 1u;
        }
    } else if (op == FX_Z63_DEHAZE_REPORT) {
        FxZ63DehazeReport report;
        memcpy(&report, request->data, sizeof(report));
        if (request->bytes != sizeof(report) || report.reserved != 0) {
            reply->result = (uint32_t)FX_ARGUMENT;
            return;
        }
        report_active = report.active;
        report_strength = report.strength;
        report_checked = report.preimage_checked;
        report_ok = report.preimage_ok;
        report_error = report.error;
        reply->result = (uint32_t)FX_OK;
    } else {
        reply->result = (uint32_t)FX_ARGUMENT;
    }
}

static void respond_gate(const FxServiceRequest *request,
                         FxServiceReply *reply)
{
    const uint32_t op = (uint32_t)request->arg[2];
    FxZ63GateRequest gate;
    memcpy(&gate, request->data, sizeof(gate));
    if (request->bytes != sizeof(gate) || gate.id_code != FEATURE_ID) {
        reply->result = (uint32_t)FX_ARGUMENT;
        return;
    }
    if (op == FX_Z63_GATE_GET) {
        reply->result = gate.value == 0u ? (uint32_t)FX_OK
                                         : (uint32_t)FX_ARGUMENT;
        reply->value[0] = gate_state;
    } else if (op == FX_Z63_GATE_SET) {
        if (gate.value > 1u) {
            reply->result = (uint32_t)FX_ARGUMENT;
            return;
        }
        gate_state = gate.value;
        reply->result = (uint32_t)FX_OK;
    } else {
        reply->result = (uint32_t)FX_ARGUMENT;
    }
}

static void respond_menu(const FxServiceRequest *request,
                         FxServiceReply *reply)
{
    const uint32_t op = (uint32_t)request->arg[2];
    if (op == FX_Z63_MENU_REGISTER) {
        FxZ63MenuRegister menu;
        memcpy(&menu, request->data, sizeof(menu));
        menu_registered_id = menu.id_code;
        reply->result = (uint32_t)FX_OK;
        reply->value[0] = MENU_HANDLE;
    } else if (op == FX_Z63_MENU_SHOW) {
        FxZ63MenuShow show;
        memcpy(&show, request->data, sizeof(show));
        if (show.handle == MENU_HANDLE && show.visible == 1u)
            menu_shown = 1u;
        reply->result = (uint32_t)FX_OK;
    } else {
        reply->result = (uint32_t)FX_ARGUMENT;
    }
}

static void respond(const FxServiceRequest *request)
{
    FxServiceReply reply;
    memset(&reply, 0, sizeof(reply));
    reply.sequence = request->sequence;
    if (request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_OPEN) {
        if (text_eq((const char *)request->data, FX_Z63_DEHAZE_BINDING) &&
            request->arg[1] == FX_Z63_DEHAZE_VERSION) {
            reply.result = (uint32_t)FX_OK;
            reply.value[0] = DEHAZE_TOKEN;
        } else if (text_eq((const char *)request->data, FX_Z63_GATE_BINDING) &&
                   request->arg[1] == FX_Z63_GATE_VERSION) {
            reply.result = (uint32_t)FX_OK;
            reply.value[0] = GATE_TOKEN;
        } else if (text_eq((const char *)request->data, FX_Z63_MENU_BINDING) &&
                   request->arg[1] == FX_Z63_MENU_VERSION) {
            reply.result = (uint32_t)FX_OK;
            reply.value[0] = MENU_TOKEN;
        } else {
            reply.result = (uint32_t)FX_CAPABILITY;
        }
    } else if (request->operation == FX_S_PLATFORM &&
               request->arg[0] == FX_BIND_CALL &&
               request->arg[1] == DEHAZE_TOKEN) {
        respond_dehaze(request, &reply);
    } else if (request->operation == FX_S_PLATFORM &&
               request->arg[0] == FX_BIND_CALL &&
               request->arg[1] == GATE_TOKEN) {
        respond_gate(request, &reply);
    } else if (request->operation == FX_S_PLATFORM &&
               request->arg[0] == FX_BIND_CALL &&
               request->arg[1] == MENU_TOKEN) {
        respond_menu(request, &reply);
    } else {
        reply.result = (uint32_t)FX_ARGUMENT;
    }
    exchange.reply = reply;
}

static void next_request(uint32_t event)
{
    const uint32_t previous = exchange.request.sequence;
    for (uint32_t attempt = 0u; attempt < 32u; ++attempt) {
        api.event = event;
        event = 0u;
        check(fenestra_module_entry(&api.base) == 0,
              "module entry returns zero");
        if (exchange.request.sequence != previous) {
            const FxServiceRequest request = exchange.request;
            respond(&request);
            return;
        }
    }
    check(0, "module submits a request");
}

static void drive(uint32_t count)
{
    for (uint32_t i = 0u; i < count; ++i)
        next_request(0u);
}

int main(void)
{
    init_case();
    drive(12u);
    check(menu_registered_id == FEATURE_ID && menu_shown == 1u,
          "existing z63.menu registers and shows dehaze");
    check(write_calls == 0u && gate_state == 0u &&
          report_active == 0u && report_strength == 0u,
          "default-off steady state does not touch the stock setting");

    pending_toggle = 1u;
    for (uint32_t i = 0u;
         i < 80u &&
         !(gate_state == 1u && write_calls == 1u && report_active == 1u);
         ++i)
        next_request(0u);
    check(gate_state == 1u && setting_value == 1u && write_calls == 1u &&
          report_active == 1u && report_strength == 1u &&
          report_error == (int32_t)FX_OK,
          "first click arms low strength");

    pending_toggle = 1u;
    for (uint32_t i = 0u; i < 80u && report_strength != 2u; ++i)
        next_request(0u);
    check(gate_state == 1u && setting_value == 2u &&
          report_strength == 2u && write_calls == 2u,
          "second click selects medium strength");

    pending_toggle = 1u;
    for (uint32_t i = 0u; i < 80u && report_strength != 3u; ++i)
        next_request(0u);
    check(gate_state == 1u && setting_value == 3u &&
          report_strength == 3u && write_calls == 3u,
          "third click selects high strength");

    pending_toggle = 1u;
    for (uint32_t i = 0u; i < 80u && gate_state != 0u; ++i)
        next_request(0u);
    drive(6u);
    check(gate_state == 0u && setting_value == 0u &&
          report_active == 0u && report_strength == 0u &&
          write_calls == 4u && write_values[3] == 0u,
          "fourth click restores the original selector and closes gate");

    init_case();
    drive(10u);
    preimage_result = (uint32_t)FX_INTEGRITY;
    pending_toggle = 1u;
    for (uint32_t i = 0u; i < 80u && report_error != (int32_t)FX_INTEGRITY; ++i)
        next_request(0u);
    check(write_calls == 0u && gate_state == 0u &&
          report_checked == 1u && report_ok == 0u &&
          report_error == (int32_t)FX_INTEGRITY,
          "preimage mismatch fails closed before stock writes");

    init_case();
    drive(10u);
    fail_readback_writes = 1u;
    pending_toggle = 1u;
    for (uint32_t i = 0u; i < 100u && write_calls < 2u; ++i)
        next_request(0u);
    drive(8u);
    check(write_calls == 2u && write_values[0] == 1u &&
          write_values[1] == 0u && setting_value == 0u &&
          gate_state == 0u && report_active == 0u &&
          report_error == (int32_t)FX_INTEGRITY,
          "readback mismatch restores original selector and stays off");

    init_case();
    drive(10u);
    pending_toggle = 1u;
    for (uint32_t i = 0u; i < 80u && gate_state != 1u; ++i)
        next_request(0u);
    gate_state = 0u;
    for (uint32_t i = 0u; i < 80u && report_active != 0u; ++i)
        next_request(0u);
    check(setting_value == 0u && report_active == 0u &&
          report_error == (int32_t)FX_OK,
          "external gate-off reconciles by restoring the stock selector");

    init_case();
    drive(10u);
    pending_toggle = 1u;
    for (uint32_t i = 0u; i < 80u && gate_state != 1u; ++i)
        next_request(0u);
    next_request(FX_EVENT_STOP);
    for (uint32_t i = 0u;
         i < 120u && !(setting_value == 0u && report_active == 0u);
         ++i)
        next_request(0u);
    check(setting_value == 0u && report_active == 0u,
          "stop event rolls back an active selection");

    printf("SUMMARY %u/%u passed\n", checks - failures, checks);
    return failures ? 1 : 0;
}
