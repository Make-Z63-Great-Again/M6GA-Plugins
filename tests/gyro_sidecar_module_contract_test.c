#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "gyro_sidecar_policy.h"

#include <stdio.h>
#include <string.h>

#define GATE_TOKEN UINT64_C(0x1111)
#define MENU_TOKEN UINT64_C(0x2222)
#define CARD_TOKEN UINT64_C(0x3333)
#define MOTION_TOKEN UINT64_C(0x4444)
#define ROW_TOKEN UINT32_C(0x5555)
#define FEATURE_ID 5u

extern int fenestra_module_entry(const FxModuleServices *);

static FxServiceModule api;
static FxServiceExchange exchange;
static uint32_t generation = 1u;
static uint32_t gate_state;
static uint32_t gate_get_ok;
static uint32_t fail_gate_get;
static uint32_t card_open_before_ready;
static uint32_t card_call_before_ready;
static uint32_t card_open_calls;
static uint32_t card_query_calls;
static uint32_t card_file_calls;
static uint32_t motion_open_calls;
static uint32_t motion_status_calls;
static uint32_t gate_get_calls;
static uint32_t gate_set_calls;
static uint32_t gate_persist_calls;
static uint32_t close_gate_calls;
static uint32_t close_menu_calls;
static uint32_t close_card_calls;
static uint32_t close_motion_calls;
static uint32_t last_gate_set;
static uint32_t last_menu_visible;
static uint32_t last_menu_event;
static uint32_t last_menu_value;
static uint32_t last_register_id;
static uint64_t motion_binding;
static uint32_t failures;
static uint32_t checks;
static char log_text[GYRO_SIDECAR_PATH_MAX];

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

static int log_sink(void *context, const char *text)
{
    (void)context;
    snprintf(log_text, sizeof(log_text), "%s", text ? text : "");
    return 0;
}

static void reset_module(void)
{
    memset(&api, 0, sizeof(api));
    memset(&exchange, 0, sizeof(exchange));
    ++generation;
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.base.context = log_text;
    api.base.log = log_sink;
    api.service_abi = FX_SERVICE_ABI;
    api.owner = 31u;
    api.generation = generation;
    api.capabilities = FX_SDK_CAPS;
    api.exchange = &exchange;
    api.time_ms = 1000u;
    gate_state = 0u;
    gate_get_ok = 0u;
    fail_gate_get = 0u;
    card_open_before_ready = 0u;
    card_call_before_ready = 0u;
    card_open_calls = 0u;
    card_query_calls = 0u;
    card_file_calls = 0u;
    motion_open_calls = 0u;
    motion_status_calls = 0u;
    gate_get_calls = 0u;
    gate_set_calls = 0u;
    gate_persist_calls = 0u;
    close_gate_calls = 0u;
    close_menu_calls = 0u;
    close_card_calls = 0u;
    close_motion_calls = 0u;
    last_gate_set = UINT32_MAX;
    last_menu_visible = UINT32_MAX;
    last_menu_event = 0u;
    last_menu_value = 0u;
    last_register_id = 0u;
    motion_binding = 0u;
    log_text[0] = '\0';
}

static void write_le32(uint8_t *out, uint32_t value)
{
    out[0] = (uint8_t)value;
    out[1] = (uint8_t)(value >> 8);
    out[2] = (uint8_t)(value >> 16);
    out[3] = (uint8_t)(value >> 24);
}

static void fail_reply(FxServiceReply *reply, FxResult result)
{
    reply->result = (uint32_t)result;
    reply->value[0] = 0u;
}

