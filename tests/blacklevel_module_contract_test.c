#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "blacklevel_policy.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define GATE_TOKEN UINT64_C(0x1111)
#define MENU_TOKEN UINT64_C(0x2222)
#define SENSOR_TOKEN UINT64_C(0x3333)
#define ROW_TOKEN UINT32_C(0x4444)
#define FEATURE_ID 28u

extern int fenestra_module_entry(const FxModuleServices *);

static FxServiceModule api;
static FxServiceExchange exchange;
static uint32_t generation = 1u;
static uint32_t gate_state;
static uint32_t gate_get_fail;
static uint32_t fail_sensor_open;
static uint32_t gate_get_calls;
static uint32_t gate_get_ok_calls;
static uint32_t gate_set_calls;
static uint32_t card_io_calls;
static uint32_t sensor_open_calls;
static uint32_t sensor_close_calls;
static uint32_t menu_register_calls;
static uint32_t menu_dispatch_calls;
static uint32_t last_gate_set;
static uint32_t last_menu_visible;
static uint32_t last_register_id;
static uint32_t last_dispatch_event;
static uint32_t last_dispatch_value;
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

static void reset_module(void)
{
    memset(&api, 0, sizeof(api));
    memset(&exchange, 0, sizeof(exchange));
    ++generation;
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.owner = 41u;
    api.generation = generation;
    api.capabilities = FX_SDK_CAPS;
    api.exchange = &exchange;
    gate_state = 0u;
    gate_get_fail = 0u;
    fail_sensor_open = 0u;
    gate_get_calls = 0u;
    gate_get_ok_calls = 0u;
    gate_set_calls = 0u;
    card_io_calls = 0u;
    sensor_open_calls = 0u;
    sensor_close_calls = 0u;
    menu_register_calls = 0u;
    menu_dispatch_calls = 0u;
    last_gate_set = UINT32_MAX;
    last_menu_visible = UINT32_MAX;
    last_register_id = 0u;
    last_dispatch_event = 0u;
    last_dispatch_value = UINT32_MAX;
}

static int text_eq(const char *left, const char *right)
{
    while (*left && *left == *right) {
        ++left;
        ++right;
    }
    return *left == *right;
}

static void respond_gate(const FxServiceRequest *request,
                         FxServiceReply *reply)
{
    const uint32_t op = (uint32_t)request->arg[2];
    if (op == FX_Z63_GATE_GET) {
        FxZ63GateRequest gate_request;
        memcpy(&gate_request, request->data, sizeof(gate_request));
        ++gate_get_calls;
        if (gate_request.id_code != FEATURE_ID ||
            gate_request.value != 0u) {
            reply->result = (uint32_t)FX_ARGUMENT;
        } else if (gate_get_fail) {
            reply->result = (uint32_t)FX_INTERRUPTED;
        } else {
            reply->result = (uint32_t)FX_OK;
            reply->value[0] = gate_state;
            ++gate_get_ok_calls;
        }
    } else if (op == FX_Z63_GATE_SET) {
        FxZ63GateRequest gate_request;
        memcpy(&gate_request, request->data, sizeof(gate_request));
        ++gate_set_calls;
        last_gate_set = gate_request.value;
        if (gate_request.id_code == FEATURE_ID &&
            gate_request.value <= 1u) {
            reply->result = (uint32_t)FX_OK;
            gate_state = gate_request.value;
        } else {
            reply->result = (uint32_t)FX_ARGUMENT;
        }
    } else if (op == FX_Z63_GATE_PERSIST) {
        ++card_io_calls;
        reply->result = request->bytes == 0u ? (uint32_t)FX_OK
                                             : (uint32_t)FX_ARGUMENT;
    } else {
        reply->result = (uint32_t)FX_ARGUMENT;
    }
}

