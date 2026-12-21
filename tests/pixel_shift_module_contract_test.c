#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "pixel_shift_menu.h"
#include "pixel_shift_policy.h"

#include <stdio.h>
#include <string.h>

#define GATE_TOKEN UINT64_C(0x1111)
#define PIXEL_TOKEN UINT64_C(0x2222)
#define MENU_TOKEN UINT64_C(0x3333)
#define ROW_TOKEN UINT32_C(0x4444)
#define FEATURE_ID 25u
#define SCAN_FRAMES 8u

extern int fenestra_module_entry(const FxModuleServices *);

static FxServiceModule api;
static FxServiceExchange exchange;
static uint32_t generation = 1u;

static uint32_t gate_state;
static uint32_t row_in_use;
static uint32_t fail_gate_open, fail_pixel_open, fail_menu_open;
static uint32_t fail_menu_register, fail_menu_show_stale;
static uint32_t fail_menu_dispatch_stale, fail_status, truncate_status;
static uint32_t gate_get_calls, gate_set_calls, gate_persist_calls;
static uint32_t card_io_calls, pixel_open_calls, pixel_close_calls;
static uint32_t pixel_status_calls, scan_begin_calls, scan_next_calls;
static uint32_t scan_end_calls, select_calls, run_calls, step_calls, cancel_calls;
static uint32_t runner_present, mock_scan_cursor, mock_scan_active;
static uint32_t mock_busy, mock_run_active, mock_merge_state;
static uint32_t mock_last_result, mock_progress, mock_completion_sequence;
static uint32_t selected_count, selected_indices[PXS_MAX_FRAMES];
static uint32_t menu_open_calls, menu_register_calls, menu_show_calls;
static uint32_t menu_unregister_calls, menu_dispatch_calls;
static uint32_t last_gate_set, last_menu_visible, last_register_id;
static uint32_t last_dispatch_event, last_dispatch_value;
static uint32_t checks, failures;

static const char *const scan_names[SCAN_FRAMES] = {
    "B.NEF", "A.NEF", "D.NEF", "C.NEF", "F.NEF", "E.NEF", "H.NEF", "G.NEF"
};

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
    ++generation;
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.owner = 17u;
    api.generation = generation;
    api.capabilities = FX_SDK_CAPS;
    api.exchange = &exchange;
    gate_state = 0u;
    row_in_use = 0u;
    fail_gate_open = fail_pixel_open = fail_menu_open = 0u;
    fail_menu_register = fail_menu_show_stale = 0u;
    fail_menu_dispatch_stale = fail_status = truncate_status = 0u;
    gate_get_calls = gate_set_calls = gate_persist_calls = 0u;
    card_io_calls = pixel_open_calls = pixel_close_calls = 0u;
    pixel_status_calls = scan_begin_calls = scan_next_calls = 0u;
    scan_end_calls = select_calls = run_calls = step_calls = cancel_calls = 0u;
    runner_present = 0u;
    mock_scan_cursor = mock_scan_active = 0u;
    mock_busy = mock_run_active = mock_merge_state = 0u;
    mock_last_result = mock_progress = mock_completion_sequence = 0u;
    selected_count = 0u;
    memset(selected_indices, 0, sizeof(selected_indices));
    menu_open_calls = menu_register_calls = menu_show_calls = 0u;
    menu_unregister_calls = menu_dispatch_calls = 0u;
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
    if (data && bytes)
        memcpy(exchange.reply.data, data, bytes);
}

static void fill_status(FxZ63PixelShiftStatus *status)
{
    memset(status, 0, sizeof(*status));
    status->busy = mock_busy;
    status->merge_state = mock_merge_state;
    status->last_result = mock_last_result;
    status->progress_staged = mock_progress;
    status->progress_total = mock_run_active || mock_progress ? 800u : 0u;
    status->completion_sequence = mock_completion_sequence;
    status->runner_present = runner_present;
    status->scan_active = mock_scan_active;
}

