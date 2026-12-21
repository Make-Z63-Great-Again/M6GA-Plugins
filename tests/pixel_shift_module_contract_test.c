#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "pixel_shift_policy.h"

#include <stdio.h>
#include <string.h>

#define GATE_TOKEN UINT64_C(0x1111)
#define PIXEL_TOKEN UINT64_C(0x2222)
#define MENU_TOKEN UINT64_C(0x3333)
#define ROW_TOKEN UINT32_C(0x4444)
#define FEATURE_ID 25u

extern int fenestra_module_entry(const FxModuleServices *);

static FxServiceModule api;
static FxServiceExchange exchange;
static uint32_t generation = 1u;
static uint32_t gate_state;
static uint32_t mock_group;
static uint32_t mock_mask;
static uint32_t mock_frames;
static uint32_t mock_busy;
static uint32_t mock_merge;
static uint32_t row_in_use;
static uint32_t fail_gate_open;
static uint32_t fail_pixel_open;
static uint32_t fail_menu_open;
static uint32_t fail_menu_register;
static uint32_t fail_menu_show_stale;
static uint32_t fail_menu_dispatch_stale;
static uint32_t fail_status;
static uint32_t truncate_status;
static uint32_t invalid_status;
static uint32_t fail_action;
static uint32_t gate_get_calls;
static uint32_t gate_set_calls;
static uint32_t gate_persist_calls;
static uint32_t card_io_calls;
static uint32_t pixel_open_calls;
static uint32_t pixel_close_calls;
static uint32_t pixel_status_calls;
static uint32_t pixel_cycle_calls;
static uint32_t pixel_clear_calls;
static uint32_t pixel_toggle_calls;
static uint32_t last_toggle_index;
static uint32_t menu_open_calls;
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
    mock_group = 4u;
    mock_mask = 0u;
    mock_frames = 8u;
    mock_busy = 0u;
    mock_merge = 0u;
    row_in_use = 0u;
    fail_gate_open = 0u;
    fail_pixel_open = 0u;
    fail_menu_open = 0u;
    fail_menu_register = 0u;
    fail_menu_show_stale = 0u;
    fail_menu_dispatch_stale = 0u;
    fail_status = 0u;
    truncate_status = 0u;
    invalid_status = 0u;
    fail_action = 0u;
    gate_get_calls = 0u;
    gate_set_calls = 0u;
    gate_persist_calls = 0u;
    card_io_calls = 0u;
    pixel_open_calls = 0u;
    pixel_close_calls = 0u;
    pixel_status_calls = 0u;
    pixel_cycle_calls = 0u;
    pixel_clear_calls = 0u;
    pixel_toggle_calls = 0u;
    last_toggle_index = UINT32_MAX;
    menu_open_calls = 0u;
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

static uint32_t count_bits(uint32_t mask)
{
    uint32_t count = 0u;
    while (mask) {
        count += mask & 1u;
        mask >>= 1;
    }
    return count;
}

static uint32_t expect_menu(uint32_t group, uint32_t selected,
                            uint32_t frames, uint32_t state,
                            uint32_t allowed, uint32_t busy, uint32_t extra)
{
    return (group & 0xffu) | ((selected & 0xffu) << 8) |
           ((frames & 0xffu) << 16) | ((state & 0xfu) << 24) |
           ((allowed & 1u) << 28) | ((busy & 1u) << 29) | extra;
}

static void send_reply(FxResult result, uint64_t value0,
                       const void *data, uint32_t bytes)
{
    memset(&exchange.reply, 0, sizeof(exchange.reply));
    exchange.reply.sequence = exchange.request.sequence;
    exchange.reply.result = (uint32_t)result;
    exchange.reply.value[0] = value0;
    exchange.reply.bytes = bytes;
    if (data && bytes) {
        memcpy(exchange.reply.data, data, bytes);
    }
}

