#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define FEATURE_ID 28u
#define MENU_TOKEN UINT64_C(0x2222)
#define DATA_TOKEN UINT64_C(0x3333)
#define ROW_TOKEN UINT32_C(0x4444)

extern int fenestra_module_entry(const FxModuleServices *);

static FxServiceModule api;
static FxServiceExchange exchange;
static uint32_t generation = 1u;
static FxZ63BlacklevelStatus status = {1u, 0u, 1u, 0u};
static FxUiEvent pending_event;
static uint32_t event_ready;
static uint32_t set_calls, clear_calls, stills_calls, page_puts, switch_puts;
static uint32_t menu_register_calls, menu_show_calls, menu_unregister_calls;
static uint32_t data_opens, data_closes, menu_opens, menu_closes;
static FxZ63BlacklevelSet last_set;
static FxZ63BlacklevelChoice last_choice;
static uint32_t checks, failures;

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

static uint32_t text_eq(const char *left, const char *right)
{
    while (*left && *left == *right) {
        ++left;
        ++right;
    }
    return *left == *right;
}

static void reset_all(void)
{
    memset(&api, 0, sizeof(api));
    memset(&exchange, 0, sizeof(exchange));
    memset(&pending_event, 0, sizeof(pending_event));
    memset(&last_set, 0, sizeof(last_set));
    memset(&last_choice, 0, sizeof(last_choice));
    ++generation;
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.owner = 41u;
    api.generation = generation;
    api.capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    api.exchange = &exchange;
    api.time_ms = 100u;
    status.revision = 1u;
    status.active = 0u;
    status.writable = 1u;
    status.stills_opt_in = 0u;
    event_ready = 0u;
    set_calls = clear_calls = stills_calls = page_puts = switch_puts = 0u;
    menu_register_calls = menu_show_calls = menu_unregister_calls = 0u;
    data_opens = data_closes = menu_opens = menu_closes = 0u;
}

static int is_open(const FxServiceRequest *request, const char *name)
{
    return request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_OPEN &&
        text_eq((const char *)request->data, name);
}

static void respond(const FxServiceRequest *request)
{
    FxServiceReply reply;
    memset(&reply, 0, sizeof(reply));
    reply.sequence = request->sequence;
    if (request->operation == FX_S_PLATFORM && request->arg[0] == FX_BIND_OPEN) {
        if (text_eq((const char *)request->data, FX_Z63_MENU_BINDING) &&
            request->arg[1] == FX_Z63_MENU_VERSION) {
            ++menu_opens;
            reply.result = FX_OK;
            reply.value[0] = MENU_TOKEN;
        } else if (text_eq((const char *)request->data, FX_Z63_BLACKLEVEL_BINDING) &&
                   request->arg[1] == FX_Z63_BLACKLEVEL_VERSION) {
            ++data_opens;
            reply.result = FX_OK;
            reply.value[0] = DATA_TOKEN;
        } else {
            reply.result = FX_CAPABILITY;
        }
    } else if (request->operation == FX_S_PLATFORM &&
               request->arg[0] == FX_BIND_CLOSE) {
        if (request->arg[1] == DATA_TOKEN) {
            ++data_closes;
            reply.result = FX_OK;
        } else if (request->arg[1] == MENU_TOKEN) {
            ++menu_closes;
            reply.result = FX_OK;
        } else {
            reply.result = FX_STALE;
        }
    } else if (request->operation == FX_S_PLATFORM &&
               request->arg[0] == FX_BIND_CALL &&
               request->arg[1] == MENU_TOKEN) {
        if (request->arg[2] == FX_Z63_MENU_REGISTER && request->bytes == sizeof(FxZ63MenuRegister)) {
            FxZ63MenuRegister reg;
            memcpy(&reg, request->data, sizeof(reg));
            ++menu_register_calls;
            reply.result = reg.id_code == FEATURE_ID ? FX_OK : FX_ARGUMENT;
            reply.value[0] = ROW_TOKEN;
        } else if (request->arg[2] == FX_Z63_MENU_SHOW && request->bytes == sizeof(FxZ63MenuShow)) {
            ++menu_show_calls;
            reply.result = FX_OK;
        } else if (request->arg[2] == FX_Z63_MENU_UNREGISTER &&
                   request->bytes == sizeof(FxZ63MenuHandle)) {
            ++menu_unregister_calls;
            reply.result = FX_OK;
        } else {
            reply.result = FX_ARGUMENT;
        }
    } else if (request->operation == FX_S_PLATFORM &&
               request->arg[0] == FX_BIND_CALL &&
               request->arg[1] == DATA_TOKEN) {
        uint32_t op = (uint32_t)request->arg[2];
        if (op == FX_Z63_BLACKLEVEL_STATUS) {
            reply.result = FX_OK;
            reply.bytes = (uint32_t)sizeof(status);
            memcpy(reply.data, &status, sizeof(status));
        } else if (op == FX_Z63_BLACKLEVEL_SET &&
                   request->bytes == sizeof(FxZ63BlacklevelSet)) {
            ++set_calls;
            memcpy(&last_set, request->data, sizeof(last_set));
            if (last_set.revision != status.revision) {
                reply.result = FX_STALE;
            } else if (last_set.active > 1u || last_set.fast_packet == 0u ||
                       last_set.slow_packet == 0u) {
                reply.result = FX_ARGUMENT;
            } else {
                reply.result = FX_OK;
                status.revision++;
                status.active = last_set.active;
            }
        } else if (op == FX_Z63_BLACKLEVEL_CLEAR && request->bytes == 0u) {
            ++clear_calls;
            reply.result = FX_OK;
            status.revision++;
            status.active = 0u;
        } else if (op == FX_Z63_BLACKLEVEL_STILLS &&
                   request->bytes == sizeof(FxZ63BlacklevelChoice)) {
            ++stills_calls;
            memcpy(&last_choice, request->data, sizeof(last_choice));
            reply.result = last_choice.value <= 1u ? FX_OK : FX_ARGUMENT;
            status.stills_opt_in = last_choice.value;
        } else {
            reply.result = FX_ARGUMENT;
        }
    } else if (request->operation == FX_S_UI && request->arg[0] == FX_UI_PUT) {
        FxUiControl control;
        memcpy(&control, request->data, sizeof(control));
        if (control.kind == FX_UI_PAGE) ++page_puts;
        if (control.kind == FX_UI_SWITCH) ++switch_puts;
        reply.result = FX_OK;
    } else if (request->operation == FX_S_UI && request->arg[0] == FX_UI_POLL) {
        if (event_ready) {
            reply.result = FX_OK;
            reply.bytes = (uint32_t)sizeof(FxUiEvent);
            memcpy(reply.data, &pending_event, sizeof(pending_event));
            event_ready = 0u;
        } else {
            reply.result = FX_EMPTY;
        }
    } else {
        reply.result = FX_ARGUMENT;
    }
    exchange.reply = reply;
}