static void respond_gate(const FxServiceRequest *request)
{
    uint32_t op = (uint32_t)request->arg[2];
    if (op == FX_Z63_GATE_PERSIST) {
        ++gate_persist_calls;
        ++card_io_calls;
        send_reply(request->bytes ? FX_ARGUMENT : FX_OK, 0u, 0, 0u);
        return;
    }
    FxZ63GateRequest gate_request;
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
        if (gate_request.value != 0u)
            send_reply(FX_ARGUMENT, 0u, 0, 0u);
        else
            send_reply(FX_OK, gate_state, 0, 0u);
    } else if (op == FX_Z63_GATE_SET) {
        ++gate_set_calls;
        last_gate_set = gate_request.value;
        if (gate_request.value > 1u) {
            send_reply(FX_ARGUMENT, 0u, 0, 0u);
            return;
        }
        gate_state = gate_request.value;
        if (!gate_state) {
            selected_count = 0u;
            mock_scan_cursor = mock_scan_active = 0u;
            mock_busy = mock_run_active = mock_merge_state = 0u;
            mock_last_result = mock_progress = 0u;
            runner_present = 0u;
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
        ++pixel_status_calls;
        if (request->bytes || fail_status) {
            send_reply(request->bytes ? FX_ARGUMENT : FX_CAPABILITY,
                       0u, 0, 0u);
            return;
        }
        FxZ63PixelShiftStatus status;
        fill_status(&status);
        send_reply(FX_OK, 0u, &status,
                   truncate_status ? 20u : (uint32_t)sizeof(status));
        return;
    }
    if (op == FX_Z63_PIXEL_SHIFT_SCAN_BEGIN) {
        ++scan_begin_calls;
        if (request->bytes) {
            send_reply(FX_ARGUMENT, 0u, 0, 0u);
            return;
        }
        mock_scan_cursor = 0u;
        mock_scan_active = 1u;
        selected_count = 0u;
        const FxZ63PixelShiftScanBegin begin = {0u, 0u};
        send_reply(FX_OK, 0u, &begin, (uint32_t)sizeof(begin));
        return;
    }
    if (op == FX_Z63_PIXEL_SHIFT_SCAN_NEXT) {
        ++scan_next_calls;
        FxZ63PixelShiftScanNext next;
        if (request->bytes != (uint32_t)sizeof(next)) {
            send_reply(FX_ARGUMENT, 0u, 0, 0u);
            return;
        }
        memcpy(&next, request->data, sizeof(next));
        if (next.reserved || !next.max_entries || next.max_entries > 32u) {
            send_reply(FX_ARGUMENT, 0u, 0, 0u);
            return;
        }
        FxZ63PixelShiftScanEntry entry;
        memset(&entry, 0, sizeof(entry));
        entry.index = UINT32_MAX;
        entry.count = mock_scan_cursor;
        if (mock_scan_cursor < SCAN_FRAMES) {
            entry.has_entry = 1u;
            entry.index = mock_scan_cursor;
            entry.count = mock_scan_cursor + 1u;
            entry.bytes_low = 1000u + mock_scan_cursor;
            const char *name = scan_names[mock_scan_cursor];
            uint32_t length = 0u;
            while (name[length])
                ++length;
            memcpy(entry.path, "A:\\DCIM\\", 8u);
            memcpy(entry.path + 8u, name, length + 1u);
            ++mock_scan_cursor;
        }
        entry.done = mock_scan_cursor >= SCAN_FRAMES ? 1u : 0u;
        mock_scan_active = entry.done ? 0u : 1u;
        send_reply(FX_OK, 0u, &entry, (uint32_t)sizeof(entry));
        return;
    }
    if (op == FX_Z63_PIXEL_SHIFT_SCAN_END) {
        ++scan_end_calls;
        mock_scan_active = 0u;
        send_reply(request->bytes ? FX_ARGUMENT : FX_OK, 0u, 0, 0u);
        return;
    }
    if (op == FX_Z63_PIXEL_SHIFT_SELECT) {
        ++select_calls;
        FxZ63PixelShiftSelection selection;
        if (request->bytes != (uint32_t)sizeof(selection)) {
            send_reply(FX_ARGUMENT, 0u, 0, 0u);
            return;
        }
        memcpy(&selection, request->data, sizeof(selection));
        if (selection.reserved || selection.count > SCAN_FRAMES) {
            send_reply(FX_ARGUMENT, 0u, 0, 0u);
            return;
        }
        selected_count = selection.count;
        for (uint32_t i = 0u; i < selection.count; ++i)
            selected_indices[i] = selection.scan_index[i];
        send_reply(FX_OK, 0u, 0, 0u);
        return;
    }
    if (op == FX_Z63_PIXEL_SHIFT_RUN) {
        ++run_calls;
        if (request->bytes) {
            send_reply(FX_ARGUMENT, 0u, 0, 0u);
        } else if (mock_run_active) {
            send_reply(FX_BUSY, 0u, 0, 0u);
        } else if (!selected_count) {
            send_reply(FX_STATE, 0u, 0, 0u);
        } else if (!runner_present) {
            send_reply(FX_CAPABILITY, 0u, 0, 0u);
        } else {
            mock_run_active = 1u;
            mock_busy = 1u;
            mock_merge_state = FX_Z63_PIXEL_SHIFT_RUNNING;
            mock_last_result = 0u;
            mock_progress = 0u;
            step_calls = 0u;
            FxZ63PixelShiftStatus status;
            fill_status(&status);
            send_reply(FX_OK, 0u, &status, (uint32_t)sizeof(status));
        }
        return;
    }
    if (op == FX_Z63_PIXEL_SHIFT_STEP) {
        if (request->bytes) {
            send_reply(FX_ARGUMENT, 0u, 0, 0u);
            return;
        }
        if (!mock_run_active) {
            send_reply(FX_STATE, 0u, 0, 0u);
            return;
        }
        ++step_calls;
        mock_progress = step_calls * 200u;
        if (step_calls >= 3u) {
            mock_run_active = 0u;
            mock_busy = 0u;
            mock_merge_state = FX_Z63_PIXEL_SHIFT_DONE;
            mock_last_result = 0u;
            ++mock_completion_sequence;
        }
        FxZ63PixelShiftStatus status;
        fill_status(&status);
        send_reply(FX_OK, 0u, &status, (uint32_t)sizeof(status));
        return;
    }
    if (op == FX_Z63_PIXEL_SHIFT_CANCEL) {
        ++cancel_calls;
        if (!request->bytes && mock_run_active) {
            mock_run_active = 0u;
            mock_busy = 0u;
            mock_merge_state = FX_Z63_PIXEL_SHIFT_CANCELLED;
            mock_last_result = (uint32_t)FX_INTERRUPTED;
            ++mock_completion_sequence;
        }
        FxZ63PixelShiftStatus status;
        fill_status(&status);
        send_reply(FX_OK, 0u, &status, (uint32_t)sizeof(status));
        return;
    }
    send_reply(FX_ARGUMENT, 0u, 0, 0u);
}