static void respond_gate(const FxServiceRequest *request)
{
    uint32_t op = (uint32_t)request->arg[2];
    FxZ63GateRequest gate_request;
    if (op == FX_Z63_GATE_PERSIST) {
        ++gate_persist_calls;
        ++card_io_calls;
        send_reply(request->bytes ? FX_ARGUMENT : FX_OK, 0u, 0, 0u);
        return;
    }
    if (request->bytes != (uint32_t)sizeof(gate_request)) {
        send_reply(FX_ARGUMENT, 0u, 0, 0u);
        return;
    }
    memcpy(&gate_request, request->data, sizeof(gate_request));
    if (gate_request.id_code != FEATURE_ID) {
        send_reply(FX_ARGUMENT, 0u, 0, 0u);
        return;
    }
    if (op == FX_Z63_GATE_GET) {
        ++gate_get_calls;
        if (gate_request.value != 0u) {
            send_reply(FX_ARGUMENT, 0u, 0, 0u);
        } else {
            send_reply(FX_OK, gate_state, 0, 0u);
        }
    } else if (op == FX_Z63_GATE_SET) {
        ++gate_set_calls;
        last_gate_set = gate_request.value;
        if (gate_request.value > 1u) {
            send_reply(FX_ARGUMENT, 0u, 0, 0u);
            return;
        }
        gate_state = gate_request.value;
        if (!gate_state) {
            mock_group = 4u;
            mock_mask = 0u;
        }
        send_reply(FX_OK, 0u, 0, 0u);
    } else {
        send_reply(FX_ARGUMENT, 0u, 0, 0u);
    }
}

static void respond_pixel(const FxServiceRequest *request)
{
    uint32_t op = (uint32_t)request->arg[2];
    if (!gate_state) {
        send_reply(FX_CAPABILITY, 0u, 0, 0u);
        return;
    }
    if (op == FX_Z63_PIXEL_SHIFT_STATUS) {
        FxZ63PixelShiftStatus status;
        ++pixel_status_calls;
        if (request->bytes || fail_status) {
            send_reply(request->bytes ? FX_ARGUMENT : FX_CAPABILITY,
                       0u, 0, 0u);
            return;
        }
        memset(&status, 0, sizeof(status));
        status.allowed = 1u;
        status.group_size = invalid_status ? 7u : mock_group;
        status.frame_count = mock_frames;
        status.selected = count_bits(mock_mask);
        status.busy = mock_busy;
        status.merge_state = mock_merge;
        send_reply(FX_OK, 0u, &status,
                   truncate_status ? 20u : (uint32_t)sizeof(status));
        return;
    }
    if (op == FX_Z63_PIXEL_SHIFT_CYCLE_SIZE) {
        ++pixel_cycle_calls;
        if (request->bytes) {
            send_reply(FX_ARGUMENT, 0u, 0, 0u);
        } else if (mock_busy || fail_action) {
            send_reply(mock_busy ? FX_BUSY : FX_IO, 0u, 0, 0u);
        } else {
            mock_group = mock_group == 4u ? 8u :
                         mock_group == 8u ? 16u :
                         mock_group == 16u ? 32u : 4u;
            mock_mask = 0u;
            send_reply(FX_OK, 0u, 0, 0u);
        }
        return;
    }
    if (op == FX_Z63_PIXEL_SHIFT_CLEAR) {
        ++pixel_clear_calls;
        if (request->bytes) {
            send_reply(FX_ARGUMENT, 0u, 0, 0u);
        } else if (mock_busy || fail_action) {
            send_reply(mock_busy ? FX_BUSY : FX_IO, 0u, 0, 0u);
        } else {
            mock_mask = 0u;
            send_reply(FX_OK, 0u, 0, 0u);
        }
        return;
    }
    if (op == FX_Z63_PIXEL_SHIFT_TOGGLE) {
        FxZ63PixelShiftToggle toggle;
        ++pixel_toggle_calls;
        if (request->bytes != (uint32_t)sizeof(toggle)) {
            send_reply(FX_ARGUMENT, 0u, 0, 0u);
            return;
        }
        memcpy(&toggle, request->data, sizeof(toggle));
        last_toggle_index = toggle.index;
        if (toggle.reserved || toggle.index >= FX_Z63_PIXEL_SHIFT_MAX_FRAMES) {
            send_reply(FX_ARGUMENT, 0u, 0, 0u);
        } else if (mock_busy || fail_action) {
            send_reply(mock_busy ? FX_BUSY : FX_IO, 0u, 0, 0u);
        } else if (toggle.index >= mock_frames) {
            send_reply(FX_ARGUMENT, 0u, 0, 0u);
        } else {
            mock_mask ^= UINT32_C(1) << toggle.index;
            send_reply(FX_OK, 0u, 0, 0u);
        }
        return;
    }
    send_reply(FX_ARGUMENT, 0u, 0, 0u);
}

