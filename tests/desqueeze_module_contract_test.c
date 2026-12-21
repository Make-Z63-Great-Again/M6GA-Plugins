#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "desqueeze_policy.h"

#include <stdio.h>
#include <string.h>

#define MENU_TOKEN UINT64_C(0x1111)
#define GATE_TOKEN UINT64_C(0x2222)
#define ROW_TOKEN UINT32_C(0x3333)
#define FEATURE_ID 23u

extern int fenestra_module_entry(const FxModuleServices *);

static FxServiceModule api;
static FxServiceExchange exchange;
static uint32_t generation = 1u;
static uint32_t gate_state;
static uint32_t fail_menu_open;
static uint32_t fail_menu_register;
static uint32_t card_io_calls;
static uint32_t gate_get_calls;
static uint32_t gate_set_calls;
static uint32_t menu_dispatch_calls;
static uint32_t last_gate_set;
static uint32_t last_menu_visible;
static uint32_t last_dispatch_event;
static uint32_t last_dispatch_value;
static uint32_t last_register_id;
static uint32_t auto_ui = 1u;
static int32_t queued_ui_value = -1;
static uint32_t ui_put_calls;
static uint32_t ui_option_count;
static uint32_t ui_last_value;
static uint32_t ui_last_enabled;
static char ui_last_label[64];
static char ui_option_zero[64];
static uint32_t failures;
static uint32_t checks;

static void check(int condition, const char *name) {
    ++checks;
    if (condition)
        printf("PASS %s\n", name);
    else {
        ++failures;
        printf("FAIL %s\n", name);
    }
}

static void reset_module(void) {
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
    card_io_calls = 0u;
    gate_get_calls = 0u;
    gate_set_calls = 0u;
    menu_dispatch_calls = 0u;
    last_gate_set = UINT32_MAX;
    last_menu_visible = UINT32_MAX;
    last_dispatch_event = 0u;
    last_dispatch_value = 0u;
    last_register_id = 0u;
    auto_ui = 1u;
    queued_ui_value = -1;
    ui_put_calls = 0u;
    ui_option_count = 0u;
    ui_last_value = 0u;
    ui_last_enabled = 0u;
    memset(ui_last_label, 0, sizeof(ui_last_label));
    memset(ui_option_zero, 0, sizeof(ui_option_zero));
}

static int text_eq(const char *left, const char *right) {
    while (*left && *left == *right) {
        ++left;
        ++right;
    }
    return *left == *right;
}

