#include "fenestra_sdk.h"
#include "fenestra_services.h"
#include "fenestra_z63_sdk.h"
#include "photo_enhance_policy.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEST_FEATURE_ID 26u
#define TOKEN_GATE UINT64_C(0x6101)
#define TOKEN_MENU UINT64_C(0x6102)
#define TOKEN_PHOTO UINT64_C(0x6103)
#define MENU_HANDLE UINT32_C(0x7101)

enum {
    EV_OPEN_GATE = 1,
    EV_OPEN_GATE_FAIL,
    EV_OPEN_MENU,
    EV_OPEN_PHOTO,
    EV_GATE_GET,
    EV_GATE_ZERO,
    EV_MENU_REGISTER,
    EV_MENU_REGISTER_DUP,
    EV_MENU_SHOW,
    EV_MENU_HIDE,
    EV_MENU_DISPATCH,
    EV_MENU_DISPATCH_STALE,
    EV_MENU_UNREGISTER,
    EV_MENU_CLOSE,
    EV_PHOTO_STATUS,
    EV_PHOTO_STATUS_BAD,
    EV_PHOTO_SELECT_FLICKER,
    EV_PHOTO_SELECT_DARK,
    EV_PHOTO_SELECT_FAIL,
    EV_PHOTO_RESTORE,
    EV_PHOTO_RESTORE_FAIL,
    EV_PHOTO_CLOSE,
    EV_GATE_CLOSE,
};

static int checks_run;

static void check(int condition, const char *expression, int line)
{
    ++checks_run;
    if (!condition) {
        fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        _Exit(1);
    }
}

#define CHECK(condition) check((condition) != 0, #condition, __LINE__)

static FxServiceModule api;
static FxServiceExchange exchange;
static uint32_t generation = 9u;
static uint32_t last_sequence;
static int app_ready;
static int gate_feature_on;
static int menu_allowed;
static int flicker_level;
static int dark_level;
static int corrupt_status;
static int status_failure;
static int fail_select;
static int fail_dispatch_stale;
static int fail_register_duplicate;
static int restore_busy_left;
static int restore_capability;
static uint32_t photo_open_count;
static uint32_t photo_close_count;
static uint32_t restore_count;
static uint32_t fail_select_count;
static uint32_t last_select_level;
static uint32_t last_dispatch_event;
static uint32_t last_dispatch_value;
static uint32_t menu_register_count;
static uint32_t menu_show_count;
static uint32_t menu_hide_count;
static uint32_t menu_unregister_count;

static uint32_t log_events[512];
static uint32_t log_count;

int fenestra_module_entry(const FxModuleServices *base);

static void log_event(uint32_t event)
{
    CHECK(log_count < (uint32_t)(sizeof(log_events) / sizeof(log_events[0])));
    log_events[log_count++] = event;
}

static void clear_log(void)
{
    log_count = 0u;
}

static uint32_t count_event(uint32_t event)
{
    uint32_t count = 0u;
    for (uint32_t i = 0u; i < log_count; ++i)
        if (log_events[i] == event) ++count;
    return count;
}

static uint32_t first_event(uint32_t event)
{
    for (uint32_t i = 0u; i < log_count; ++i)
        if (log_events[i] == event) return i;
    return UINT32_MAX;
}

static int has_event(uint32_t event)
{
    return first_event(event) != UINT32_MAX;
}

static int text_eq(const char *left, const char *right)
{
    while (*left && *left == *right) {
        ++left;
        ++right;
    }
    return *left == *right;
}

static void set_reply(const FxServiceRequest *request, FxResult result,
                      uint64_t value0, uint64_t value1, uint64_t value2)
{
    memset(&exchange.reply, 0, sizeof(exchange.reply));
    exchange.reply.sequence = request->sequence;
    exchange.reply.result = (uint32_t)result;
    exchange.reply.value[0] = value0;
    exchange.reply.value[1] = value1;
    exchange.reply.value[2] = value2;
}

