#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "photo_tools_policy.h"
#include "photo_tools_protocol.h"

#include <stdio.h>
#include <string.h>

#define TOOLS_TOKEN UINT64_C(0x1111)
#define MENU_TOKEN UINT64_C(0x2222)
#define GATE_TOKEN UINT64_C(0x3333)
#define ROW_TOKEN UINT32_C(0x4444)

extern int fenestra_module_entry(const FxModuleServices *);

static FxServiceModule api;
static FxServiceExchange exchange;
static FxZ63PhotoToolsStatus status_now;
static uint32_t generation = 1u;
static uint32_t gate_state;
static uint32_t current_time = 1000u;
static uint32_t failures;
static uint32_t checks;

static uint32_t tools_open_calls;
static uint32_t menu_open_calls;
static uint32_t gate_open_calls;
static uint32_t bad_open_version;
static uint32_t status_calls;
static uint32_t sdr_calls;
static uint32_t area_calls;
static uint32_t raw_calls;
static uint32_t restore_calls;
static uint32_t last_sdr_mode;
static uint32_t last_area;
static uint32_t gate_get_calls;
static uint32_t gate_set_calls;
static uint32_t last_gate_get_id;
static uint32_t last_gate_set_id;
static uint32_t last_gate_set_value;
static uint32_t persist_calls;
static uint32_t card_io_calls;
static uint32_t register_calls;
static uint32_t last_register_id;
static uint32_t show_calls;
static uint32_t last_menu_visible;
static uint32_t dispatch_calls;
static uint32_t last_dispatch_event;
static uint32_t last_dispatch_value;
static uint32_t unregister_calls;
static uint32_t close_calls;
static uint64_t last_close_token;
static uint32_t close_tools_calls;
static uint32_t close_menu_calls;
static uint32_t close_gate_calls;

static FxResult tools_status_result;
static FxResult sdr_result;
static FxResult area_result;
static FxResult raw_result;
static FxResult restore_result;
static FxResult gate_get_result;
static FxResult gate_set_result;
static FxResult persist_result;
static FxResult register_result;
static FxResult show_result;
static FxResult dispatch_result;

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

static void reset_module(void)
{
    memset(&api, 0, sizeof(api));
    memset(&exchange, 0, sizeof(exchange));
    memset(&status_now, 0, sizeof(status_now));
    ++generation;
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.owner = 17u;
    api.generation = generation;
    api.capabilities = FX_SDK_CAPS;
    api.exchange = &exchange;
    api.time_ms = current_time;
    status_now.menu_allowed = 1u;
    status_now.ordinary_mode = 1u;
    gate_state = 0u;
    tools_open_calls = 0u;
    menu_open_calls = 0u;
    gate_open_calls = 0u;
    bad_open_version = 0u;
    status_calls = 0u;
    sdr_calls = 0u;
    area_calls = 0u;
    raw_calls = 0u;
    restore_calls = 0u;
    last_sdr_mode = UINT32_MAX;
    last_area = UINT32_MAX;
    gate_get_calls = 0u;
    gate_set_calls = 0u;
    last_gate_get_id = 0u;
    last_gate_set_id = 0u;
    last_gate_set_value = UINT32_MAX;
    persist_calls = 0u;
    card_io_calls = 0u;
    register_calls = 0u;
    last_register_id = 0u;
    show_calls = 0u;
    last_menu_visible = UINT32_MAX;
    dispatch_calls = 0u;
    last_dispatch_event = 0u;
    last_dispatch_value = UINT32_MAX;
    unregister_calls = 0u;
    close_calls = 0u;
    last_close_token = 0u;
    close_tools_calls = 0u;
    close_menu_calls = 0u;
    close_gate_calls = 0u;
    tools_status_result = FX_OK;
    sdr_result = FX_OK;
    area_result = FX_OK;
    raw_result = FX_OK;
    restore_result = FX_OK;
    gate_get_result = FX_OK;
    gate_set_result = FX_OK;
    persist_result = FX_OK;
    register_result = FX_OK;
    show_result = FX_OK;
    dispatch_result = FX_OK;
}

static void refresh_route_ready(void)
{
    status_now.sdr_route_ready =
        status_now.menu_allowed && status_now.sdr_heif &&
                status_now.ordinary_mode && !status_now.raw_uncropped &&
                pt_stock_area_valid(status_now.image_area) &&
                !status_now.routeb_active
            ? 1u
            : 0u;
}