static void respond(const FxServiceRequest *request)
{
    FxServiceReply reply;
    memset(&reply, 0, sizeof(reply));
    reply.sequence = request->sequence;
    if (request->operation != FX_S_PLATFORM) {
        fail_reply(&reply, FX_ARGUMENT);
        exchange.reply = reply;
        return;
    }

    uint32_t sub = (uint32_t)request->arg[0];
    if (sub == FX_BIND_OPEN) {
        const char *name = (const char *)request->data;
        if (request->bytes != 64u || request->arg[1] != 1u) {
            fail_reply(&reply, FX_ARGUMENT);
        } else if (strcmp(name, FX_Z63_GATE_BINDING) == 0) {
            reply.result = FX_OK;
            reply.value[0] = GATE_TOKEN;
        } else if (strcmp(name, FX_Z63_MENU_BINDING) == 0) {
            reply.result = FX_OK;
            reply.value[0] = MENU_TOKEN;
        } else if (strcmp(name, "card.files") == 0) {
            ++card_open_calls;
            if (!gate_get_ok)
                card_open_before_ready = 1u;
            reply.result = FX_OK;
            reply.value[0] = CARD_TOKEN;
        } else if (strcmp(name, "camera.motion.gyro") == 0) {
            ++motion_open_calls;
            if (gate_state == 1u) {
                reply.result = FX_OK;
                reply.value[0] = MOTION_TOKEN;
                motion_binding = MOTION_TOKEN;
            } else {
                fail_reply(&reply, FX_CAPABILITY);
                motion_binding = 0u;
            }
        } else {
            fail_reply(&reply, FX_CAPABILITY);
        }
        exchange.reply = reply;
        return;
    }

    uint64_t token = request->arg[1];
    if (sub == FX_BIND_CLOSE) {
        reply.result = FX_OK;
        if (token == GATE_TOKEN) {
            ++close_gate_calls;
        } else if (token == MENU_TOKEN) {
            ++close_menu_calls;
        } else if (token == CARD_TOKEN) {
            ++close_card_calls;
        } else if (token == MOTION_TOKEN) {
            ++close_motion_calls;
            motion_binding = 0u;
        } else {
            fail_reply(&reply, FX_STALE);
        }
        exchange.reply = reply;
        return;
    }

    if (sub != FX_BIND_CALL) {
        fail_reply(&reply, FX_ARGUMENT);
        exchange.reply = reply;
        return;
    }

    uint32_t op = (uint32_t)request->arg[2];
    if (token == GATE_TOKEN) {
        FxZ63GateRequest gate_request;
        if (request->arg[3] != 0u ||
            request->bytes < (uint32_t)sizeof(gate_request)) {
            fail_reply(&reply, FX_ARGUMENT);
            exchange.reply = reply;
            return;
        }
        memcpy(&gate_request, request->data, sizeof(gate_request));
        if (op == FX_Z63_GATE_GET) {
            ++gate_get_calls;
            if (gate_request.id_code != FEATURE_ID ||
                gate_request.value != 0u) {
                fail_reply(&reply, FX_ARGUMENT);
            } else if (fail_gate_get) {
                fail_reply(&reply, FX_INTERRUPTED);
                gate_get_ok = 0u;
            } else {
                reply.result = FX_OK;
                reply.value[0] = gate_state;
                gate_get_ok = 1u;
            }
        } else if (op == FX_Z63_GATE_SET) {
            ++gate_set_calls;
            if (!gate_get_ok) {
                fail_reply(&reply, FX_INTERRUPTED);
            } else if (gate_request.id_code != FEATURE_ID ||
                       gate_request.value > 1u ||
                       request->bytes != (uint32_t)sizeof(gate_request)) {
                fail_reply(&reply, FX_ARGUMENT);
            } else {
                last_gate_set = gate_request.value;
                gate_state = gate_request.value;
                reply.result = FX_OK;
            }
        } else if (op == FX_Z63_GATE_PERSIST) {
            ++gate_persist_calls;
            if (!gate_get_ok || request->bytes != 0u ||
                gate_state != 0u) {
                fail_reply(&reply, FX_STATE);
            } else {
                reply.result = FX_OK;
            }
        } else {
            fail_reply(&reply, FX_ARGUMENT);
        }
        exchange.reply = reply;
        return;
    }

    if (token == MENU_TOKEN) {
        FxZ63MenuRegister reg;
        FxZ63MenuShow show;
        FxZ63MenuHandle handle;
        FxZ63MenuDispatch dispatch;
        if (op == FX_Z63_MENU_REGISTER &&
            request->bytes == (uint32_t)sizeof(reg)) {
            memcpy(&reg, request->data, sizeof(reg));
            last_register_id = reg.id_code;
            if (reg.id_code == FEATURE_ID && reg.reserved == 0u) {
                reply.result = FX_OK;
                reply.value[0] = ROW_TOKEN;
            } else {
                fail_reply(&reply, FX_ARGUMENT);
            }
        } else if (op == FX_Z63_MENU_SHOW &&
                   request->bytes == (uint32_t)sizeof(show)) {
            memcpy(&show, request->data, sizeof(show));
            last_menu_visible = show.visible;
            reply.result = show.handle == ROW_TOKEN ? FX_OK : FX_STALE;
        } else if (op == FX_Z63_MENU_UNREGISTER &&
                   request->bytes == (uint32_t)sizeof(handle)) {
            memcpy(&handle, request->data, sizeof(handle));
            reply.result = handle.handle == ROW_TOKEN ?
                FX_OK : FX_STALE;
            if (reply.result == FX_OK) {
                reply.result = FX_OK;
            }
        } else if (op == FX_Z63_MENU_DISPATCH &&
                   request->bytes == (uint32_t)sizeof(dispatch)) {
            memcpy(&dispatch, request->data, sizeof(dispatch));
            last_menu_event = dispatch.event;
            last_menu_value = dispatch.value;
            reply.result = dispatch.handle == ROW_TOKEN ?
                FX_OK : FX_STALE;
        } else {
            fail_reply(&reply, FX_ARGUMENT);
        }
        exchange.reply = reply;
        return;
    }

    if (token == CARD_TOKEN) {
        if (!gate_get_ok)
            card_call_before_ready = 1u;
        if (op == FX_FILE_QUERY && request->bytes == 0u) {
            FxFileInfo info;
            ++card_query_calls;
            memset(&info, 0, sizeof(info));
            info.abi = 1u;
            info.bytes = (uint32_t)sizeof(info);
            info.operations = (1u << FX_FILE_OPEN) |
                              (1u << FX_FILE_QUERY);
            info.max_chunk = 4096u;
            info.path_bytes = 256u;
            memcpy(reply.data, &info, sizeof(info));
            reply.bytes = (uint32_t)sizeof(info);
            reply.result = FX_OK;
        } else {
            ++card_file_calls;
            fail_reply(&reply, FX_CAPABILITY);
        }
        exchange.reply = reply;
        return;
    }

    if (token == MOTION_TOKEN) {
        if (op != 0u || request->arg[3] != 0u ||
            request->bytes != 0u) {
            fail_reply(&reply, FX_ARGUMENT);
        } else {
            ++motion_status_calls;
            if (!gate_get_ok || gate_state == 0u) {
                fail_reply(&reply, FX_CAPABILITY);
            } else {
                write_le32(reply.data + 0u, 2u);
                write_le32(reply.data + 4u, 100u);
                write_le32(reply.data + 8u, 1u);
                write_le32(reply.data + 12u, 0u);
                reply.bytes = 16u;
                reply.result = FX_OK;
            }
        }
        exchange.reply = reply;
        return;
    }

    fail_reply(&reply, FX_STALE);
    exchange.reply = reply;
}

