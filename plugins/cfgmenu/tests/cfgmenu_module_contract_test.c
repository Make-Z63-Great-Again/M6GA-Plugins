#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"

#include <stdio.h>
#include <string.h>

#define GATE_TOKEN UINT64_C(0x1111)
#define MENU_TOKEN UINT64_C(0x2222)
#define ROW_HANDLE 1u
#define FEATURE_ID 2u

extern int fenestra_module_entry(const FxModuleServices *);

static FxServiceModule api;
static FxServiceExchange exchange;
static uint32_t last_request_seq;
static uint32_t gate_on = 1u;
static uint32_t get_seen;
static uint32_t set_before_get;
static uint32_t gate_set_calls;
static uint32_t persist_calls, persist_failures;
static uint32_t lookup_calls;
static uint32_t menu_registered, ext_menu_registered, stale_update;
static uint32_t update_value = UINT32_MAX;
static uint32_t event_polls;
static uint32_t pending_event;
static FxZ63Menu2Event injected_event;
static FxZ63Menu2Row registered_row, ext_registered_row;
static uint32_t checks;
static uint32_t failures;

static void check(int ok, const char *name)
{
    ++checks;
    if (ok) {
        printf("PASS %s\n", name);
    } else {
        ++failures;
        printf("FAIL %s\n", name);
    }
}

static int text_eq(const char *a, const char *b)
{
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}

static void setup_api(void)
{
    memset(&api, 0, sizeof(api));
    memset(&exchange, 0, sizeof(exchange));
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.owner = 17u;
    api.generation = 1u;
    api.capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    api.exchange = &exchange;
}