static void respond_menu(const FxServiceRequest *request)
{
    uint32_t op = (uint32_t)request->arg[2];
    if (op == FX_Z63_MENU_REGISTER) {
        ++menu_register_calls;
        FxZ63MenuRegister register_request;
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
        ++menu_show_calls;
        FxZ63MenuShow show_request;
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
        ++menu_unregister_calls;
        FxZ63MenuHandle handle_request;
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
        ++menu_dispatch_calls;
        FxZ63MenuDispatch dispatch_request;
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
            if (request->arg[1] != FX_Z63_GATE_VERSION)
                send_reply(FX_ARGUMENT, 0u, 0, 0u);
            else if (fail_gate_open)
                send_reply(FX_CAPABILITY, 0u, 0, 0u);
            else
                send_reply(FX_OK, GATE_TOKEN, 0, 0u);
        } else if (text_eq((const char *)request->data,
                           FX_Z63_PIXEL_SHIFT_BINDING)) {
            ++pixel_open_calls;
            if (request->arg[1] != FX_Z63_PIXEL_SHIFT_VERSION)
                send_reply(FX_ARGUMENT, 0u, 0, 0u);
            else if (!gate_state || fail_pixel_open)
                send_reply(FX_CAPABILITY, 0u, 0, 0u);
            else
                send_reply(FX_OK, PIXEL_TOKEN, 0, 0u);
        } else if (text_eq((const char *)request->data,
                           FX_Z63_MENU_BINDING)) {
            ++menu_open_calls;
            if (request->arg[1] != FX_Z63_MENU_VERSION)
                send_reply(FX_ARGUMENT, 0u, 0, 0u);
            else if (fail_menu_open)
                send_reply(FX_CAPABILITY, 0u, 0, 0u);
            else
                send_reply(FX_OK, MENU_TOKEN, 0, 0u);
        } else {
            send_reply(FX_CAPABILITY, 0u, 0, 0u);
        }
        return;
    }
    if (request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_CLOSE) {
        if (request->arg[1] == PIXEL_TOKEN)
            ++pixel_close_calls;
        send_reply(FX_OK, 0u, 0, 0u);
        return;
    }
    if (request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_CALL) {
        if (request->arg[1] == GATE_TOKEN)
            respond_gate(request);
        else if (request->arg[1] == PIXEL_TOKEN)
            respond_pixel(request);
        else if (request->arg[1] == MENU_TOKEN)
            respond_menu(request);
        else
            send_reply(FX_ARGUMENT, 0u, 0, 0u);
        return;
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

static void expect_quiescent(const char *name)
{
    uint32_t sequence = exchange.request.sequence;
    int ok = 1;
    for (uint32_t i = 0u; i < 3u; ++i) {
        api.event = FX_EVENT_STOP;
        api.event_value = 0u;
        if (fenestra_module_entry(&api.base) != 0)
            ok = 0;
    }
    check(ok && exchange.request.sequence == sequence, name);
}

static int is_open_version(const FxServiceRequest *request, const char *name,
                           uint64_t version)
{
    return request->operation == FX_S_PLATFORM &&
           request->arg[0] == FX_BIND_OPEN && request->arg[1] == version &&
           request->bytes == 64u &&
           text_eq((const char *)request->data, name);
}

static int is_open(const FxServiceRequest *request, const char *name)
{
    return is_open_version(request, name, 1u);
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

static void boot_ready_off(void)
{
    reset_module();
    FxServiceRequest r;
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&r, FX_Z63_GATE_BINDING), "opens z63.gate v1");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET), "queries gate 25");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&r, FX_Z63_MENU_BINDING), "opens z63.menu after gate");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_REGISTER) &&
              last_register_id == FEATURE_ID, "registers menu row 25");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_SHOW) &&
              last_menu_visible == 1u, "shows menu row");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET),
          "returns to gate polling while off");
}