static void set_status_reply(const FxServiceRequest *request)
{
    if (status_failure != 0) {
        log_event(EV_PHOTO_STATUS_BAD);
        set_reply(request, (FxResult)status_failure, 0u, 0u, 0u);
        return;
    }
    uint32_t fields[4] = {
        menu_allowed ? 1u : 0u,
        corrupt_status ? 3u : (uint32_t)flicker_level,
        corrupt_status ? 2u : (uint32_t)dark_level,
        corrupt_status ? 1u : 0u,
    };
    set_reply(request, FX_OK, 0u, 0u, 0u);
    if (!corrupt_status) {
        memcpy(exchange.reply.data, fields, sizeof(fields));
        exchange.reply.bytes = (uint32_t)sizeof(FxZ63PhotoEnhanceStatus);
        log_event(EV_PHOTO_STATUS);
    } else {
        uint32_t bytes[4] = {1u, 3u, 2u, 0u};
        memcpy(exchange.reply.data, bytes, sizeof(bytes));
        exchange.reply.bytes = 12u;
        log_event(EV_PHOTO_STATUS_BAD);
    }
}

static void respond(const FxServiceRequest *request)
{
    CHECK(request->operation == (uint32_t)FX_S_PLATFORM);
    if (request->arg[0] == (uint64_t)FX_BIND_OPEN) {
        char name[65];
        memcpy(name, request->data, 64u);
        name[64] = '\0';
        CHECK(request->bytes == 64u && request->arg[2] == 0u &&
              request->arg[3] == 0u);
        if (!app_ready) {
            if (text_eq(name, FX_Z63_GATE_BINDING))
                log_event(EV_OPEN_GATE_FAIL);
            set_reply(request, FX_INTERRUPTED, 0u, 0u, 0u);
            return;
        }
        if (text_eq(name, FX_Z63_GATE_BINDING)) {
            log_event(EV_OPEN_GATE);
            set_reply(request, FX_OK, TOKEN_GATE,
                      (uint64_t)FX_BIND_DEVICE, (uint64_t)FX_CALL_DEVICE);
        } else if (text_eq(name, FX_Z63_MENU_BINDING)) {
            CHECK(request->arg[1] == FX_Z63_MENU_VERSION);
            log_event(EV_OPEN_MENU);
            set_reply(request, FX_OK, TOKEN_MENU,
                      (uint64_t)FX_BIND_DEVICE, (uint64_t)FX_CALL_DEVICE);
        } else if (text_eq(name, FX_Z63_PHOTO_ENHANCE_BINDING)) {
            CHECK(request->arg[1] == FX_Z63_PHOTO_ENHANCE_VERSION);
            if (!gate_feature_on) {
                set_reply(request, FX_CAPABILITY, 0u, 0u, 0u);
                return;
            }
            ++photo_open_count;
            log_event(EV_OPEN_PHOTO);
            set_reply(request, FX_OK, TOKEN_PHOTO,
                      (uint64_t)FX_BIND_DEVICE, (uint64_t)FX_CALL_DEVICE);
        } else {
            CHECK(0 && "unexpected binding name");
            set_reply(request, FX_CAPABILITY, 0u, 0u, 0u);
        }
        return;
    }
    if (request->arg[0] == (uint64_t)FX_BIND_CLOSE) {
        uint64_t token = request->arg[1];
        CHECK(request->bytes == 0u);
        if (token == TOKEN_PHOTO) {
            ++photo_close_count;
            log_event(EV_PHOTO_CLOSE);
        } else if (token == TOKEN_MENU) {
            log_event(EV_MENU_CLOSE);
        } else if (token == TOKEN_GATE) {
            log_event(EV_GATE_CLOSE);
        } else {
            CHECK(0 && "unknown close token");
        }
        set_reply(request, FX_OK, 0u, 0u, 0u);
        return;
    }
    CHECK(request->arg[0] == (uint64_t)FX_BIND_CALL);
    CHECK(request->arg[3] == 0u);
    if (request->arg[1] == TOKEN_GATE) {
        uint32_t command = (uint32_t)request->arg[2];
        CHECK(command == FX_Z63_GATE_GET);
        CHECK(request->bytes == (uint32_t)sizeof(FxZ63GateRequest));
        FxZ63GateRequest gate;
        memcpy(&gate, request->data, sizeof(gate));
        CHECK(gate.id_code == TEST_FEATURE_ID && gate.value == 0u);
        log_event(gate_feature_on ? EV_GATE_GET : EV_GATE_ZERO);
        set_reply(request, FX_OK, gate_feature_on ? 1u : 0u, 0u, 0u);
        return;
    }
    if (request->arg[1] == TOKEN_MENU) {
        uint32_t command = (uint32_t)request->arg[2];
        if (command == FX_Z63_MENU_REGISTER) {
            CHECK(request->bytes == (uint32_t)sizeof(FxZ63MenuRegister));
            FxZ63MenuRegister row;
            memcpy(&row, request->data, sizeof(row));
            CHECK(row.id_code == TEST_FEATURE_ID && row.reserved == 0u);
            ++menu_register_count;
            if (fail_register_duplicate) {
                log_event(EV_MENU_REGISTER_DUP);
                set_reply(request, FX_STATE, 0u, 0u, 0u);
            } else {
                log_event(EV_MENU_REGISTER);
                set_reply(request, FX_OK, MENU_HANDLE, 0u, 0u);
            }
            return;
        }
        if (command == FX_Z63_MENU_SHOW) {
            CHECK(request->bytes == (uint32_t)sizeof(FxZ63MenuShow));
            FxZ63MenuShow show;
            memcpy(&show, request->data, sizeof(show));
            CHECK(show.handle == MENU_HANDLE && show.visible <= 1u);
            if (show.visible) {
                ++menu_show_count;
                log_event(EV_MENU_SHOW);
            } else {
                ++menu_hide_count;
                log_event(EV_MENU_HIDE);
            }
            set_reply(request, FX_OK, 0u, 0u, 0u);
            return;
        }
        if (command == FX_Z63_MENU_DISPATCH) {
            CHECK(request->bytes == (uint32_t)sizeof(FxZ63MenuDispatch));
            FxZ63MenuDispatch dispatch;
            memcpy(&dispatch, request->data, sizeof(dispatch));
            CHECK(dispatch.handle == MENU_HANDLE && dispatch.reserved == 0u);
            last_dispatch_event = dispatch.event;
            last_dispatch_value = dispatch.value;
            if (fail_dispatch_stale) {
                log_event(EV_MENU_DISPATCH_STALE);
                set_reply(request, FX_STALE, 0u, 0u, 0u);
            } else {
                log_event(EV_MENU_DISPATCH);
                set_reply(request, FX_OK, 0u, 0u, 0u);
            }
            return;
        }
        if (command == FX_Z63_MENU_UNREGISTER) {
            CHECK(request->bytes == (uint32_t)sizeof(FxZ63MenuHandle));
            FxZ63MenuHandle handle;
            memcpy(&handle, request->data, sizeof(handle));
            CHECK(handle.handle == MENU_HANDLE && handle.reserved == 0u);
            ++menu_unregister_count;
            log_event(EV_MENU_UNREGISTER);
            set_reply(request, FX_OK, 0u, 0u, 0u);
            return;
        }
        CHECK(0 && "unexpected menu command");
        return;
    }
    if (request->arg[1] == TOKEN_PHOTO) {
        uint32_t command = (uint32_t)request->arg[2];
        if (!gate_feature_on &&
            command == (uint32_t)FX_Z63_PHOTO_ENHANCE_RESTORE) {
            CHECK(request->bytes == 0u);
            ++restore_count;
            log_event(EV_PHOTO_RESTORE_FAIL);
            set_reply(request, FX_CAPABILITY, 0u, 0u, 0u);
            return;
        }
        if (!gate_feature_on) {
            set_reply(request, FX_CAPABILITY, 0u, 0u, 0u);
            return;
        }
        if (command == FX_Z63_PHOTO_ENHANCE_STATUS) {
            CHECK(request->bytes == 0u);
            set_status_reply(request);
            return;
        }
        if (command == FX_Z63_PHOTO_ENHANCE_SELECT_FLICKER ||
            command == FX_Z63_PHOTO_ENHANCE_SELECT_DARK_CURRENT) {
            CHECK(request->bytes ==
                  (uint32_t)sizeof(FxZ63PhotoEnhanceRequest));
            FxZ63PhotoEnhanceRequest request_data;
            memcpy(&request_data, request->data, sizeof(request_data));
            CHECK(request_data.reserved == 0u);
            last_select_level = request_data.level;
            const uint32_t limit = command ==
                    FX_Z63_PHOTO_ENHANCE_SELECT_FLICKER ?
                PE_FLICKER_SMOOTH_COUNT : PE_DARK_CURRENT_COUNT;
            CHECK(request_data.level < limit);
            if (fail_select != 0) {
                ++fail_select_count;
                log_event(EV_PHOTO_SELECT_FAIL);
                set_reply(request, (FxResult)fail_select, 0u, 0u, 0u);
                return;
            }
            if (command == FX_Z63_PHOTO_ENHANCE_SELECT_FLICKER) {
                flicker_level = (int)request_data.level;
                log_event(EV_PHOTO_SELECT_FLICKER);
            } else {
                dark_level = (int)request_data.level;
                log_event(EV_PHOTO_SELECT_DARK);
            }
            set_reply(request, FX_OK, 0u, 0u, 0u);
            return;
        }
        if (command == FX_Z63_PHOTO_ENHANCE_RESTORE) {
            CHECK(request->bytes == 0u);
            ++restore_count;
            if (restore_capability) {
                log_event(EV_PHOTO_RESTORE_FAIL);
                set_reply(request, FX_CAPABILITY, 0u, 0u, 0u);
                return;
            }
            if (restore_busy_left > 0) {
                --restore_busy_left;
                log_event(EV_PHOTO_RESTORE_FAIL);
                set_reply(request, FX_BUSY, 0u, 0u, 0u);
                return;
            }
            log_event(EV_PHOTO_RESTORE);
            flicker_level = 0;
            dark_level = 0;
            set_reply(request, FX_OK, 0u, 0u, 0u);
            return;
        }
        CHECK(0 && "unexpected photo enhance command");
        return;
    }
    CHECK(0 && "unknown binding token");
}