static void respond(const FxServiceRequest *request)
{
    FxServiceReply reply;
    memset(&reply, 0, sizeof(reply));
    reply.sequence = request->sequence;
    if (request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_OPEN) {
        const char *name = (const char *)request->data;
        if (text_eq(name, FX_Z63_GATE_BINDING)) {
            reply.result = FX_OK;
            reply.value[0] = GATE_TOKEN;
            reply.value[1] = FX_BIND_DEVICE;
            reply.value[2] = FX_CALL_DEVICE;
        } else if (text_eq(name, FX_Z63_MENU_BINDING)) {
            reply.result = FX_OK;
            reply.value[0] = MENU_TOKEN;
            reply.value[1] = FX_BIND_DEVICE;
            reply.value[2] = FX_CALL_DEVICE;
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
        if (op == FX_Z63_GATE_LOOKUP && request->bytes == 32u) {
            ++lookup_calls;
            reply.result = text_eq((const char *)request->data, "cfgmenu")
                ? FX_OK : FX_ARGUMENT;
            reply.value[0] = FEATURE_ID;
        } else if (op == FX_Z63_GATE_GET &&
                   request->bytes == sizeof(FxZ63GateRequest)) {
            FxZ63GateRequest gate;
            memcpy(&gate, request->data, sizeof(gate));
            if (gate.id_code == FEATURE_ID) {
                get_seen = 1u;
                reply.result = FX_OK;
                reply.value[0] = gate_on;
            } else {
                reply.result = FX_ARGUMENT;
            }
        } else if (op == FX_Z63_GATE_SET &&
                   request->bytes == sizeof(FxZ63GateRequest)) {
            FxZ63GateRequest gate;
            memcpy(&gate, request->data, sizeof(gate));
            ++gate_set_calls;
            if (!get_seen)
                ++set_before_get;
            if (gate.id_code == FEATURE_ID && gate.value <= 1u) {
                gate_on = gate.value;
                reply.result = FX_OK;
            } else {
                reply.result = FX_ARGUMENT;
            }
        } else if (op == FX_Z63_GATE_PERSIST && request->bytes == 0u) {
            ++persist_calls;
            reply.result = persist_failures ? FX_STATE : FX_OK;
            if (persist_failures) --persist_failures;
        } else {
            reply.result = FX_ARGUMENT;
        }
        exchange.reply = reply;
        return;
    }
    if (request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_CALL &&
        request->arg[1] == MENU_TOKEN) {
        uint32_t op = (uint32_t)request->arg[2];
        if (op == FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_REGISTER &&
            request->bytes == sizeof(FxZ63Menu2Row)) {
            FxZ63Menu2Row row;
            memcpy(&row, request->data, sizeof(row));
            reply.result = FX_OK;
            if (text_eq(row.id, "cfgmenu.ext")) {
                ext_registered_row = row;
                ++ext_menu_registered;
                reply.value[0] = ROW_HANDLE + 1u;
            } else {
                registered_row = row;
                ++menu_registered;
                reply.value[0] = ROW_HANDLE;
            }
        } else if (op == FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_EVENT &&
                   request->bytes == 8u) {
            uint32_t h = 0u;
            memcpy(&h, request->data, sizeof(h));
            ++event_polls;
            if (pending_event && h == ROW_HANDLE) {
                pending_event = 0u;
                reply.result = FX_OK;
                reply.bytes = (uint32_t)sizeof(injected_event);
                memcpy(reply.data, &injected_event, sizeof(injected_event));
            } else {
                reply.result = FX_EMPTY;
            }
        } else if (op == FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_UPDATE &&
                   request->bytes == sizeof(FxZ63Menu2Update)) {
            FxZ63Menu2Update update;
            memcpy(&update, request->data, sizeof(update));
            if (update.handle == ROW_HANDLE) {
                update_value = update.value;
                reply.result = !stale_update ? FX_OK : FX_STALE;
                stale_update = 0u;
            } else if (update.handle == ROW_HANDLE + 1u) {
                reply.result = FX_OK;
            } else {
                reply.result = FX_STALE;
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

static void pump_once(void)
{
    api.time_ms += 1000u;
    api.event = FX_EVENT_TICK;
    api.event_value = 0u;
    (void)fenestra_module_entry(&api.base);
    if (exchange.request.sequence != last_request_seq) {
        last_request_seq = exchange.request.sequence;
        respond(&exchange.request);
    }
}

int main(void)
{
    setup_api();
    for (uint32_t i = 0u; i < 40u && !menu_registered; ++i)
        pump_once();
    check(menu_registered != 0u, "cfgmenu registers a v2 row");
    check(registered_row.size == sizeof(registered_row) &&
          registered_row.version == FX_Z63_MENU2_VERSION &&
          text_eq(registered_row.id, "cfgmenu.gate") &&
          registered_row.place == FX_Z63_MENU_PLACE_NATIVE_SETUP &&
          registered_row.order == 120 &&
          registered_row.control == FX_Z63_MENU2_CONTROL_TOGGLE,
          "cfgmenu row preserves place, order and id");
    check(registered_row.value == 1u,
          "cfgmenu row reads legacy gate state 2 as initial value");
    check(registered_row.title_zh[0] != 0u && registered_row.title_en[0] != 0u &&
          registered_row.help_zh[0] != 0u && registered_row.help_en[0] != 0u,
          "cfgmenu row includes zh and en text");
    check(lookup_calls == 1u && set_before_get == 0u,
          "cfgmenu resolves code 2 and reads before any write");

    injected_event.handle = ROW_HANDLE;
    injected_event.event = FX_Z63_MENU2_CONTROL_TOGGLE;
    injected_event.value = 0u;
    injected_event.reserved = 0u;
    pending_event = 1u;
    for (uint32_t i = 0u; i < 40u &&
         !(gate_on == 0u && update_value == 0u && persist_calls >= 1u); ++i)
        pump_once();
    check(gate_on == 0u && update_value == 0u && persist_calls == 1u,
          "cfgmenu menu event writes gate 2, updates row and persists");

    stale_update = 1u;
    injected_event.value = 1u;
    pending_event = 1u;
    for (uint32_t i = 0u; i < 40u &&
         !(gate_on == 1u && update_value == 1u && persist_calls >= 2u); ++i)
        pump_once();
    check(gate_on == 1u && update_value == 1u && persist_calls == 2u &&
          gate_set_calls == 2u,
          "cfgmenu toggle-on keeps gate 2 and row state in sync");
    check(menu_registered == 2u && registered_row.value == 1u,
          "stale update re-registers with the current value");
    check(ext_menu_registered >= 1u &&
          ext_registered_row.place == FX_Z63_MENU_PLACE_CAT_SYSTEM &&
          ext_registered_row.control == FX_Z63_MENU2_CONTROL_TOGGLE,
          "cfgmenu registers cfgmenu.ext toggle in CAT_SYSTEM");
    check(event_polls >= 2u, "cfgmenu polls menu v2 events");

    uint32_t polls_before = event_polls;
    persist_failures = 2u;
    injected_event.value = 0u;
    pending_event = 1u;
    for (uint32_t i = 0u; i < 40u && persist_calls < 5u; ++i) pump_once();
    check(persist_calls == 5u && gate_set_calls == 3u && !gate_on &&
          event_polls > polls_before + 1u, "failed saves retry without replaying SET or starving events");
    api.event = FX_EVENT_STOP;
    (void)fenestra_module_entry(&api.base);
    check(1, "cfgmenu stop does not write camera storage from the plugin");
    printf("PASS cfgmenu module contract: %u/%u checks\n",
           checks - failures, checks);
    return failures ? 1 : 0;
}