static void boot_on_to_gate_poll(void)
{
    reset_module();
    gate_state = 1u;
    FxServiceRequest r;
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&r, FX_Z63_GATE_BINDING), "on: opens gate");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET), "on: reads gate");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_open(&r, FX_Z63_MENU_BINDING), "on: opens menu");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_REGISTER), "on: registers row");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_SHOW), "on: shows row");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET), "on: polls gate again");
}

static void finish_boot_scan(void)
{
    FxServiceRequest r;
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_open_version(&r, FX_Z63_PIXEL_SHIFT_BINDING,
                          FX_Z63_PIXEL_SHIFT_VERSION),
          "opens pixel_shift v2 only after enabled gate");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_SCAN_BEGIN),
          "starts paced directory scan");
    for (uint32_t i = 0u; i < SCAN_FRAMES; ++i) {
        r = next_request(FX_EVENT_TICK, 0u);
        check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_SCAN_NEXT),
              "requests one bounded scan page");
    }
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_STATUS),
          "reads execution status after scan");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_event == FX_INPUT_CHANGE &&
              last_dispatch_value == expect_menu(4u, 0u, 8u, 0u, 1u, 0u, 0u),
          "dispatches policy-derived initial menu state");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET),
          "returns to gate polling");
}

static void test_default_off(void)
{
    boot_ready_off();
    FxServiceRequest r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET),
          "default-off keeps polling gate");
    check(pixel_open_calls == 0u && pixel_status_calls == 0u &&
              scan_begin_calls == 0u && select_calls == 0u &&
              run_calls == 0u && card_io_calls == 0u,
          "default-off never opens pixel service or writes card");
    r = next_request(FX_EVENT_ACTION, 16u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET) &&
              select_calls == 0u, "default-off ignores frame actions");
}