static void respond_menu(const FxServiceRequest *request)
{
    uint32_t op = (uint32_t)request->arg[2];
    if (op == FX_Z63_MENU_REGISTER) {
        FxZ63MenuRegister register_request;
        ++menu_register_calls;
        if (request->bytes != (uint32_t)sizeof(register_request)) {
            send_reply(FX_ARGUMENT, 0u, 0, 0u);
            return;
        }
        memcpy(&register_request, request->data, sizeof(register_request));
        last_register_id = register_request.id_code;
        if (register_request.id_code != FEATURE_ID ||
            register_request.reserved) {
            send_reply(FX_ARGUMENT, 0u, 0, 0u);
        } else if (fail_menu_register || row_in_use) {
            send_reply(FX_STATE, 0u, 0, 0u);
        } else {
            row_in_use = 1u;
            send_reply(FX_OK, ROW_TOKEN, 0, 0u);
        }
        return;
    }
    if (op == FX_Z63_MENU_SHOW) {
        FxZ63MenuShow show_request;
        ++menu_show_calls;
        if (request->bytes != (uint32_t)sizeof(show_request)) {
            send_reply(FX_ARGUMENT, 0u, 0, 0u);
            return;
        }
        memcpy(&show_request, request->data, sizeof(show_request));
        last_menu_visible = show_request.visible;
        if (fail_menu_show_stale || show_request.handle != ROW_TOKEN) {
            send_reply(FX_STALE, 0u, 0, 0u);
        } else {
            row_in_use = show_request.visible ? 1u : row_in_use;
            send_reply(FX_OK, 0u, 0, 0u);
        }
        return;
    }
    if (op == FX_Z63_MENU_UNREGISTER) {
        FxZ63MenuHandle handle_request;
        ++menu_unregister_calls;
        if (request->bytes != (uint32_t)sizeof(handle_request)) {
            send_reply(FX_ARGUMENT, 0u, 0, 0u);
            return;
        }
        memcpy(&handle_request, request->data, sizeof(handle_request));
        if (handle_request.handle != ROW_TOKEN) {
            send_reply(FX_STALE, 0u, 0, 0u);
        } else {
            row_in_use = 0u;
            send_reply(FX_OK, 0u, 0, 0u);
        }
        return;
    }
    if (op == FX_Z63_MENU_DISPATCH) {
        FxZ63MenuDispatch dispatch_request;
        ++menu_dispatch_calls;
        if (request->bytes != (uint32_t)sizeof(dispatch_request)) {
            send_reply(FX_ARGUMENT, 0u, 0, 0u);
            return;
        }
        memcpy(&dispatch_request, request->data, sizeof(dispatch_request));
        last_dispatch_event = dispatch_request.event;
        last_dispatch_value = dispatch_request.value;
        if (fail_menu_dispatch_stale ||
            dispatch_request.handle != ROW_TOKEN ||
            dispatch_request.reserved) {
            send_reply(FX_STALE, 0u, 0, 0u);
        } else {
            send_reply(FX_OK, 0u, 0, 0u);
        }
        return;
    }
    send_reply(FX_ARGUMENT, 0u, 0, 0u);
}