static void respond_menu(const FxServiceRequest *request,
                         FxServiceReply *reply)
{
    const uint32_t op = (uint32_t)request->arg[2];
    if (op == FX_Z63_MENU_REGISTER) {
        FxZ63MenuRegister register_request;
        memcpy(&register_request, request->data,
               sizeof(register_request));
        ++menu_register_calls;
        last_register_id = register_request.id_code;
        if (register_request.id_code == FEATURE_ID &&
            register_request.reserved == 0u) {
            reply->result = (uint32_t)FX_OK;
            reply->value[0] = ROW_TOKEN;
        } else {
            reply->result = (uint32_t)FX_ARGUMENT;
        }
    } else if (op == FX_Z63_MENU_SHOW) {
        FxZ63MenuShow show_request;
        memcpy(&show_request, request->data, sizeof(show_request));
        last_menu_visible = show_request.visible;
        reply->result = show_request.handle == ROW_TOKEN
                            ? (uint32_t)FX_OK
                            : (uint32_t)FX_STALE;
    } else if (op == FX_Z63_MENU_UNREGISTER) {
        FxZ63MenuHandle handle_request;
        memcpy(&handle_request, request->data, sizeof(handle_request));
        reply->result = handle_request.handle == ROW_TOKEN
                            ? (uint32_t)FX_OK
                            : (uint32_t)FX_STALE;
    } else if (op == FX_Z63_MENU_DISPATCH) {
        FxZ63MenuDispatch dispatch_request;
        memcpy(&dispatch_request, request->data,
               sizeof(dispatch_request));
        ++menu_dispatch_calls;
        last_dispatch_event = dispatch_request.event;
        last_dispatch_value = dispatch_request.value;
        reply->result = dispatch_request.handle == ROW_TOKEN
                            ? (uint32_t)FX_OK
                            : (uint32_t)FX_STALE;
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
        if (text_eq((const char *)request->data, FX_Z63_GATE_BINDING) &&
            request->arg[1] == FX_Z63_GATE_VERSION) {
            reply.result = (uint32_t)FX_OK;
            reply.value[0] = GATE_TOKEN;
        } else if (text_eq((const char *)request->data,
                           FX_Z63_MENU_BINDING) &&
                   request->arg[1] == FX_Z63_MENU_VERSION) {
            reply.result = (uint32_t)FX_OK;
            reply.value[0] = MENU_TOKEN;
        } else if (text_eq((const char *)request->data,
                           "camera.sensor.black_level") &&
                   request->arg[1] == 1u) {
            ++sensor_open_calls;
            if (fail_sensor_open) {
                reply.result = (uint32_t)FX_CAPABILITY;
            } else {
                reply.result = (uint32_t)FX_OK;
                reply.value[0] = SENSOR_TOKEN;
            }
        } else {
            reply.result = (uint32_t)FX_CAPABILITY;
        }
    } else if (request->operation == FX_S_PLATFORM &&
               request->arg[0] == FX_BIND_CALL &&
               request->arg[1] == GATE_TOKEN) {
        respond_gate(request, &reply);
    } else if (request->operation == FX_S_PLATFORM &&
               request->arg[0] == FX_BIND_CALL &&
               request->arg[1] == MENU_TOKEN) {
        respond_menu(request, &reply);
    } else if (request->operation == FX_S_PLATFORM &&
               request->arg[0] == FX_BIND_CALL &&
               request->arg[1] == SENSOR_TOKEN &&
               request->arg[2] == FX_BIND_CLOSE) {
        ++sensor_close_calls;
        reply.result = (uint32_t)FX_OK;
    } else {
        reply.result = (uint32_t)FX_ARGUMENT;
    }
    exchange.reply = reply;
}

static FxServiceRequest next_request(uint32_t event, uint32_t event_value)
{
    FxServiceRequest none;
    memset(&none, 0, sizeof(none));
    const uint32_t previous = exchange.request.sequence;
    for (uint32_t attempt = 0u; attempt < 32u; ++attempt) {
        api.event = event;
        api.event_value = event_value;
        if (fenestra_module_entry(&api.base) != 0) {
            check(0, "module entry returns zero");
            return none;
        }
        if (exchange.request.sequence != previous) {
            const FxServiceRequest submitted = exchange.request;
            respond(&submitted);
            return submitted;
        }
    }
    return none;
}