static FxServiceRequest next_request(uint32_t event, uint32_t event_value)
{
    FxServiceRequest none;
    memset(&none, 0, sizeof(none));
    for (uint32_t attempt = 0u; attempt < 32u; ++attempt) {
        uint32_t previous = exchange.request.sequence;
        api.event = attempt == 0u ? event : 0u;
        api.event_value = attempt == 0u ? event_value : 0u;
        if (fenestra_module_entry(&api.base) != FX_OK) {
            check(0, "module entry returns zero");
            return none;
        }
        if (exchange.request.sequence != previous) {
            FxServiceRequest submitted = exchange.request;
            respond(&submitted);
            return submitted;
        }
    }
    return none;
}

static int is_open(const FxServiceRequest *request, const char *name)
{
    return request->sequence != 0u &&
           request->operation == FX_S_PLATFORM &&
           request->arg[0] == FX_BIND_OPEN &&
           request->arg[1] == 1u &&
           request->bytes == 64u &&
           strcmp((const char *)request->data, name) == 0;
}

static int is_call(const FxServiceRequest *request, uint64_t token,
                   uint32_t op)
{
    return request->sequence != 0u &&
           request->operation == FX_S_PLATFORM &&
           request->arg[0] == FX_BIND_CALL &&
           request->arg[1] == token &&
           request->arg[2] == op;
}

static int is_close(const FxServiceRequest *request, uint64_t token)
{
    return request->sequence != 0u &&
           request->operation == FX_S_PLATFORM &&
           request->arg[0] == FX_BIND_CLOSE &&
           request->arg[1] == token;
}

static void drive_to_default_off(void)
{
    FxServiceRequest request = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&request, "z63.gate"),
          "opens z63.gate v1 before readiness");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&request, FX_Z63_MENU_BINDING),
          "opens z63.menu v1 through FxModuleServices");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
          "queries z63.gate before card or motion access");
    check(card_open_calls == 0u && card_query_calls == 0u,
          "no card access precedes the APP_READY-observing gate query");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&request, "card.files") && gate_get_ok,
          "opens card.files only after the gate query succeeded");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&request, "camera.motion.gyro"),
          "opens camera.motion.gyro through FxModuleServices");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_REGISTER) &&
              last_register_id == FEATURE_ID,
          "registers gyro catalog feature 5");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_SHOW) &&
              last_menu_visible == 1u,
          "shows the gyro menu row");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_menu_value == 0u,
          "dispatches the default-off state to the menu row");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
          "polls the gate while default off");
    check(gate_set_calls == 0u && gate_persist_calls == 0u &&
              motion_status_calls == 0u && card_query_calls == 0u,
          "default off performs no policy write, status, or card I/O");
}