static void respond(const FxServiceRequest *request)
{
    if (request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_OPEN) {
        if (request->bytes != 64u) {
            send_reply(FX_ARGUMENT, 0u, 0, 0u);
        } else if (text_eq((const char *)request->data,
                           FX_Z63_GATE_BINDING)) {
            if (request->arg[1] != FX_Z63_GATE_VERSION) {
                send_reply(FX_ARGUMENT, 0u, 0, 0u);
            } else if (fail_gate_open) {
                send_reply(FX_CAPABILITY, 0u, 0, 0u);
            } else {
                send_reply(FX_OK, GATE_TOKEN, 0, 0u);
            }
        } else if (text_eq((const char *)request->data,
                           FX_Z63_PIXEL_SHIFT_BINDING)) {
            ++pixel_open_calls;
            if (request->arg[1] != FX_Z63_PIXEL_SHIFT_VERSION) {
                send_reply(FX_ARGUMENT, 0u, 0, 0u);
            } else if (!gate_state || fail_pixel_open) {
                send_reply(FX_CAPABILITY, 0u, 0, 0u);
            } else {
                send_reply(FX_OK, PIXEL_TOKEN, 0, 0u);
            }
        } else if (text_eq((const char *)request->data,
                           FX_Z63_MENU_BINDING)) {
            ++menu_open_calls;
            if (request->arg[1] != FX_Z63_MENU_VERSION) {
                send_reply(FX_ARGUMENT, 0u, 0, 0u);
            } else if (fail_menu_open) {
                send_reply(FX_CAPABILITY, 0u, 0, 0u);
            } else {
                send_reply(FX_OK, MENU_TOKEN, 0, 0u);
            }
        } else {
            send_reply(FX_CAPABILITY, 0u, 0, 0u);
        }
        return;
    }
    if (request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_CLOSE) {
        if (request->arg[1] == PIXEL_TOKEN) {
            ++pixel_close_calls;
        }
        send_reply(FX_OK, 0u, 0, 0u);
        return;
    }
    if (request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_CALL) {
        if (request->arg[1] == GATE_TOKEN) {
            respond_gate(request);
            return;
        }
        if (request->arg[1] == PIXEL_TOKEN) {
            respond_pixel(request);
            return;
        }
        if (request->arg[1] == MENU_TOKEN) {
            respond_menu(request);
            return;
        }
    }
    send_reply(FX_ARGUMENT, 0u, 0, 0u);
}

static FxServiceRequest next_request(uint32_t event, uint32_t event_value)
{
    FxServiceRequest failed;
    for (uint32_t attempt = 0u; attempt < 32u; ++attempt) {
        uint32_t previous = exchange.request.sequence;
        api.event = event;
        api.event_value = event_value;
        if (fenestra_module_entry(&api.base) != 0) {
            check(0, "module entry returns zero");
            memset(&failed, 0, sizeof(failed));
            return failed;
        }
        if (exchange.request.sequence != previous) {
            FxServiceRequest submitted = exchange.request;
            respond(&submitted);
            return submitted;
        }
    }
    check(0, "module submits bounded request");
    memset(&failed, 0, sizeof(failed));
    return failed;
}

static void expect_quiescent(uint32_t event, const char *name)
{
    uint32_t sequence = exchange.request.sequence;
    int ok = 1;
    for (uint32_t i = 0u; i < 3u; ++i) {
        api.event = event;
        api.event_value = 0u;
        if (fenestra_module_entry(&api.base) != 0) {
            ok = 0;
        }
    }
    check(ok && exchange.request.sequence == sequence, name);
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
           request->arg[1] == binding;
}

static void boot_ready_off(FxServiceRequest *out_last)
{
    FxServiceRequest r;
    reset_module();
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&r, FX_Z63_GATE_BINDING),
          "opens z63.gate v1 through FxModuleServices");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET),
          "queries feature 25 gate for APP_READY");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&r, FX_Z63_MENU_BINDING),
          "opens z63.menu v1 only after gate GET succeeds");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_REGISTER) &&
              last_register_id == FEATURE_ID,
          "registers catalog feature 25 on z63.menu");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_SHOW) &&
              last_menu_visible == 1u,
          "shows the registered menu row");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET),
          "returns to gate polling while default-off");
    if (out_last) {
        *out_last = r;
    }
}