static FxResult open_reply(const char *name)
{
    if (text_eq(name, FX_Z63_PHOTO_TOOLS_BINDING)) {
        ++tools_open_calls;
        return FX_OK;
    }
    if (text_eq(name, FX_Z63_MENU_BINDING)) {
        ++menu_open_calls;
        return FX_OK;
    }
    if (text_eq(name, FX_Z63_GATE_BINDING)) {
        ++gate_open_calls;
        return FX_OK;
    }
    return FX_CAPABILITY;
}

static void respond_tools(const FxServiceRequest *request,
                          FxServiceReply *reply)
{
    uint32_t op = (uint32_t)request->arg[2];
    FxZ63PhotoToolsRequest item;
    if (op == FX_Z63_PHOTO_TOOLS_STATUS) {
        ++status_calls;
        reply->result = tools_status_result;
        if (reply->result == FX_OK) {
            memcpy(reply->data, &status_now, sizeof(status_now));
            reply->bytes = (uint32_t)sizeof(status_now);
        }
        return;
    }
    if (op == FX_Z63_PHOTO_TOOLS_SELECT_SDR) {
        memcpy(&item, request->data, sizeof(item));
        ++sdr_calls;
        last_sdr_mode = item.value;
        reply->result = sdr_result;
        if (reply->result == FX_OK) {
            status_now.sdr_heif = item.value;
            refresh_route_ready();
        }
        return;
    }
    if (op == FX_Z63_PHOTO_TOOLS_SELECT_AREA) {
        memcpy(&item, request->data, sizeof(item));
        ++area_calls;
        last_area = item.value;
        reply->result = area_result;
        if (reply->result == FX_OK) {
            status_now.image_area = item.value;
            status_now.routeb_active = 0u;
            refresh_route_ready();
        }
        return;
    }
    if (op == FX_Z63_PHOTO_TOOLS_TOGGLE_RAW) {
        ++raw_calls;
        reply->result = raw_result;
        if (reply->result == FX_OK) {
            status_now.raw_uncropped ^= 1u;
            refresh_route_ready();
        }
        return;
    }
    if (op == FX_Z63_PHOTO_TOOLS_RESTORE) {
        ++restore_calls;
        reply->result = restore_result;
        if (reply->result == FX_OK) {
            status_now.sdr_heif = 0u;
            status_now.raw_uncropped = 0u;
            status_now.image_area = FX_Z63_PHOTO_TOOLS_AREA_FX;
            status_now.routeb_active = 0u;
            refresh_route_ready();
        }
        return;
    }
    reply->result = FX_ARGUMENT;
}

static void respond_gate(const FxServiceRequest *request,
                         FxServiceReply *reply)
{
    uint32_t op = (uint32_t)request->arg[2];
    FxZ63GateRequest item;
    if (op == FX_Z63_GATE_GET) {
        memcpy(&item, request->data, sizeof(item));
        ++gate_get_calls;
        last_gate_get_id = item.id_code;
        reply->result = gate_get_result;
        if (reply->result == FX_OK)
            reply->value[0] = gate_state;
        return;
    }
    if (op == FX_Z63_GATE_SET) {
        memcpy(&item, request->data, sizeof(item));
        ++gate_set_calls;
        last_gate_set_id = item.id_code;
        last_gate_set_value = item.value;
        reply->result = gate_set_result;
        if (reply->result == FX_OK)
            gate_state = item.value;
        return;
    }
    if (op == FX_Z63_GATE_PERSIST) {
        ++persist_calls;
        reply->result = persist_result;
        if (reply->result == FX_OK)
            ++card_io_calls;
        return;
    }
    reply->result = FX_ARGUMENT;
}