int main(void)
{
    reset_module();
    drive_to_default_off();

    FxServiceRequest request = next_request(FX_EVENT_ACTION, 1u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_SET) &&
              last_gate_set == 1u,
          "enable action writes feature gate 5 through z63.gate");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_menu_value == 1u,
          "enable dispatches the policy state to z63.menu");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, CARD_TOKEN, FX_FILE_QUERY) &&
              !card_call_before_ready && !card_open_before_ready,
          "enabled card.files work begins only after APP_READY");

    request = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&request, "camera.motion.gyro"),
          "enabling opens camera.motion.gyro after the card query");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, MOTION_TOKEN, 0u) &&
              request.bytes == 0u,
          "enabled motion status call uses the public status operation");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
          "status refresh delay yields to gate polling");
    gyro_sidecar_status_reply expected_reply;
    char expected_text[GYRO_SIDECAR_PATH_MAX];
    memset(&expected_reply, 0, sizeof(expected_reply));
    expected_reply.available = 1;
    expected_reply.status.clips_done = 2u;
    expected_reply.status.rows = 100u;
    expected_reply.status.recording = 1u;
    expected_reply.status.last_error = 0u;
    expected_reply.auto_delay = GYRO_SIDECAR_STATUS_DELAY;
    (void)gyro_sidecar_format_status_text(
        expected_text, sizeof(expected_text), &expected_reply);
    check(strcmp(log_text, expected_text) == 0,
          "status reply is formatted by gyro_sidecar_policy.c");
    check(card_file_calls == 0u && card_query_calls == 1u,
          "card.files query is real and no unrequested file write occurs");

    gate_state = 0u;
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
          "gate poll observes an external disable");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_close(&request, MOTION_TOKEN),
          "disable detaches the motion binding for stock restoration");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_menu_value == 0u,
          "disable dispatches stock state through z63.menu");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
          "disabled module resumes gate polling");
    check(card_query_calls == 1u,
          "disable performs no additional card I/O");

    reset_module();
    fail_gate_get = 1u;
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&request, "z63.gate"),
          "APP_READY test opens the gate binding first");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&request, FX_Z63_MENU_BINDING),
          "APP_READY test opens the menu binding");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
          "APP_READY test sends the readiness query");
    request = next_request(FX_EVENT_TICK, 0u);
    check(request.sequence == 0u && card_open_calls == 0u &&
              card_query_calls == 0u,
          "failed readiness query blocks card service use");
    fail_gate_get = 0u;
    api.time_ms = 7000u;
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
          "readiness query retries after the five-second policy delay");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&request, "card.files") && gate_get_ok,
          "card.files opens only after the retry succeeds");

    reset_module();
    gate_state = 1u;
    (void)next_request(FX_EVENT_TICK, 0u);
    (void)next_request(FX_EVENT_TICK, 0u);
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
          "unload test observes enabled gate state");
    (void)next_request(FX_EVENT_TICK, 0u);
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&request, "camera.motion.gyro") &&
              motion_binding == MOTION_TOKEN,
          "unload test opens motion while enabled");
    (void)next_request(FX_EVENT_TICK, 0u);
    (void)next_request(FX_EVENT_TICK, 0u);
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_menu_value == 1u,
          "unload test reaches the enabled menu state");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, CARD_TOKEN, FX_FILE_QUERY),
          "unload test performs the enabled card query");
    request = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&request, MOTION_TOKEN, 0u),
          "unload test starts with a live motion status path");
    request = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_SET) &&
              last_gate_set == 0u,
          "unload clears feature gate 5 to restore stock");
    request = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_PERSIST) &&
              gate_state == 0u,
          "unload persists the stock gate only after readiness");
    request = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_menu_value == 0u,
          "unload dispatches stock menu state");
    request = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_SHOW) &&
              last_menu_visible == 0u,
          "unload hides the gyro menu row");
    request = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_UNREGISTER),
          "unload unregisters the gyro menu row");
    request = next_request(FX_EVENT_STOP, 0u);
    check(is_close(&request, MOTION_TOKEN),
          "unload closes the motion binding");
    request = next_request(FX_EVENT_STOP, 0u);
    check(is_close(&request, CARD_TOKEN),
          "unload closes the card binding");
    request = next_request(FX_EVENT_STOP, 0u);
    check(is_close(&request, MENU_TOKEN),
          "unload closes the menu binding");
    request = next_request(FX_EVENT_STOP, 0u);
    check(is_close(&request, GATE_TOKEN),
          "unload closes the gate binding");
    request = next_request(FX_EVENT_STOP, 0u);
    check(request.sequence == 0u && gate_state == 0u,
          "unload quiesces after restoring stock");
    check(motion_open_calls >= 1u && gate_get_calls >= 1u &&
              last_menu_event == FX_INPUT_CHANGE &&
              close_motion_calls >= 1u && close_card_calls == 1u &&
              close_menu_calls == 1u && close_gate_calls == 1u,
          "unload releases every service lease");

    check(checks > 0u && failures == 0u, "all contract checks passed");
    printf("SUMMARY %u/%u passed\n", checks - failures, checks);
    return failures == 0u ? 0 : 1;
}