static void test_scan_select_and_merge(void)
{
    boot_on_to_gate_poll();
    finish_boot_scan();
    FxServiceRequest r;

    r = next_request(FX_EVENT_ACTION, 1u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_STATUS),
          "cycle refreshes status before policy decision");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_SELECT) &&
              selected_count == 0u,
          "cycle 4 to 8 clears the Port selection");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_value == expect_menu(8u, 0u, 8u, 0u, 1u, 0u, 0u),
          "cycle dispatches 8-frame group");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET), "cycle settles to gate");

    for (uint32_t i = 0u; i < SCAN_FRAMES; ++i) {
        r = next_request(FX_EVENT_ACTION, 16u + i);
        check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_STATUS),
              "toggle refreshes status");
        r = next_request(FX_EVENT_TICK, 0u);
        check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_SELECT),
              "toggle sends selected sorted scan indices");
        r = next_request(FX_EVENT_TICK, 0u);
        check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_DISPATCH),
              "toggle dispatches selected count");
        r = next_request(FX_EVENT_TICK, 0u);
        check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET),
              "toggle settles to gate");
    }
    check(selected_count == 8u && selected_indices[0] == 1u &&
              selected_indices[1] == 0u && selected_indices[2] == 3u &&
              selected_indices[3] == 2u && selected_indices[4] == 5u &&
              selected_indices[5] == 4u && selected_indices[6] == 7u &&
              selected_indices[7] == 6u,
          "WLM sorts frames while Port receives original scan indices");
    check(last_dispatch_value ==
              expect_menu(8u, 8u, 8u, 0u, 1u, 0u, 0u),
          "full selection dispatches selected=8");

    r = next_request(FX_EVENT_ACTION, 3u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_STATUS),
          "merge preflight refreshes status");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              (last_dispatch_value & PXM_MENU_MERGE_UNSUPPORTED) != 0u &&
              run_calls == 0u,
          "missing runner reports capability without RUN");
    r = next_request(FX_EVENT_TICK, 0u);
    (void)r;

    runner_present = 1u;
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_STATUS),
          "next poll observes runner present");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_value == expect_menu(8u, 8u, 8u, 0u, 1u, 0u, 0u),
          "status refresh clears the stale unsupported flag");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET),
          "status refresh returns to gate polling");
    r = next_request(FX_EVENT_ACTION, 3u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_STATUS),
          "merge refreshes status with runner available");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_RUN) &&
              selected_count == 8u && run_calls == 1u,
          "merge invokes bounded RUN after policy approval");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              (last_dispatch_value & (1u << 29)) != 0u,
          "RUN dispatch reports busy menu state");
    for (uint32_t i = 0u; i < 3u; ++i) {
        r = next_request(FX_EVENT_TICK, 0u);
        check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_STEP) &&
                  step_calls == i + 1u,
              "merge executes one bounded STEP per service call");
    }
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_value == expect_menu(8u, 8u, 8u, 2u, 1u, 0u, 0u),
          "completion sequence publishes DONE menu state");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET),
          "merge completion returns to gate polling");
    check(mock_completion_sequence == 1u,
          "completion notification carries a monotonic sequence");

    r = next_request(FX_EVENT_ACTION, 4u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_STATUS),
          "rescan action refreshes status");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_value == pxm_stock(),
          "rescan clears local menu state fail-closed");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_SCAN_BEGIN) &&
              scan_begin_calls == 2u, "rescan starts a fresh bounded scan");
}