static void respond(const FxServiceRequest *request) {
    FxServiceReply reply;
    memset(&reply, 0, sizeof(reply));
    reply.sequence = request->sequence;
    if (request->operation == FX_S_UI && request->arg[0] == FX_UI_PUT) {
        FxUiControl control;
        memcpy(&control, request->data, sizeof(control));
        ++ui_put_calls;
        ui_last_value = control.value;
        ui_last_enabled = (control.flags & FX_UI_ENABLED) != 0u ? 1u : 0u;
        memcpy(ui_last_label, control.label, sizeof(ui_last_label));
        if (control.kind == FX_UI_CHOICE) {
            ui_option_count = control.option_count;
            memcpy(ui_option_zero, control.options[0], sizeof(ui_option_zero));
        } else {
            ui_option_count = 0u;
        }
        reply.result = FX_OK;
        exchange.reply = reply;
        return;
    }
    if (request->operation == FX_S_UI && request->arg[0] == FX_UI_POLL) {
        if (queued_ui_value >= 0) {
            FxUiEvent event;
            memset(&event, 0, sizeof(event));
            event.serial = exchange.request.sequence;
            event.control = UINT32_C(0xD501);
            event.event = FX_INPUT_CHANGE;
            event.value = (uint32_t)queued_ui_value;
            queued_ui_value = -1;
            reply.result = FX_OK;
            reply.bytes = (uint32_t)sizeof(event);
            memcpy(reply.data, &event, sizeof(event));
        } else {
            reply.result = FX_EMPTY;
        }
        exchange.reply = reply;
        return;
    }
    if (request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_OPEN) {
        check(request->bytes == 64u, "open uses copied 64-byte name");
        if (text_eq((const char *)request->data, FX_Z63_MENU_BINDING)) {
            if (fail_menu_open)
                reply.result = FX_CAPABILITY;
            else {
                reply.result = FX_OK;
                reply.value[0] = MENU_TOKEN;
            }
        } else if (text_eq((const char *)request->data,
                           FX_Z63_GATE_BINDING)) {
            reply.result = FX_OK;
            reply.value[0] = GATE_TOKEN;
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
        if (op == FX_Z63_MENU_REGISTER) {
            FxZ63MenuRegister register_request;
            memcpy(&register_request, request->data,
                   sizeof(register_request));
            last_register_id = register_request.id_code;
            if (fail_menu_register)
                reply.result = FX_STATE;
            else
                reply.result = (register_request.id_code == FEATURE_ID &&
                                !register_request.reserved) ?
                                   FX_OK : FX_ARGUMENT;
            if (reply.result == FX_OK)
                reply.value[0] = ROW_TOKEN;
        } else if (op == FX_Z63_MENU_SHOW) {
            FxZ63MenuShow show_request;
            memcpy(&show_request, request->data, sizeof(show_request));
            last_menu_visible = show_request.visible;
            reply.result = show_request.handle == ROW_TOKEN ?
                               FX_OK : FX_STALE;
        } else if (op == FX_Z63_MENU_UNREGISTER) {
            FxZ63MenuHandle unregister_request;
            memcpy(&unregister_request, request->data,
                   sizeof(unregister_request));
            reply.result = unregister_request.handle == ROW_TOKEN ?
                               FX_OK : FX_STALE;
        } else if (op == FX_Z63_MENU_DISPATCH) {
            FxZ63MenuDispatch dispatch_request;
            memcpy(&dispatch_request, request->data,
                   sizeof(dispatch_request));
            ++menu_dispatch_calls;
            last_dispatch_event = dispatch_request.event;
            last_dispatch_value = dispatch_request.value;
            reply.result = dispatch_request.handle == ROW_TOKEN ?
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
            ++card_io_calls;
            reply.result = request->bytes == 0u ? FX_OK : FX_ARGUMENT;
        } else {
            reply.result = FX_ARGUMENT;
        }
        exchange.reply = reply;
        return;
    }
    reply.result = FX_ARGUMENT;
    exchange.reply = reply;
}

static FxServiceRequest next_request(uint32_t event, uint32_t event_value) {
    for (uint32_t attempt = 0u; attempt < 16u; ++attempt) {
        uint32_t previous = exchange.request.sequence;
        api.event = event;
        api.event_value = event_value;
        if (fenestra_module_entry(&api.base) != FX_OK) {
            check(0, "module entry returns zero");
            FxServiceRequest failed;
            memset(&failed, 0, sizeof(failed));
            return failed;
        }
        if (exchange.request.sequence != previous) {
            FxServiceRequest submitted = exchange.request;
            respond(&submitted);
            if (auto_ui && submitted.operation == FX_S_UI &&
                (submitted.arg[0] == FX_UI_PUT || submitted.arg[0] == FX_UI_POLL))
                continue;
            return submitted;
        }
    }
    check(0, "module submits bounded request");
    FxServiceRequest failed;
    memset(&failed, 0, sizeof(failed));
    return failed;
}

static int is_open(const FxServiceRequest *request, const char *name) {
    return request->operation == FX_S_PLATFORM &&
           request->arg[0] == FX_BIND_OPEN &&
           request->arg[1] == 1u && request->bytes == 64u &&
           text_eq((const char *)request->data, name);
}

static int is_call(const FxServiceRequest *request, uint64_t binding,
                   uint32_t op) {
    return request->operation == FX_S_PLATFORM &&
           request->arg[0] == FX_BIND_CALL &&
           request->arg[1] == binding &&
           request->arg[2] == op;
}

static uint32_t pack_dispatch(uint32_t y0, uint32_t y1,
                              uint32_t open_y0, uint32_t open_y1) {
    return (y0 >> 1) | ((y1 >> 1) << 7) | ((open_y0 >> 1) << 16) |
           ((open_y1 >> 1) << 23);
}

int main(void) {
    reset_module();
    fail_menu_open = 1u;
    FxServiceRequest request = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&request, FX_Z63_MENU_BINDING),
          "opens z63.menu v1 through FxModuleServices");
    check(fail_menu_open == 1u, "open refusal is not treated as ready");
    fail_menu_open = 0u;
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&request, FX_Z63_MENU_BINDING),
          "retries z63.menu after capability refusal");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&request, FX_Z63_GATE_BINDING),
          "opens z63.gate v1 after menu binding succeeds");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
          "queries gate before menu registration or card I/O");
    check(gate_get_calls == 1u && card_io_calls == 0u,
          "successful gate query establishes APP_READY");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_REGISTER) &&
              last_register_id == FEATURE_ID,
          "registers catalog feature 23 on z63.menu");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_SHOW) &&
              last_menu_visible == 1u,
          "shows the registered menu row");
    request = next_request(FX_EVENT_ACTION, FX_Z63_DESQ_200);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
          "polls gate while default-off");
    check(menu_dispatch_calls == 0u && gate_set_calls == 0u &&
              card_io_calls == 0u,
          "default off performs no policy write or card I/O");
    check(ui_put_calls >= 2u && ui_option_count == FX_Z63_DESQ_COUNT &&
              text_eq(ui_option_zero, "Off") && ui_last_enabled == 0u &&
              ui_last_value == FX_Z63_DESQ_OFF,
          "default off exposes plugin-owned eight-ratio UI disabled");

    gate_state = 1u;
    request = next_request(FX_EVENT_ACTION, FX_Z63_DESQ_200);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
          "reads enabled gate state before application");
    request = next_request(FX_EVENT_ACTION, FX_Z63_DESQ_200);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_event == FX_INPUT_CHANGE &&
              last_dispatch_value == pack_dispatch(198u, 486u, 170u, 510u),
          "dispatches 2.00x fitted rows computed by desqueeze_policy.c");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
          "replies are taken before the next service request");

    gate_state = 0u;
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
          "observes disable through z63.gate");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_value == pack_dispatch(54u, 630u, 0u, 682u),
          "disable dispatches stock rows from the policy");
    check(gate_set_calls == 0u && card_io_calls == 0u,
          "already-off disable does not rewrite gate or card");

    gate_state = 1u;
    request = next_request(FX_EVENT_ACTION, FX_Z63_DESQ_150);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
          "reads enabled state before unload");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_value == pack_dispatch(150u, 534u, 114u, 568u),
          "dispatches 1.50x geometry before stop");

    request = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_SET) &&
              last_gate_set == 0u,
          "unload clears the feature gate");
    uint32_t set_count = gate_set_calls;
    request = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_PERSIST) &&
              card_io_calls == 1u,
          "persists disable only after ready GET and gate clear");
    request = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_value == pack_dispatch(54u, 630u, 0u, 682u),
          "unload dispatches stock geometry before removing menu");
    request = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_SHOW) &&
              last_menu_visible == 0u,
          "unload hides the registered row");
    request = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_UNREGISTER),
          "unload unregisters the registered row");
    uint32_t sequence = exchange.request.sequence;
    for (uint32_t i = 0u; i < 3u; ++i) {
        api.event = FX_EVENT_STOP;
        check(fenestra_module_entry(&api.base) == FX_OK,
              "quiescent unload entry returns zero");
    }
    check(exchange.request.sequence == sequence &&
              gate_set_calls == set_count,
          "unload quiesces without repeated service calls");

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
    check(menu_dispatch_calls == 0u && last_menu_visible == UINT32_MAX,
          "missing dispatch row never advertises or applies policy");

    reset_module();
    gate_state = 1u;
    int saw_default = 0;
    for (uint32_t i = 0u; i < 16u; ++i) {
        request = next_request(FX_EVENT_TICK, 0u);
        if (is_call(&request, MENU_TOKEN, FX_Z63_MENU_DISPATCH)) {
            saw_default = 1;
            check(last_dispatch_event == FX_INPUT_CHANGE &&
                      last_dispatch_value == pack_dispatch(112u, 572u, 68u, 614u),
                  "enabled setup applies plugin default 1.25x geometry");
            break;
        }
    }
    check(saw_default, "enabled plugin reaches a real menu dispatch");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
          "dispatches settle back into gate polling");
    queued_ui_value = (int32_t)FX_Z63_DESQ_200;
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_value == pack_dispatch(198u, 486u, 170u, 510u),
          "UI CHOICE change drives the hook-applied 2.00x dispatch");
    check(checks > 0u && failures == 0u, "all contract checks passed");
    printf("SUMMARY %u/%u passed\n", checks - failures, checks);
    return failures == 0u ? 0 : 1;
}