static void respond_menu(const FxServiceRequest *request,
                         FxServiceReply *reply)
{
    uint32_t op = (uint32_t)request->arg[2];
    if (op == FX_Z63_MENU_REGISTER) {
        FxZ63MenuRegister item;
        memcpy(&item, request->data, sizeof(item));
        ++register_calls;
        last_register_id = item.id_code;
        reply->result = register_result;
        if (reply->result == FX_OK &&
            item.id_code == PT_CATALOG_FEATURE_ID && !item.reserved)
            reply->value[0] = ROW_TOKEN;
        return;
    }
    if (op == FX_Z63_MENU_SHOW) {
        FxZ63MenuShow item;
        memcpy(&item, request->data, sizeof(item));
        ++show_calls;
        last_menu_visible = item.visible;
        reply->result = show_result;
        if (reply->result == FX_OK && item.handle != ROW_TOKEN)
            reply->result = FX_STALE;
        return;
    }
    if (op == FX_Z63_MENU_UNREGISTER) {
        FxZ63MenuHandle item;
        memcpy(&item, request->data, sizeof(item));
        ++unregister_calls;
        reply->result = item.handle == ROW_TOKEN ? FX_OK : FX_STALE;
        return;
    }
    if (op == FX_Z63_MENU_DISPATCH) {
        FxZ63MenuDispatch item;
        memcpy(&item, request->data, sizeof(item));
        ++dispatch_calls;
        last_dispatch_event = item.event;
        last_dispatch_value = item.value;
        reply->result = dispatch_result;
        if (reply->result == FX_OK && item.handle != ROW_TOKEN)
            reply->result = FX_STALE;
        return;
    }
    reply->result = FX_ARGUMENT;
}

static void respond(const FxServiceRequest *request)
{
    FxServiceReply reply;
    memset(&reply, 0, sizeof(reply));
    reply.sequence = request->sequence;
    if (request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_OPEN) {
        if (request->arg[1] != 1u || request->arg[2] != 0u ||
            request->arg[3] != 0u || request->bytes != 64u)
            ++bad_open_version;
        reply.result = open_reply((const char *)request->data);
        if (reply.result == FX_OK) {
            if (text_eq((const char *)request->data,
                        FX_Z63_PHOTO_TOOLS_BINDING))
                reply.value[0] = TOOLS_TOKEN;
            else if (text_eq((const char *)request->data,
                             FX_Z63_MENU_BINDING))
                reply.value[0] = MENU_TOKEN;
            else if (text_eq((const char *)request->data,
                             FX_Z63_GATE_BINDING))
                reply.value[0] = GATE_TOKEN;
        }
    } else if (request->operation == FX_S_PLATFORM &&
               request->arg[0] == FX_BIND_CLOSE) {
        ++close_calls;
        last_close_token = request->arg[1];
        if (last_close_token == TOOLS_TOKEN)
            ++close_tools_calls;
        else if (last_close_token == MENU_TOKEN)
            ++close_menu_calls;
        else if (last_close_token == GATE_TOKEN)
            ++close_gate_calls;
        reply.result = FX_OK;
    } else if (request->operation == FX_S_PLATFORM &&
               request->arg[0] == FX_BIND_CALL) {
        if (request->arg[1] == TOOLS_TOKEN) {
            respond_tools(request, &reply);
        } else if (request->arg[1] == GATE_TOKEN) {
            respond_gate(request, &reply);
        } else if (request->arg[1] == MENU_TOKEN) {
            respond_menu(request, &reply);
        } else {
            reply.result = FX_STALE;
        }
    } else {
        reply.result = FX_ARGUMENT;
    }
    exchange.reply = reply;
}

static FxServiceRequest next_request_ex(uint32_t event, uint32_t event_value)
{
    for (uint32_t attempt = 0u; attempt < 160u; ++attempt) {
        uint32_t previous = exchange.request.sequence;
        api.event = attempt == 0u ? event : 0u;
        api.event_value = attempt == 0u ? event_value : 0u;
        api.time_ms = current_time;
        if (fenestra_module_entry(&api.base) != FX_OK) {
            check(0, "module entry returns zero");
            FxServiceRequest empty;
            memset(&empty, 0, sizeof(empty));
            return empty;
        }
        if (exchange.request.sequence != previous) {
            FxServiceRequest submitted = exchange.request;
            respond(&submitted);
            return submitted;
        }
        if (attempt >= 3u)
            current_time += 1000u;
    }
    check(0, "module submits bounded request");
    FxServiceRequest empty;
    memset(&empty, 0, sizeof(empty));
    return empty;
}

static FxServiceRequest next_request(void)
{
    return next_request_ex(FX_EVENT_TICK, 0u);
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
           request->arg[1] == binding && request->arg[2] == op;
}

static int is_close(const FxServiceRequest *request, uint64_t binding)
{
    return request->operation == FX_S_PLATFORM &&
           request->arg[0] == FX_BIND_CLOSE &&
           request->arg[1] == binding && request->arg[2] == 0u &&
           request->arg[3] == 0u && request->bytes == 0u;
}