static void test_errors_and_disable(void)
{
    boot_on_to_gate_poll();
    finish_boot_scan();
    FxServiceRequest r;
    fail_status = 1u;
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_STATUS),
          "error test refreshes status");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_value == expect_menu(4u, 0u, 0u, 0u, 0u, 0u, 0u),
          "status capability error falls back to stock menu");
    fail_status = 0u;
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET),
          "status error returns to gate polling");

    gate_state = 0u;
    r = next_request(FX_EVENT_TICK, 0u);
    (void)r;
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_GET),
          "disable is observed on gate poll");
    r = next_request(FX_EVENT_TICK, 0u);
    check(is_close(&r, PIXEL_TOKEN) && pixel_close_calls == 1u,
          "gate off closes pixel binding without card I/O");
    check(gate_set_calls == 0u && card_io_calls == 0u,
          "observing disable performs no policy write");
}

static void test_stop_restores_stock(void)
{
    boot_on_to_gate_poll();
    finish_boot_scan();
    FxServiceRequest r;
    r = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_SCAN_END) &&
              scan_end_calls == 1u, "unload ends an uncompleted scan cursor");
    r = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&r, PIXEL_TOKEN, FX_Z63_PIXEL_SHIFT_SELECT) &&
              selected_count == 0u, "unload clears Port selection");
    r = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_SET) && last_gate_set == 0u,
          "unload clears feature gate");
    r = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&r, GATE_TOKEN, FX_Z63_GATE_PERSIST) &&
              card_io_calls == 1u, "unload persists only after gate clear");
    r = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_value == pxm_stock(),
          "unload dispatches stock menu state");
    r = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_SHOW) &&
              last_menu_visible == 0u, "unload hides the row");
    r = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_UNREGISTER),
          "unload unregisters the row");
    r = next_request(FX_EVENT_STOP, 0u);
    check(is_close(&r, PIXEL_TOKEN), "unload closes pixel binding");
    r = next_request(FX_EVENT_STOP, 0u);
    check(is_close(&r, GATE_TOKEN), "unload closes gate binding");
    r = next_request(FX_EVENT_STOP, 0u);
    check(is_close(&r, MENU_TOKEN), "unload closes menu binding");
    expect_quiescent("unload quiesces without further requests");
    check(selected_count == 0u && gate_state == 0u && !row_in_use,
          "unload leaves clear selection, closed gate and row");
}

static void test_stop_while_off(void)
{
    boot_ready_off();
    FxServiceRequest r = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_SHOW) &&
              last_menu_visible == 0u, "off unload hides menu");
    r = next_request(FX_EVENT_STOP, 0u);
    check(is_call(&r, MENU_TOKEN, FX_Z63_MENU_UNREGISTER),
          "off unload unregisters menu");
    r = next_request(FX_EVENT_STOP, 0u);
    check(is_close(&r, GATE_TOKEN), "off unload closes gate");
    r = next_request(FX_EVENT_STOP, 0u);
    check(is_close(&r, MENU_TOKEN), "off unload closes menu");
    expect_quiescent("off unload quiesces");
    check(pixel_open_calls == 0u && gate_set_calls == 0u &&
              card_io_calls == 0u,
          "off unload performs no pixel call, gate write or card I/O");
}

int main(void)
{
    check(fenestra_module_entry(NULL) == (int)FX_ARGUMENT,
          "rejects NULL services");
    test_default_off();
    test_scan_select_and_merge();
    test_errors_and_disable();
    test_stop_restores_stock();
    test_stop_while_off();
    check(checks > 0u && failures == 0u, "all contract checks passed");
    printf("SUMMARY %u/%u passed\n", checks - failures, checks);
    return failures == 0u ? 0 : 1;
}