static void boot_on_to_gate_poll(void)
{
    FxServiceRequest r;
    reset_module();
    gate_state = 1u;
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&r, FX_Z63_GATE_BINDING), "on: opens z63.gate v1");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET), "on: reads gate 25");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&r, FX_Z63_MENU_BINDING), "on: opens z63.menu v1");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_REGISTER), "on: registers row");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_SHOW), "on: shows row");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET), "on: polls gate");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&r, FX_Z63_PIXEL_SHIFT_BINDING),
          "enabled gate opens camera.photo.pixel_shift v1");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_STATUS),
          "enabled gate reads 36-byte Pixel-shift status");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_event == FX_INPUT_CHANGE &&
              last_dispatch_value ==
                  expect_menu(4u, 0u, 8u, 0u, 1u, 0u, 0u),
          "dispatches policy-derived group/frame/selection state");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET),
          "returns to gate polling after dispatch");
}

static void test_arguments_and_retries(void)
{
    FxServiceRequest r;
    check(fenestra_module_entry(NULL) == (int)FX_ARGUMENT,
          "rejects NULL services");
    memset(&api, 0, sizeof(api));
    check(fenestra_module_entry(&api.base) == (int)FX_ARGUMENT,
          "rejects invalid base ABI");
    memset(&api, 0, sizeof(api));
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.exchange = &exchange;
    check(fenestra_module_entry(&api.base) == (int)FX_CAPABILITY &&
              exchange.request.sequence == 0u,
          "rejects missing menu/binding SDK capabilities without requests");

    reset_module();
    fail_gate_open = 1u;
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&r, FX_Z63_GATE_BINDING),
          "first request is async z63.gate open");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&r, FX_Z63_GATE_BINDING) &&
              gate_get_calls == 0u && menu_open_calls == 0u &&
              pixel_open_calls == 0u,
          "open refusal is not treated as APP_READY");
    fail_gate_open = 0u;
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&r, FX_Z63_GATE_BINDING),
          "retries z63.gate open after refusal");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET),
          "queries gate before menu or pixel service");
    check(pixel_open_calls == 0u && card_io_calls == 0u,
          "no pixel binding or card I/O before APP_READY");
}

static void test_default_off(void)
{
    FxServiceRequest r;
    boot_ready_off(&r);
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET),
          "default-off keeps polling gate");
    check(pixel_open_calls == 0u && pixel_status_calls == 0u &&
              pixel_cycle_calls == 0u && pixel_clear_calls == 0u &&
              pixel_toggle_calls == 0u && menu_dispatch_calls == 0u &&
              gate_set_calls == 0u && card_io_calls == 0u,
          "default-off performs no pixel service call, dispatch or card I/O");
    r = next_request(FX_EVENT_ACTION, 16u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET),
          "actions while default-off are ignored");
    check(pixel_open_calls == 0u && pixel_toggle_calls == 0u,
          "default-off never toggles frames");
}

static void test_enable_and_disable(void)
{
    FxServiceRequest r;
    boot_on_to_gate_poll();
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_STATUS),
          "enabled loop polls status");
    gate_state = 0u;
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET),
          "enabled loop polls gate 25");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_close(&r, PIXEL_TOKEN) && pixel_close_calls == 1u,
          "gate off closes the pixel service binding");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_value == expect_menu(4u, 0u, 0u, 0u, 0u, 0u, 0u),
          "gate off dispatches the stock menu state");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET),
          "gate off stops status polling without card I/O");
    check(pixel_status_calls == 2u,
          "no status poll occurs while gate remains off");
    check(pixel_cycle_calls == 0u && pixel_clear_calls == 0u &&
              pixel_toggle_calls == 0u && gate_set_calls == 0u &&
              card_io_calls == 0u,
          "observing disable performs no policy write or card I/O");
}

