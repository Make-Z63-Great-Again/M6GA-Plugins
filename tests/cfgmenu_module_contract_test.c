#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"

#include <stdio.h>
#include <string.h>

#define MENU_TOKEN UINT64_C(0x1111)
#define GATE_TOKEN UINT64_C(0x2222)
#define ROW_TOKEN UINT64_C(0x3333)
#define FEATURE_ID 2u

extern int fenestra_module_entry(const FxModuleServices *);

static FxServiceModule api;
static FxServiceExchange exchange;
static uint32_t generation = 1u;
static uint32_t gate_state;
static uint32_t fail_menu_open;
static uint32_t fail_menu_register;
static uint32_t gate_get_calls;
static uint32_t gate_get_ok_calls;
static uint32_t gate_set_calls;
static uint32_t card_io_calls;
static uint32_t persist_before_ready;
static uint32_t menu_register_calls;
static uint32_t menu_show_calls;
static uint32_t menu_unregister_calls;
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
    api.owner = 17u;
    api.generation = generation;
    api.capabilities = FX_SDK_CAPS;
    api.exchange = &exchange;
    gate_state = 0u;
    fail_menu_open = 0u;
    fail_menu_register = 0u;
    gate_get_calls = 0u;
    gate_get_ok_calls = 0u;
    gate_set_calls = 0u;
    card_io_calls = 0u;
    persist_before_ready = 0u;
    menu_register_calls = 0u;
    menu_show_calls = 0u;
    menu_unregister_calls = 0u;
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

static void respond(const FxServiceRequest *request)
{
    FxServiceReply reply;
    memset(&reply, 0, sizeof(reply));
    reply.sequence = request->sequence;
    if (request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_OPEN) {
        check(request->bytes == 64u && request->arg[1] == 1u,
              "open uses copied 64-byte name and v1");
        if (text_eq((const char *)request->data, FX_Z63_MENU_BINDING)) {
            if (fail_menu_open) {
                reply.result = FX_CAPABILITY;
            } else {
                reply.result = FX_OK;
                reply.value[0] = MENU_TOKEN;
                reply.value[1] = (uint64_t)FX_BIND_DEVICE;
                reply.value[2] = (uint64_t)FX_CALL_DEVICE;
            }
        } else if (text_eq((const char *)request->data,
                           FX_Z63_GATE_BINDING)) {
            reply.result = FX_OK;
            reply.value[0] = GATE_TOKEN;
            reply.value[1] = (uint64_t)FX_BIND_DEVICE;
            reply.value[2] = (uint64_t)FX_CALL_DEVICE;
        } else {
            reply.result = FX_CAPABILITY;
        }
        exchange.reply = reply;
        return;
    }
    if (request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_CALL &&
        request->arg[1] == MENU_TOKEN) {
        uint32_t op = (uint32_t)request->arg[2];
        if (op == FX_Z63_MENU_REGISTER &&
            request->bytes == (uint32_t)sizeof(FxZ63MenuRegister)) {
            FxZ63MenuRegister register_request;
            memcpy(&register_request, request->data,
                   sizeof(register_request));
            ++menu_register_calls;
            last_register_id = register_request.id_code;
            if (register_request.reserved) {
                reply.result = FX_ARGUMENT;
            } else if (fail_menu_register) {
                reply.result = FX_STATE;
            } else if (register_request.id_code == FEATURE_ID) {
                reply.result = FX_OK;
                reply.value[0] = ROW_TOKEN;
            } else {
                reply.result = FX_ARGUMENT;
            }
        } else if (op == FX_Z63_MENU_SHOW &&
                   request->bytes == (uint32_t)sizeof(FxZ63MenuShow)) {
            FxZ63MenuShow show_request;
            memcpy(&show_request, request->data, sizeof(show_request));
            ++menu_show_calls;
            last_menu_visible = show_request.visible;
            reply.result = show_request.handle == (uint32_t)ROW_TOKEN &&
                                   show_request.visible <= 1u ?
                               FX_OK : FX_STALE;
        } else if (op == FX_Z63_MENU_UNREGISTER &&
                   request->bytes == (uint32_t)sizeof(FxZ63MenuHandle)) {
            FxZ63MenuHandle handle_request;
            memcpy(&handle_request, request->data,
                   sizeof(handle_request));
            ++menu_unregister_calls;
            reply.result = handle_request.handle == (uint32_t)ROW_TOKEN ?
                               FX_OK : FX_STALE;
        } else if (op == FX_Z63_MENU_DISPATCH &&
                   request->bytes == (uint32_t)sizeof(FxZ63MenuDispatch)) {
            FxZ63MenuDispatch dispatch_request;
            memcpy(&dispatch_request, request->data,
                   sizeof(dispatch_request));
            ++menu_dispatch_calls;
            last_dispatch_event = dispatch_request.event;
            last_dispatch_value = dispatch_request.value;
            reply.result = dispatch_request.handle == (uint32_t)ROW_TOKEN ?
                               FX_OK : FX_STALE;
        } else {
            reply.result = FX_ARGUMENT;
        }
        exchange.reply = reply;
        return;
    }
    if (request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_CALL &&
        request->arg[1] == GATE_TOKEN) {
        uint32_t op = (uint32_t)request->arg[2];
        if (op == FX_Z63_GATE_GET &&
            request->bytes == (uint32_t)sizeof(FxZ63GateRequest)) {
            FxZ63GateRequest gate_request;
            memcpy(&gate_request, request->data, sizeof(gate_request));
            ++gate_get_calls;
            if (gate_request.id_code == FEATURE_ID &&
                gate_request.value == 0u) {
                reply.result = FX_OK;
                reply.value[0] = gate_state;
                ++gate_get_ok_calls;
            } else {
                reply.result = FX_ARGUMENT;
            }
        } else if (op == FX_Z63_GATE_SET &&
                   request->bytes == (uint32_t)sizeof(FxZ63GateRequest)) {
            FxZ63GateRequest gate_request;
            memcpy(&gate_request, request->data, sizeof(gate_request));
            ++gate_set_calls;
            last_gate_set = gate_request.value;
            if (gate_request.id_code == FEATURE_ID &&
                gate_request.value <= 1u) {
                reply.result = FX_OK;
                gate_state = gate_request.value;
            } else {
                reply.result = FX_ARGUMENT;
            }
        } else if (op == FX_Z63_GATE_PERSIST && request->bytes == 0u) {
            ++card_io_calls;
            if (gate_get_ok_calls == 0u) {
                ++persist_before_ready;
                reply.result = FX_STATE;
            } else {
                reply.result = FX_OK;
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
    FxServiceRequest empty;
    memset(&empty, 0, sizeof(empty));
    for (uint32_t attempt = 0u; attempt < 128u; ++attempt) {
        uint32_t previous = exchange.request.sequence;
        api.event = event;
        api.event_value = event_value;
        if (fenestra_module_entry(&api.base) != 0) {
            check(0, "module entry returns zero");
            return empty;
        }
        if (exchange.request.sequence != previous) {
            FxServiceRequest submitted = exchange.request;
            respond(&submitted);
            return submitted;
        }
    }
    check(0, "module submits bounded request");
    return empty;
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

static void setup_enabled_row(void)
{
    FxServiceRequest request;
    gate_state = 1u;
    fail_menu_open = 1u;
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&request, FX_Z63_MENU_BINDING),
          "attempts z63.menu open while default off");
    fail_menu_open = 0u;
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&request, FX_Z63_MENU_BINDING),
          "retries z63.menu after capability refusal");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&request, FX_Z63_GATE_BINDING),
          "opens z63.gate v1 after menu succeeds");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
          "queries gate before menu registration or card I/O");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_REGISTER) &&
              last_register_id == FEATURE_ID,
          "registers catalog cfgmenu feature 2");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_SHOW) &&
              last_menu_visible == 1u,
          "shows the enabled cfgmenu row");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_event == FX_INPUT_CHANGE &&
              last_dispatch_value == 1u,
          "arm confirmation dispatches enabled policy state");
}