static FxServiceRequest drive_to(uint32_t event, uint32_t event_value,
                                 uint64_t binding, uint32_t op)
{
    FxServiceRequest request;
    memset(&request, 0, sizeof(request));
    for (uint32_t attempt = 0u; attempt < 12u; ++attempt) {
        request = next_request(event, event_value);
        if (request.operation == FX_S_PLATFORM &&
            request.arg[0] == FX_BIND_CALL &&
            request.arg[1] == binding && request.arg[2] == op)
            return request;
    }
    return request;
}

static int is_open(const FxServiceRequest *request, const char *name,
                   uint64_t version)
{
    return request->operation == FX_S_PLATFORM &&
           request->arg[0] == FX_BIND_OPEN &&
           request->arg[1] == version && request->bytes == 64u &&
           text_eq((const char *)request->data, name);
}

static int is_call(const FxServiceRequest *request, uint64_t binding,
                   uint32_t op)
{
    return request->operation == FX_S_PLATFORM &&
           request->arg[0] == FX_BIND_CALL &&
           request->arg[1] == binding && request->arg[2] == op;
}

static FxServiceRequest drive_to_open(uint32_t event,
                                      uint32_t event_value,
                                      const char *name, uint64_t version)
{
    FxServiceRequest request;
    memset(&request, 0, sizeof(request));
    for (uint32_t attempt = 0u; attempt < 12u; ++attempt) {
        request = next_request(event, event_value);
        if (is_open(&request, name, version))
            return request;
    }
    return request;
}