static void test_actions(void)
{
    FxServiceRequest r;
    boot_on_to_gate_poll();

    r = next_request(FX_EVENT_ACTION, 1u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_STATUS),
          "cycle action refreshes status before policy decision");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_CYCLE_SIZE),
          "cycle action calls CYCLE_SIZE after policy approval");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_STATUS),
          "cycle action verifies the new group via STATUS");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_value ==
                  expect_menu(8u, 0u, 8u, 0u, 1u, 0u, 0u),
          "cycle action dispatches the new 8-frame group");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET),
          "cycle transaction settles back to gate polling");

    r = next_request(FX_EVENT_ACTION, 16u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_STATUS),
          "toggle action refreshes status");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_TOGGLE) &&
              last_toggle_index == 0u,
          "toggle action maps event 16 to frame index 0");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_STATUS),
          "toggle action verifies selected count");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_value ==
                  expect_menu(8u, 1u, 8u, 0u, 1u, 0u, 0u),
          "toggle action dispatches one selected frame");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET),
          "toggle transaction settles back to gate polling");

    r = next_request(FX_EVENT_ACTION, 2u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_STATUS),
          "clear action refreshes status");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_CLEAR),
          "clear action calls CLEAR after policy approval");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_STATUS) &&
              count_bits(mock_mask) == 0u,
          "clear action verifies empty selection");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_value ==
                  expect_menu(8u, 0u, 8u, 0u, 1u, 0u, 0u),
          "clear action dispatches zero selected frames");
    r = next_request(FX_EVENT_TICK, 0u);
    (void)r;

    mock_busy = 1u;
    r = next_request(FX_EVENT_ACTION, 1u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_STATUS),
          "busy action still refreshes status");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_value ==
                  expect_menu(8u, 0u, 8u, 0u, 1u, 1u, 0u) &&
              pixel_cycle_calls == 1u,
          "busy status rejects edits and reports busy");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET),
          "busy rejection settles back to gate polling");
    mock_busy = 0u;
}

static void test_service_errors(void)
{
    FxServiceRequest r;
    boot_on_to_gate_poll();
    fail_status = 1u;
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_STATUS),
          "error: submits status request");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_value == expect_menu(4u, 0u, 0u, 0u, 0u, 0u, 0u),
          "status capability error falls back to stock menu state");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET),
          "status error does not fault or write policy");
    fail_status = 0u;

    truncate_status = 1u;
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_STATUS),
          "truncated status request submitted after gate poll");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET),
          "truncated status is rejected without a menu write");
    truncate_status = 0u;

    invalid_status = 1u;
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_STATUS),
          "invalid status request submitted after gate poll");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET),
          "invalid group size fails closed to stock polling");
    invalid_status = 0u;

    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_STATUS),
          "recovered path refreshes status");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_DISPATCH),
          "recovered status republishes menu state");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET),
          "recovered dispatch settles to gate polling");

    fail_action = 1u;
    r = next_request(FX_EVENT_ACTION, 16u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_STATUS),
          "action refreshes status after recovery");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_TOGGLE),
          "action submitted after valid policy check");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_STATUS),
          "action service error triggers a resync status");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET),
          "action error returns to a safe stock path");
    check(mock_group == 4u && mock_mask == 0u,
          "failed action leaves selection unchanged");
    fail_action = 0u;
}

static void test_menu_errors(void)
{
    FxServiceRequest r;
    reset_module();
    gate_state = 1u;
    fail_menu_register = 1u;
    r = next_request(FX_EVENT_TICK, 0u);
    (void)r;
    r = next_request(FX_EVENT_TICK, 0u);
    (void)r;
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&r, FX_Z63_MENU_BINDING), "menu-error: opens menu");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_REGISTER),
          "menu-error: duplicate registration observed");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_SET) &&
              last_gate_set == 0u,
          "menu registration failure clears enabled gate fail-closed");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET) &&
              pixel_open_calls == 0u,
          "missing menu row never opens the pixel service");
    fail_menu_register = 0u;

    reset_module();
    gate_state = 1u;
    fail_menu_show_stale = 1u;
    r = next_request(FX_EVENT_TICK, 0u);
    (void)r;
    r = next_request(FX_EVENT_TICK, 0u);
    (void)r;
    r = next_request(FX_EVENT_TICK, 0u);
    (void)r;
    r = next_request(FX_EVENT_TICK, 0u);
    (void)r;
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_SHOW),
          "menu-error: first show uses opaque row handle");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_REGISTER),
          "stale menu show handle triggers re-registration");
}