int main(void)
{
    FxServiceRequest request;
    uint32_t sequence;

    reset_module();
    setup_enabled_row();
    check(gate_set_calls == 0u && card_io_calls == 0u &&
              persist_before_ready == 0u,
          "enable observation performs no write before policy action");

    gate_state = 1u;
    request = next_request(FX_EVENT_ACTION, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_SET) &&
              last_gate_set == 0u,
          "policy DISABLE action clears gate through z63.gate");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_event == FX_INPUT_CHANGE &&
              last_dispatch_value == 0u,
          "disable restores stock menu row through policy");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_SHOW) &&
              last_menu_visible == 0u,
          "disable hides the cfgmenu row");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_UNREGISTER),
          "disable unregisters the cfgmenu row");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
          "disable returns to default-off gate polling");
    check(card_io_calls == 0u,
          "normal disable does not issue card I/O");

    reset_module();
    gate_state = 1u;
    (void)next_request(FX_EVENT_TICK, 0u);
    (void)next_request(FX_EVENT_TICK, 0u);
    (void)next_request(FX_EVENT_TICK, 0u);
    (void)next_request(FX_EVENT_TICK, 0u);
    (void)next_request(FX_EVENT_TICK, 0u);
    (void)next_request(FX_EVENT_TICK, 0u);
    (void)next_request(FX_EVENT_TICK, 0u);
    request = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_SET) &&
              last_gate_set == 0u,
          "unload clears the enabled cfgmenu gate");
    request = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_PERSIST) &&
              card_io_calls == 1u,
          "unload persists only after confirmed ready GET and gate clear");
    request = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_value == 0u,
          "unload dispatches stock row state before hiding");
    request = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_SHOW) &&
              last_menu_visible == 0u,
          "unload hides the cfgmenu row");
    request = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_UNREGISTER),
          "unload unregisters the cfgmenu row");
    sequence = exchange.request.sequence;
    for (uint32_t i = 0u; i < 3u; ++i) {
        api.event = FX_EVENT_STOP;
        check(fenestra_module_entry(&api.base) == 0,
              "quiescent unload entry returns zero");
    }
    check(exchange.request.sequence == sequence &&
              persist_before_ready == 0u,
          "unload quiesces without repeated service calls or early I/O");

    reset_module();
    gate_state = 1u;
    fail_menu_register = 1u;
    (void)next_request(FX_EVENT_TICK, 0u);
    (void)next_request(FX_EVENT_TICK, 0u);
    (void)next_request(FX_EVENT_TICK, 0u);
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_REGISTER),
          "duplicate menu registration is observed");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_SET) &&
              last_gate_set == 0u,
          "missing dispatch row fails closed by clearing enabled gate");
    check(menu_show_calls == 0u && menu_dispatch_calls == 0u,
          "failed registration never advertises or dispatches policy");

    reset_module();
    api.event = FX_EVENT_STOP;
    check(fenestra_module_entry(&api.base) == 0,
          "unload before open returns zero");
    check(exchange.request.sequence == 0u && card_io_calls == 0u &&
              persist_before_ready == 0u,
          "unload before APP_READY performs no card I/O");

    check(checks > 0u && failures == 0u, "all cfgmenu contract checks passed");
    printf("SUMMARY %u/%u passed\n", checks - failures, checks);
    return failures == 0u ? 0 : 1;
}