static FxServiceRequest advance_until(FxServiceRequest request,
                                      uint64_t binding, uint32_t op)
{
    for (uint32_t i = 0u; i < 8u && !is_call(&request, binding, op); ++i)
        request = next_request();
    return request;
}

static void bring_to_ready(uint32_t gate_on)
{
    FxServiceRequest request;
    gate_state = gate_on;
    request = next_request();
    check(is_open(&request, FX_Z63_PHOTO_TOOLS_BINDING),
          "startup opens z63.photo.tools v1 first");
    request = next_request();
    check(is_open(&request, FX_Z63_MENU_BINDING),
          "startup opens z63.menu v1");
    request = next_request();
    check(is_open(&request, FX_Z63_GATE_BINDING),
          "startup opens z63.gate v1");
    request = next_request();
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET) &&
              last_gate_get_id == PT_CATALOG_FEATURE_ID,
          "gate GET establishes APP_READY before policy work");
    request = next_request();
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_REGISTER) &&
              last_register_id == PT_CATALOG_FEATURE_ID,
          "registers catalog feature 21 through z63.menu");
    request = next_request();
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_SHOW) &&
              last_menu_visible == 1u,
          "shows registered photo tools row");
}

static void test_capability_and_default_off(void)
{
    FxServiceRequest request;
    reset_module();
    api.capabilities = FX_SDK_QUERY | FX_SDK_BINDING;
    api.event = FX_EVENT_TICK;
    check(fenestra_module_entry(&api.base) == FX_CAPABILITY &&
              exchange.request.sequence == 0u,
          "missing menu capability is refused before any request");

    reset_module();
    bring_to_ready(0u);
    for (uint32_t i = 0u; i < 3u; ++i) {
        request = next_request();
        check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
              "default off polls only the gate");
    }
    check(bad_open_version == 0u, "all opens use copied v1 names");
    check(status_calls == 0u && sdr_calls == 0u && area_calls == 0u &&
              raw_calls == 0u && restore_calls == 0u &&
              gate_set_calls == 0u && persist_calls == 0u &&
              card_io_calls == 0u && dispatch_calls == 0u,
          "default off performs no policy or card write");
}

static void test_enabled_sdr_area_and_menu(void)
{
    FxServiceRequest request;
    reset_module();
    bring_to_ready(1u);
    request = next_request();
    check(is_call(&request, TOOLS_TOKEN, FX_Z63_PHOTO_TOOLS_STATUS),
          "enabled session reads policy status after menu setup");
    request = next_request_ex(FX_EVENT_ACTION, PT_ACTION_SDR_HEIF);
    check(is_call(&request, TOOLS_TOKEN,
                  FX_Z63_PHOTO_TOOLS_SELECT_SDR) &&
              last_sdr_mode == FX_Z63_PHOTO_TOOLS_SDR_HEIF,
          "HEIF action reaches z63.photo.tools SELECT_SDR");
    request = next_request();
    check(is_call(&request, TOOLS_TOKEN, FX_Z63_PHOTO_TOOLS_STATUS),
          "successful selection refreshes status");
    request = next_request();
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_event == FX_INPUT_CHANGE &&
              last_dispatch_value ==
                  pt_protocol_menu_value(FX_Z63_PHOTO_TOOLS_AREA_FX, 1, 0, 0),
          "policy status is projected through z63.menu DISPATCH");

    request = next_request_ex(FX_EVENT_ACTION, PT_ACTION_AREA_DX);
    request = advance_until(request, TOOLS_TOKEN,
                            FX_Z63_PHOTO_TOOLS_SELECT_AREA);
    check(is_call(&request, TOOLS_TOKEN,
                  FX_Z63_PHOTO_TOOLS_SELECT_AREA) &&
              last_area == FX_Z63_PHOTO_TOOLS_AREA_DX,
          "DX action reaches SELECT_AREA");
    request = next_request();
    check(is_call(&request, TOOLS_TOKEN, FX_Z63_PHOTO_TOOLS_STATUS),
          "area selection refreshes status");

    request = next_request_ex(FX_EVENT_ACTION, PT_ACTION_RAW_TOGGLE);
    request = advance_until(request, TOOLS_TOKEN,
                            FX_Z63_PHOTO_TOOLS_TOGGLE_RAW);
    check(is_call(&request, TOOLS_TOKEN,
                  FX_Z63_PHOTO_TOOLS_TOGGLE_RAW),
          "ordinary photo RAW action reaches TOGGLE_RAW");
    request = next_request();
    check(is_call(&request, TOOLS_TOKEN, FX_Z63_PHOTO_TOOLS_STATUS),
          "RAW toggle refreshes status");
    request = next_request();
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_value ==
                  pt_protocol_menu_value(FX_Z63_PHOTO_TOOLS_AREA_DX, 1, 1, 0),
          "menu summary follows area, SDR and RAW policy changes");
}