static FxServiceRequest next_request(uint32_t event, uint32_t value)
{
    FxServiceRequest empty;
    memset(&empty, 0, sizeof(empty));
    const uint32_t previous = exchange.request.sequence;
    for (uint32_t attempt = 0u; attempt < 64u; ++attempt) {
        api.event = event;
        api.event_value = value;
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
    return empty;
}

static int is_call(const FxServiceRequest *request, uint64_t token, uint32_t op)
{
    return request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_CALL && request->arg[1] == token &&
        request->arg[2] == op;
}

int main(void)
{
    reset_all();
    FxServiceRequest request = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&request, FX_Z63_MENU_BINDING), "opens z63.menu");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_REGISTER) &&
          menu_register_calls == 1u, "registers blacklevel feature row");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_SHOW),
          "shows feature row");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&request, FX_Z63_BLACKLEVEL_BINDING),
          "opens camera.sensor.black_level");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, DATA_TOKEN, FX_Z63_BLACKLEVEL_STATUS),
          "reads signed policy status");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, DATA_TOKEN, FX_Z63_BLACKLEVEL_SET) &&
          set_calls == 1u, "publishes plugin policy with SET");
    check(last_set.revision == 1u && last_set.active == 1u &&
          last_set.gain_action == FX_Z63_BLACKLEVEL_SEND_FAST &&
          last_set.publish_action == FX_Z63_BLACKLEVEL_SEND_SLOW &&
          last_set.capture_action == FX_Z63_BLACKLEVEL_SEND_NONE &&
          last_set.fast_packet == UINT32_C(0x08302881) &&
          last_set.slow_packet == UINT32_C(0x01302881),
          "policy payload moves decisions and packet bytes out of Port");
    request = next_request(FX_EVENT_TICK, 0u);
    check(request.operation == FX_S_UI && request.arg[0] == FX_UI_PUT &&
          page_puts == 1u, "adds plugin-owned settings page");
    request = next_request(FX_EVENT_TICK, 0u);
    check(request.operation == FX_S_UI && request.arg[0] == FX_UI_PUT &&
          switch_puts == 1u, "adds stills switch");
    request = next_request(FX_EVENT_TICK, 0u);
    check(request.operation == FX_S_UI && request.arg[0] == FX_UI_POLL,
          "polls for stills input");

    memset(&pending_event, 0, sizeof(pending_event));
    pending_event.serial = 1u;
    pending_event.control = 2u;
    pending_event.event = FX_INPUT_CHANGE;
    pending_event.value = 1u;
    event_ready = 1u;
    (void)next_request(FX_EVENT_TICK, 0u);
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, DATA_TOKEN, FX_Z63_BLACKLEVEL_STILLS),
          "change event writes stills state through the service");
    check(last_choice.value == 1u, "stills value is one");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, DATA_TOKEN, FX_Z63_BLACKLEVEL_STATUS),
          "refreshes status after stills change");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, DATA_TOKEN, FX_Z63_BLACKLEVEL_SET) &&
          last_set.revision == 2u &&
          last_set.capture_action == FX_Z63_BLACKLEVEL_SEND_SLOW,
          "re-publishes capture action for stills on");
    (void)next_request(FX_EVENT_TICK, 0u);
    request = next_request(FX_EVENT_TICK, 0u);
    check(request.operation == FX_S_UI && request.arg[0] == FX_UI_POLL,
          "events poll remains nonblocking");

    request = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&request, DATA_TOKEN, FX_Z63_BLACKLEVEL_CLEAR),
          "stop clears the published policy");
    request = next_request(FX_EVENT_STOP, 0u);
    check(request.operation == FX_S_PLATFORM && request.arg[0] == FX_BIND_CLOSE &&
          request.arg[1] == DATA_TOKEN,
          "stop closes the data binding after clear");
    request = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_SHOW),
          "stop hides the menu row");
    request = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_UNREGISTER),
          "stop unregisters the menu row");
    request = next_request(FX_EVENT_STOP, 0u);
    check(request.operation == FX_S_PLATFORM && request.arg[0] == FX_BIND_CLOSE &&
          request.arg[1] == MENU_TOKEN,
          "stop closes the menu binding");
    request = next_request(FX_EVENT_STOP, 0u);
    check(request.sequence == 0u && clear_calls == 1u && stills_calls == 1u,
          "stop quiesces after cleanup");

    printf("SUMMARY %u/%u passed\n", checks - failures, checks);
    return failures == 0u ? 0 : 1;
}