int main(void)
{
    FxServiceRequest request;

    reset_module();
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&request, FX_Z63_GATE_BINDING, FX_Z63_GATE_VERSION),
          "opens z63.gate v1 through FxModuleServices");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&request, FX_Z63_MENU_BINDING, FX_Z63_MENU_VERSION),
          "opens z63.menu v1 through FxModuleServices");
    request = drive_to(FX_EVENT_TICK, 0u, GATE_TOKEN, FX_Z63_GATE_GET);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
          "queries the default-off feature gate");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
          "polls the gate while default off");
    check(sensor_open_calls == 0u && menu_register_calls == 0u &&
              gate_set_calls == 0u && card_io_calls == 0u,
          "default off does not attach sensor, register menu or write card");

    gate_state = 1u;
    request = drive_to_open(FX_EVENT_ACTION, 1u,
                            "camera.sensor.black_level", 1u);
    (void)request;
    check(sensor_open_calls == 1u,
          "enabled gate opens camera.sensor.black_level v1");
    request = drive_to(FX_EVENT_TICK, 0u, MENU_TOKEN,
                       FX_Z63_MENU_REGISTER);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_REGISTER) &&
              last_register_id == FEATURE_ID,
          "registers catalog feature 28 on z63.menu");
    request = drive_to(FX_EVENT_TICK, 0u, MENU_TOKEN,
                       FX_Z63_MENU_SHOW);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_SHOW) &&
              last_menu_visible == 1u,
          "shows the registered row after sensor attach");
    request = drive_to(FX_EVENT_ACTION, 1u, MENU_TOKEN,
                       FX_Z63_MENU_DISPATCH);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_event == FX_INPUT_CHANGE &&
              last_dispatch_value == 1u,
          "policy capture action dispatches stills On");

    request = drive_to(FX_EVENT_ACTION, 0u, MENU_TOKEN,
                       FX_Z63_MENU_DISPATCH);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_value == 0u,
          "policy stills opt-out dispatches Off");
    request = drive_to(FX_EVENT_ACTION, 1u, MENU_TOKEN,
                       FX_Z63_MENU_DISPATCH);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_value == 1u,
          "policy stills opt-in dispatches On again");

    gate_state = 0u;
    request = drive_to(FX_EVENT_TICK, 0u, GATE_TOKEN, FX_Z63_GATE_GET);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
          "observes external disable through z63.gate");
    request = drive_to(FX_EVENT_TICK, 0u, MENU_TOKEN,
                       FX_Z63_MENU_DISPATCH);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_value == 0u,
          "disable dispatches stock Off from the policy");
    request = drive_to(FX_EVENT_TICK, 0u, SENSOR_TOKEN, FX_BIND_CLOSE);
    check(is_call(&request, SENSOR_TOKEN, FX_BIND_CLOSE) &&
              sensor_close_calls == 1u,
          "disable releases camera.sensor.black_level");
    request = drive_to(FX_EVENT_TICK, 0u, MENU_TOKEN,
                       FX_Z63_MENU_SHOW);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_SHOW) &&
              last_menu_visible == 0u,
          "disable hides the registered row");
    request = drive_to(FX_EVENT_TICK, 0u, MENU_TOKEN,
                       FX_Z63_MENU_UNREGISTER);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_UNREGISTER),
          "disable unregisters the row");
    check(gate_set_calls == 0u && card_io_calls == 0u,
          "external disable does not rewrite gate or card");

    gate_state = 1u;
    request = drive_to_open(FX_EVENT_ACTION, 1u,
                            "camera.sensor.black_level", 1u);
    (void)request;
    (void)drive_to(FX_EVENT_TICK, 0u, MENU_TOKEN, FX_Z63_MENU_DISPATCH);
    (void)drive_to(FX_EVENT_STOP, 0u, GATE_TOKEN, FX_Z63_GATE_SET);
    check(gate_set_calls > 0u && last_gate_set == 0u,
          "unload clears the feature gate");
    request = drive_to(FX_EVENT_STOP, 0u, GATE_TOKEN,
                       FX_Z63_GATE_PERSIST);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_PERSIST) &&
              card_io_calls == 1u && gate_get_ok_calls > 0u,
          "unload persists only after a successful ready gate query");
    request = drive_to(FX_EVENT_STOP, 0u, MENU_TOKEN,
                       FX_Z63_MENU_DISPATCH);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_value == 0u,
          "unload dispatches stock Off");
    request = drive_to(FX_EVENT_STOP, 0u, SENSOR_TOKEN, FX_BIND_CLOSE);
    check(is_call(&request, SENSOR_TOKEN, FX_BIND_CLOSE),
          "unload closes the sensor binding");
    request = drive_to(FX_EVENT_STOP, 0u, MENU_TOKEN, FX_Z63_MENU_SHOW);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_SHOW) &&
              last_menu_visible == 0u,
          "unload hides the menu row");
    request = drive_to(FX_EVENT_STOP, 0u, MENU_TOKEN,
                       FX_Z63_MENU_UNREGISTER);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_UNREGISTER),
          "unload unregisters the menu row");
    request = next_request(FX_EVENT_STOP, 0u);
    check(request.sequence == 0u,
          "unload quiesces without further service calls");

    reset_module();
    gate_state = 1u;
    fail_sensor_open = 1u;
    (void)drive_to_open(FX_EVENT_TICK, 0u,
                        "camera.sensor.black_level", 1u);
    request = drive_to(FX_EVENT_TICK, 0u, GATE_TOKEN, FX_Z63_GATE_SET);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_SET) &&
              last_gate_set == 0u && menu_register_calls == 0u,
          "sensor open refusal fails closed without registering a row");

    reset_module();
    gate_get_fail = 1u;
    (void)next_request(FX_EVENT_TICK, 0u);
    (void)next_request(FX_EVENT_TICK, 0u);
    (void)drive_to(FX_EVENT_TICK, 0u, GATE_TOKEN, FX_Z63_GATE_GET);
    request = next_request(FX_EVENT_STOP, 0u);
    check(request.sequence == 0u && card_io_calls == 0u &&
              gate_set_calls == 0u,
          "unload before APP_READY performs no persist or gate rewrite");

    check(checks > 0u && failures == 0u, "all contract checks passed");
    printf("SUMMARY %u/%u passed\n", checks - failures, checks);
    return failures == 0u ? 0 : 1;
}