static void test_policy_and_service_fail_closed(void)
{
    FxServiceRequest request;
    reset_module();
    status_now.ordinary_mode = 0u;
    bring_to_ready(1u);
    request = next_request();
    check(is_call(&request, TOOLS_TOKEN, FX_Z63_PHOTO_TOOLS_STATUS),
          "non-ordinary status is readable");
    request = next_request_ex(FX_EVENT_ACTION, PT_ACTION_SDR_HEIF);
    check(sdr_calls == 0u &&
              !is_call(&request, TOOLS_TOKEN,
                       FX_Z63_PHOTO_TOOLS_SELECT_SDR),
          "policy refuses HEIF outside ordinary photo mode");

    reset_module();
    status_now.routeb_active = 1u;
    bring_to_ready(1u);
    (void)next_request();
    (void)next_request_ex(FX_EVENT_ACTION, PT_ACTION_RAW_TOGGLE);
    check(raw_calls == 0u,
          "policy refuses RAW uncropped while Route B is active");

    reset_module();
    bring_to_ready(1u);
    (void)next_request();
    (void)next_request_ex(FX_EVENT_ACTION, PT_ACTION_WIDE_239);
    check(area_calls == 0u && last_area == UINT32_MAX,
          "wide crop action never writes a retired stock area");

    reset_module();
    area_result = FX_CAPABILITY;
    bring_to_ready(1u);
    (void)next_request();
    request = next_request_ex(FX_EVENT_ACTION, PT_ACTION_AREA_16_9);
    check(is_call(&request, TOOLS_TOKEN,
                  FX_Z63_PHOTO_TOOLS_SELECT_AREA) &&
              last_area == FX_Z63_PHOTO_TOOLS_AREA_16_9,
          "supported area action is attempted even when service refuses");
    for (uint32_t i = 0u; i < 4u; ++i)
        (void)next_request();
    check(restore_calls == 0u,
          "service refusal keeps stock without an unsolicited restore");

    reset_module();
    tools_status_result = FX_CAPABILITY;
    bring_to_ready(1u);
    request = next_request();
    check(is_call(&request, TOOLS_TOKEN, FX_Z63_PHOTO_TOOLS_STATUS),
          "status capability is observed without a fault");
    request = next_request();
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
          "status capability returns to the gate poll");
}

static void test_gate_disable_restores_stock(void)
{
    FxServiceRequest request;
    reset_module();
    bring_to_ready(1u);
    (void)next_request();
    request = next_request_ex(FX_EVENT_ACTION, PT_ACTION_AREA_DX);
    request = advance_until(request, TOOLS_TOKEN,
                            FX_Z63_PHOTO_TOOLS_SELECT_AREA);
    check(is_call(&request, TOOLS_TOKEN,
                  FX_Z63_PHOTO_TOOLS_SELECT_AREA),
          "selection applied before gate disable");
    (void)next_request();
    gate_state = 0u;
    request = next_request();
    for (uint32_t i = 0u; i < 8u &&
             !is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET); ++i)
        request = next_request();
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
          "enabled session polls gate for external disable");
    request = next_request();
    check(is_call(&request, TOOLS_TOKEN, FX_Z63_PHOTO_TOOLS_RESTORE),
          "gate disable restores Port state through RESTORE");
    check(gate_set_calls == 0u && persist_calls == 0u &&
              card_io_calls == 0u,
          "external disable does not rewrite gate or card");
}