static void test_merge_capability(void)
{
    FxServiceRequest r;
    boot_on_to_gate_poll();
    for (uint32_t i = 0u; i < 4u; ++i) {
        r = next_request(FX_EVENT_ACTION, 16u + i);
        check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_STATUS),
              "merge-setup: status before toggle");
        r = next_request(FX_EVENT_TICK, 0u);
        check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_TOGGLE),
              "merge-setup: toggle selected frame");
        r = next_request(FX_EVENT_TICK, 0u);
        check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_STATUS),
              "merge-setup: verify toggle");
        r = next_request(FX_EVENT_TICK, 0u);
        check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_DISPATCH),
              "merge-setup: dispatch updated selection");
        r = next_request(FX_EVENT_TICK, 0u);
        check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET),
              "merge-setup: return to gate poll");
    }
    check(mock_group == 4u && count_bits(mock_mask) == 4u,
          "merge-setup: full 4-frame group selected");
    r = next_request(FX_EVENT_ACTION, 3u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_STATUS),
          "merge preflight reads current status");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_value ==
                  expect_menu(4u, 4u, 8u, 0u, 1u, 0u, 1u << 30),
          "merge reports RUN capability gap without mutating selection");
    check(pixel_cycle_calls == 0u && pixel_clear_calls == 0u &&
              pixel_toggle_calls == 4u,
          "merge preflight makes no unexposed RUN or selection call");
    r = next_request(FX_EVENT_TICK, 0u);
    (void)r;
}

static void test_pixel_open_retry(void)
{
    FxServiceRequest r;
    reset_module();
    gate_state = 1u;
    fail_pixel_open = 1u;
    r = next_request(FX_EVENT_TICK, 0u);
    (void)r;
    r = next_request(FX_EVENT_TICK, 0u);
    (void)r;
    r = next_request(FX_EVENT_TICK, 0u);
    (void)r;
    r = next_request(FX_EVENT_TICK, 0u);
    (void)r;
    r = next_request(FX_EVENT_TICK, 0u);
    (void)r;
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET),
          "pixel-open: polls enabled gate");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&r, FX_Z63_PIXEL_SHIFT_BINDING) &&
              pixel_open_calls == 1u,
          "pixel-open: attempts service only after enabled gate");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET) &&
              pixel_status_calls == 0u,
          "pixel-open refusal stays stock without status polling");
    fail_pixel_open = 0u;
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&r, FX_Z63_PIXEL_SHIFT_BINDING) &&
              pixel_open_calls == 2u,
          "pixel-open retries on a later enabled poll");
}

static void test_dispatch_stale(void)
{
    FxServiceRequest r;
    reset_module();
    gate_state = 1u;
    fail_menu_dispatch_stale = 1u;
    r = next_request(FX_EVENT_TICK, 0u);
    (void)r;
    r = next_request(FX_EVENT_TICK, 0u);
    (void)r;
    r = next_request(FX_EVENT_TICK, 0u);
    (void)r;
    r = next_request(FX_EVENT_TICK, 0u);
    (void)r;
    r = next_request(FX_EVENT_TICK, 0u);
    (void)r;
    r = next_request(FX_EVENT_TICK, 0u);
    (void)r;
    r = next_request(FX_EVENT_TICK, 0u);
    (void)r;
    r = next_request(FX_EVENT_TICK, 0u);
    (void)r;
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_DISPATCH),
          "dispatch-stale: first status dispatch uses row handle");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_REGISTER),
          "stale dispatch handle triggers menu re-registration");
}