static void reset_exchange(void)
{
    memset(&api, 0, sizeof(api));
    memset(&exchange, 0, sizeof(exchange));
    ++generation;
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.owner = 21u;
    api.generation = generation;
    api.capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    api.exchange = &exchange;
    last_sequence = 0u;
}

static void step(uint32_t event, uint32_t value)
{
    api.event = event;
    api.event_value = value;
    CHECK(fenestra_module_entry(&api.base) == 0);
    if (exchange.request.sequence != last_sequence) {
        FxServiceRequest request = exchange.request;
        last_sequence = request.sequence;
        respond(&request);
    }
}

static void ticks(uint32_t count)
{
    for (uint32_t i = 0u; i < count; ++i) step(FX_EVENT_TICK, 0u);
}

static void action(uint32_t value)
{
    step(FX_EVENT_ACTION, value);
}

static void wait_event(uint32_t event, uint32_t limit)
{
    for (uint32_t i = 0u; i < limit && !has_event(event); ++i)
        step(FX_EVENT_TICK, 0u);
    if (!has_event(event))
        fprintf(stderr, "wait_event %u timed out after %u steps (log=%u)\n",
                event, limit, log_count);
    CHECK(has_event(event));
}

int main(void)
{
    FxServiceModule invalid;
    memset(&invalid, 0, sizeof(invalid));
    CHECK(fenestra_module_entry(NULL) == (int)FX_ARGUMENT);
    invalid.base.abi = FX_ABI;
    invalid.base.bytes = 0u;
    CHECK(fenestra_module_entry(&invalid.base) == (int)FX_ARGUMENT);
    invalid.base.bytes = (uint32_t)sizeof(invalid);
    invalid.service_abi = FX_SERVICE_ABI;
    invalid.exchange = &exchange;
    invalid.capabilities = 0u;
    CHECK(fenestra_module_entry(&invalid.base) == (int)FX_CAPABILITY);

    reset_exchange();
    app_ready = 0;
    gate_feature_on = 0;
    menu_allowed = 1;
    clear_log();
    ticks(12u);
    CHECK(has_event(EV_OPEN_GATE_FAIL));
    CHECK(!has_event(EV_OPEN_MENU) && !has_event(EV_OPEN_PHOTO));
    CHECK(menu_register_count == 0u && restore_count == 0u);

    app_ready = 1;
    clear_log();
    ticks(30u);
    CHECK(has_event(EV_OPEN_GATE));
    CHECK(has_event(EV_GATE_ZERO));
    CHECK(!has_event(EV_OPEN_PHOTO) && !has_event(EV_MENU_REGISTER));
    CHECK(photo_open_count == 0u && restore_count == 0u);

    gate_feature_on = 1;
    clear_log();
    wait_event(EV_MENU_SHOW, 50u);
    wait_event(EV_MENU_DISPATCH, 20u);
    CHECK(photo_open_count == 1u && menu_register_count == 1u);
    CHECK(menu_show_count == 1u && last_dispatch_event == FX_INPUT_CHANGE);
    CHECK(last_dispatch_value == 0u);
    CHECK(!has_event(EV_PHOTO_RESTORE) && !has_event(EV_PHOTO_SELECT_FLICKER));

    clear_log();
    action(1u);
    wait_event(EV_PHOTO_SELECT_FLICKER, 20u);
    CHECK(last_select_level == 1u);
    wait_event(EV_MENU_DISPATCH, 30u);
    CHECK(last_dispatch_value == 1u);

    clear_log();
    action(4u);
    wait_event(EV_PHOTO_SELECT_DARK, 20u);
    CHECK(last_select_level == 1u);
    wait_event(EV_MENU_DISPATCH, 30u);
    CHECK(last_dispatch_value == UINT32_C(0x00010001));

    clear_log();
    fail_select = (int)FX_STATE;
    action(2u);
    wait_event(EV_PHOTO_SELECT_FAIL, 20u);
    fail_select = 0;
    wait_event(EV_PHOTO_STATUS, 30u);
    CHECK(fail_select_count == 1u && last_select_level == 2u);
    CHECK(flicker_level == 1 && dark_level == 1);
    CHECK(last_dispatch_value == UINT32_C(0x00010001));

    clear_log();
    corrupt_status = 1;
    wait_event(EV_PHOTO_STATUS_BAD, 30u);
    wait_event(EV_PHOTO_RESTORE, 20u);
    wait_event(EV_PHOTO_CLOSE, 20u);
    corrupt_status = 0;
    wait_event(EV_OPEN_PHOTO, 30u);
    wait_event(EV_PHOTO_STATUS, 30u);
    wait_event(EV_MENU_DISPATCH, 30u);

    clear_log();
    fail_dispatch_stale = 1;
    action(2u);
    wait_event(EV_PHOTO_SELECT_FLICKER, 20u);
    wait_event(EV_MENU_DISPATCH_STALE, 30u);
    fail_dispatch_stale = 0;
    wait_event(EV_MENU_REGISTER, 30u);
    wait_event(EV_MENU_SHOW, 30u);
    wait_event(EV_MENU_DISPATCH, 30u);
    CHECK(menu_unregister_count == 0u);

    clear_log();
    gate_feature_on = 0;
    restore_capability = 1;
    wait_event(EV_GATE_ZERO, 30u);
    wait_event(EV_PHOTO_RESTORE_FAIL, 20u);
    wait_event(EV_MENU_UNREGISTER, 20u);
    CHECK(photo_open_count > 0u);
    CHECK(!has_event(EV_PHOTO_SELECT_FLICKER) &&
          !has_event(EV_PHOTO_SELECT_DARK));
    restore_capability = 0;

    gate_feature_on = 1;
    clear_log();
    wait_event(EV_GATE_GET, 30u);
    wait_event(EV_MENU_SHOW, 40u);
    wait_event(EV_MENU_DISPATCH, 40u);

    clear_log();
    restore_busy_left = 1;
    api.event = FX_EVENT_STOP;
    api.event_value = 0u;
    for (uint32_t i = 0u; i < 80u; ++i) {
        CHECK(fenestra_module_entry(&api.base) == 0);
        if (exchange.request.sequence != last_sequence) {
            FxServiceRequest request = exchange.request;
            last_sequence = request.sequence;
            respond(&request);
        }
    }
    CHECK(count_event(EV_PHOTO_RESTORE_FAIL) == 1u);
    CHECK(has_event(EV_PHOTO_RESTORE));
    CHECK(has_event(EV_PHOTO_CLOSE));
    CHECK(has_event(EV_MENU_HIDE) && has_event(EV_MENU_UNREGISTER));
    CHECK(has_event(EV_MENU_CLOSE) && has_event(EV_GATE_CLOSE));
    CHECK(first_event(EV_PHOTO_RESTORE) < first_event(EV_PHOTO_CLOSE));
    CHECK(first_event(EV_PHOTO_CLOSE) < first_event(EV_MENU_HIDE));
    CHECK(first_event(EV_MENU_UNREGISTER) < first_event(EV_MENU_CLOSE));
    CHECK(first_event(EV_MENU_CLOSE) < first_event(EV_GATE_CLOSE));
    uint32_t final_sequence = exchange.request.sequence;
    for (uint32_t i = 0u; i < 3u; ++i) {
        api.event = FX_EVENT_STOP;
        api.event_value = 0u;
        CHECK(fenestra_module_entry(&api.base) == 0);
    }
    CHECK(exchange.request.sequence == final_sequence);

    reset_exchange();
    app_ready = 1;
    gate_feature_on = 1;
    menu_allowed = 1;
    fail_register_duplicate = 1;
    clear_log();
    ticks(50u);
    CHECK(has_event(EV_MENU_REGISTER_DUP));
    CHECK(!has_event(EV_MENU_DISPATCH) && !has_event(EV_PHOTO_SELECT_FLICKER));

    printf("photo_enhance module contract: %d checks passed\n", checks_run);
    return 0;
}