static void test_menu_and_status_fail_closed(void)
{
    FxServiceRequest request;
    reset_module();
    register_result = FX_STATE;
    gate_state = 1u;
    (void)next_request();
    (void)next_request();
    (void)next_request();
    (void)next_request();
    (void)next_request();
    request = next_request();
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_SET) &&
              last_gate_set_value == 0u,
          "duplicate menu registration fails closed by clearing gate");
    check(sdr_calls == 0u && area_calls == 0u && raw_calls == 0u &&
              status_calls == 0u,
          "menu refusal performs no policy call");

    reset_module();
    status_now.reserved = 1u;
    bring_to_ready(1u);
    (void)next_request();
    request = next_request();
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_SET) &&
              last_gate_set_value == 0u,
          "malformed status fails closed by clearing gate");
}

static void test_stop_before_ready_and_full_unload(void)
{
    FxServiceRequest request;
    reset_module();
    (void)next_request();
    (void)next_request();
    (void)next_request();
    request = next_request_ex(FX_EVENT_STOP, 0u);
    check(is_close(&request, TOOLS_TOKEN),
          "pre-ready stop closes tools binding without APP_READY wait");
    check(gate_set_calls == 0u && persist_calls == 0u &&
              card_io_calls == 0u && restore_calls == 0u,
          "pre-ready stop performs no gate persist, restore, or card I/O");
    request = next_request();
    check(is_close(&request, MENU_TOKEN),
          "pre-ready stop closes menu binding");
    request = next_request();
    check(is_close(&request, GATE_TOKEN),
          "pre-ready stop closes gate binding");
    api.time_ms = current_time;
    api.event = FX_EVENT_STOP;
    check(fenestra_module_entry(&api.base) == FX_OK,
          "pre-ready stop settles after the final close");

    reset_module();
    bring_to_ready(1u);
    (void)next_request();
    request = next_request_ex(FX_EVENT_ACTION, PT_ACTION_AREA_DX);
    request = advance_until(request, TOOLS_TOKEN,
                            FX_Z63_PHOTO_TOOLS_SELECT_AREA);
    check(is_call(&request, TOOLS_TOKEN,
                  FX_Z63_PHOTO_TOOLS_SELECT_AREA),
          "unload fixture applies an area before stop");
    (void)next_request();
    request = next_request_ex(FX_EVENT_STOP, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_SET) &&
              last_gate_set_id == PT_CATALOG_FEATURE_ID &&
              last_gate_set_value == 0u,
          "unload clears the enabled feature gate");
    request = next_request();
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_PERSIST) &&
              card_io_calls == 1u,
          "unload persists disable only after proven APP_READY");
    request = next_request();
    check(is_call(&request, TOOLS_TOKEN, FX_Z63_PHOTO_TOOLS_RESTORE),
          "unload restores photo tools before menu removal");
    request = next_request();
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_SHOW) &&
              last_menu_visible == 0u,
          "unload hides the menu row");
    request = next_request();
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_UNREGISTER),
          "unload unregisters the menu row");
    request = next_request();
    check(is_close(&request, TOOLS_TOKEN),
          "unload closes tools binding after restore");
    request = next_request();
    check(is_close(&request, MENU_TOKEN),
          "unload closes menu binding after unregister");
    request = next_request();
    check(is_close(&request, GATE_TOKEN),
          "unload closes gate binding last");
    uint32_t sequence = exchange.request.sequence;
    api.time_ms = current_time;
    api.event = FX_EVENT_STOP;
    check(fenestra_module_entry(&api.base) == FX_OK,
          "unload drains close reply and settles");
    for (uint32_t i = 0u; i < 4u; ++i) {
        api.event = FX_EVENT_STOP;
        check(fenestra_module_entry(&api.base) == FX_OK,
              "quiescent unload returns zero");
    }
    check(exchange.request.sequence == sequence,
          "unload quiesces without further requests");
    check(close_calls == 3u,
          "unload issues exactly three binding closes");
    check(close_tools_calls == 1u && close_menu_calls == 1u &&
              close_gate_calls == 1u,
          "unload closes each binding lease once");
}

int main(void)
{
    test_capability_and_default_off();
    test_enabled_sdr_area_and_menu();
    test_policy_and_service_fail_closed();
    test_gate_disable_restores_stock();
    test_menu_and_status_fail_closed();
    test_stop_before_ready_and_full_unload();
    check(bad_open_version == 0u, "all contract opens stayed versioned");
    printf("SUMMARY %u/%u passed\n", checks - failures, checks);
    return failures == 0u ? 0 : 1;
}