static void test_stop_restores_stock(void)
{
    FxServiceRequest r;
    boot_on_to_gate_poll();
    r = next_request(FX_EVENT_ACTION, 1u);
    (void)r;
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_CYCLE_SIZE),
          "stop-setup: cycles to 8 frames");
    r = next_request(FX_EVENT_TICK, 0u);
    (void)r;
    r = next_request(FX_EVENT_TICK, 0u);
    (void)r;
    r = next_request(FX_EVENT_TICK, 0u);
    (void)r;
    for (uint32_t i = 0u; i < 2u; ++i) {
        r = next_request(FX_EVENT_ACTION, 16u + i);
        (void)r;
        r = next_request(FX_EVENT_TICK, 0u);
        (void)r;
        r = next_request(FX_EVENT_TICK, 0u);
        (void)r;
        r = next_request(FX_EVENT_TICK, 0u);
        (void)r;
        r = next_request(FX_EVENT_TICK, 0u);
        (void)r;
    }
    check(mock_group == 8u && count_bits(mock_mask) == 2u,
          "stop-setup: non-stock group and selection applied");

    r = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_CYCLE_SIZE),
          "unload starts restoring group size");
    for (uint32_t i = 0u; i < 2u; ++i) {
        r = next_request(FX_EVENT_STOP, 0u);
        check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_CYCLE_SIZE),
              "unload cycles group back toward 4");
    }
    r = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_CLEAR),
          "unload clears frame selection");
    r = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_SET) &&
              last_gate_set == 0u,
          "unload clears feature gate after restoring selection");
    r = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_PERSIST) &&
              card_io_calls == 1u,
          "unload persists disable only after APP_READY and gate clear");
    r = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_value == expect_menu(4u, 0u, 0u, 0u, 0u, 0u, 0u),
          "unload dispatches stock menu state");
    r = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_SHOW) &&
              last_menu_visible == 0u,
          "unload hides the registered row");
    r = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_UNREGISTER),
          "unload unregisters the row");
    r = next_request(FX_EVENT_STOP, 0u);
    check(is_close(&r, PIXEL_TOKEN), "unload closes pixel binding");
    r = next_request(FX_EVENT_STOP, 0u);
    check(is_close(&r, GATE_TOKEN), "unload closes gate binding");
    r = next_request(FX_EVENT_STOP, 0u);
    check(is_close(&r, MENU_TOKEN), "unload closes menu binding");
    expect_quiescent(FX_EVENT_STOP, "unload quiesces without further requests");
    check(mock_group == 4u && mock_mask == 0u && gate_state == 0u &&
              !row_in_use,
          "unload leaves stock group, clear selection, closed gate and row");
}

static void test_stop_while_off(void)
{
    FxServiceRequest r;
    boot_ready_off(NULL);
    r = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_SHOW) &&
              last_menu_visible == 0u,
          "off unload hides menu without gate or pixel writes");
    r = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_UNREGISTER),
          "off unload unregisters menu row");
    r = next_request(FX_EVENT_STOP, 0u);
    check(is_close(&r, GATE_TOKEN), "off unload closes gate binding");
    r = next_request(FX_EVENT_STOP, 0u);
    check(is_close(&r, MENU_TOKEN), "off unload closes menu binding");
    expect_quiescent(FX_EVENT_STOP, "off unload quiesces");
    check(pixel_open_calls == 0u && pixel_status_calls == 0u &&
              gate_set_calls == 0u && card_io_calls == 0u,
          "off unload performs no pixel call, gate write or card I/O");
}

int main(void)
{
    test_arguments_and_retries();
    test_default_off();
    test_enable_and_disable();
    test_actions();
    test_service_errors();
    test_menu_errors();
    test_merge_capability();
    test_pixel_open_retry();
    test_dispatch_stale();
    test_stop_restores_stock();
    test_stop_while_off();
    check(checks > 0u && failures == 0u, "all contract checks passed");
    printf("SUMMARY %u/%u passed\n", checks - failures, checks);
    return failures == 0u ? 0 : 1;
}
