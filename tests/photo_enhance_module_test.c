#include "fenestra_sdk.h"
#include "fenestra_services.h"
#include "fenestra_z63_sdk.h"
#include "photo_enhance_policy.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TOKEN_GATE UINT64_C(0x6101)
#define TOKEN_MENU UINT64_C(0x6102)
#define TOKEN_PHOTO UINT64_C(0x6103)
#define MENU_HANDLE UINT32_C(0x7101)
#define FEATURE_ID 26u

static int checks;
static void check(int condition, const char *text, int line)
{
    ++checks;
    if (!condition) {
        fprintf(stderr, "FAIL line %d: %s\n", line, text);
        _Exit(1);
    }
}
#define CHECK(x) check((x) != 0, #x, __LINE__)

static FxServiceModule api;
static FxServiceExchange exchange;
static uint32_t generation = 11u;
static uint32_t last_sequence;
static uint32_t ticks;
static int app_ready, gate_on, menu_allowed;
static uint32_t stock_smoothing;
static int fail_config_write;
static uint32_t write_calls, last_write;
static uint32_t report_calls, report_active, report_flicker, report_dark;
static uint32_t report_limit, report_floor;
static uint32_t config_reads, config_writes, clear_calls;
static uint32_t dispatch_value;
static uint32_t menu_register, menu_show, menu_hide, menu_unregister;
static uint32_t photo_opens, photo_closes, menu_closes, gate_closes;
static uint32_t order;
static uint32_t clear_order;

int fenestra_module_entry(const FxModuleServices *base);

static int text_eq(const char *a, const char *b)
{
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

static void reply(const FxServiceRequest *q, FxResult result,
                  uint64_t v0, uint64_t v1, uint64_t v2)
{
    memset(&exchange.reply, 0, sizeof(exchange.reply));
    exchange.reply.sequence = q->sequence;
    exchange.reply.result = (uint32_t)result;
    exchange.reply.value[0] = v0;
    exchange.reply.value[1] = v1;
    exchange.reply.value[2] = v2;
}

static void respond(const FxServiceRequest *q)
{
    CHECK(q->operation == (uint32_t)FX_S_PLATFORM);
    if (q->arg[0] == (uint64_t)FX_BIND_OPEN) {
        char name[65] = {0};
        memcpy(name, q->data, 64u);
        if (!app_ready) {
            reply(q, FX_INTERRUPTED, 0u, 0u, 0u);
            return;
        }
        if (text_eq(name, FX_Z63_GATE_BINDING)) {
            reply(q, FX_OK, TOKEN_GATE, FX_BIND_DEVICE, FX_CALL_DEVICE);
        } else if (text_eq(name, FX_Z63_MENU_BINDING)) {
            reply(q, FX_OK, TOKEN_MENU, FX_BIND_DEVICE, FX_CALL_DEVICE);
        } else if (text_eq(name, FX_Z63_PHOTO_ENHANCE_BINDING)) {
            CHECK(q->arg[1] == FX_Z63_PHOTO_ENHANCE_VERSION);
            if (!gate_on) {
                reply(q, FX_CAPABILITY, 0u, 0u, 0u);
                return;
            }
            ++photo_opens;
            reply(q, FX_OK, TOKEN_PHOTO, FX_BIND_DEVICE, FX_CALL_DEVICE);
        } else {
            CHECK(0);
        }
        return;
    }
    if (q->arg[0] == (uint64_t)FX_BIND_CLOSE) {
        if (q->arg[1] == TOKEN_PHOTO) {
            ++photo_closes;
            ++order;
        } else if (q->arg[1] == TOKEN_MENU) {
            ++menu_closes;
            ++order;
        } else if (q->arg[1] == TOKEN_GATE) {
            ++gate_closes;
            ++order;
        } else {
            CHECK(0);
        }
        reply(q, FX_OK, 0u, 0u, 0u);
        return;
    }
    CHECK(q->arg[0] == (uint64_t)FX_BIND_CALL && q->arg[3] == 0u);
    if (q->arg[1] == TOKEN_GATE) {
        CHECK((uint32_t)q->arg[2] == FX_Z63_GATE_GET);
        reply(q, FX_OK, gate_on ? 1u : 0u, 0u, 0u);
        return;
    }
    if (q->arg[1] == TOKEN_MENU) {
        uint32_t command = (uint32_t)q->arg[2];
        if (command == FX_Z63_MENU_REGISTER) {
            ++menu_register;
            reply(q, FX_OK, MENU_HANDLE, 0u, 0u);
        } else if (command == FX_Z63_MENU_SHOW) {
            FxZ63MenuShow show;
            memcpy(&show, q->data, sizeof(show));
            if (show.visible) ++menu_show; else ++menu_hide;
            reply(q, FX_OK, 0u, 0u, 0u);
        } else if (command == FX_Z63_MENU_DISPATCH) {
            FxZ63MenuDispatch dispatch;
            memcpy(&dispatch, q->data, sizeof(dispatch));
            dispatch_value = dispatch.value;
            reply(q, FX_OK, 0u, 0u, 0u);
        } else if (command == FX_Z63_MENU_UNREGISTER) {
            ++menu_unregister;
            reply(q, FX_OK, 0u, 0u, 0u);
        } else {
            CHECK(0);
        }
        return;
    }
    CHECK(q->arg[1] == TOKEN_PHOTO);
    if (!gate_on) {
        reply(q, FX_CAPABILITY, 0u, 0u, 0u);
        return;
    }
    uint32_t command = (uint32_t)q->arg[2];
    if (command == FX_Z63_PHOTO_ENHANCE_STATUS) {
        CHECK(q->bytes == 0u);
        FxZ63PhotoEnhanceStatus status = {
            .flags = (menu_allowed ? FX_Z63_PHOTO_ENHANCE_FLAG_ALLOWED : 0u) |
                     FX_Z63_PHOTO_ENHANCE_FLAG_PREIMAGE |
                     FX_Z63_PHOTO_ENHANCE_FLAG_ORDINARY |
                     FX_Z63_PHOTO_ENHANCE_FLAG_READY,
            .smoothing_stock = stock_smoothing,
            .lenr_stock = 0u,
            .release_stock = 0u,
        };
        reply(q, FX_OK, 0u, 0u, 0u);
        memcpy(exchange.reply.data, &status, sizeof(status));
        exchange.reply.bytes = sizeof(status);
        return;
    }
    if (command == FX_Z63_PHOTO_ENHANCE_CONFIG_READ) {
        ++config_reads;
        uint8_t raw[PE_ENHANCE_CFG_BYTES];
        reply(q, FX_OK, 0u, 0u, 0u);
        if (pe_enhance_cfg_encode(raw, sizeof(raw), PE_FLICKER_SMOOTH_HIGH,
                                  PE_DARK_CURRENT_EXTENDED) == PE_OK) {
            memcpy(exchange.reply.data, raw, sizeof(raw));
            exchange.reply.bytes = sizeof(raw);
        }
        return;
    }
    if (command == FX_Z63_PHOTO_ENHANCE_CONFIG_WRITE) {
        ++config_writes;
        CHECK(q->bytes == PE_ENHANCE_CFG_BYTES);
        reply(q, fail_config_write ? FX_IO : FX_OK, 0u, 0u, 0u);
        return;
    }
    if (command == FX_Z63_PHOTO_ENHANCE_WRITE_SMOOTHING) {
        FxZ63PhotoEnhanceRequest request;
        memcpy(&request, q->data, sizeof(request));
        CHECK(q->bytes == sizeof(request) && request.reserved == 0u &&
              request.level <= 1u);
        ++write_calls;
        last_write = request.level;
        stock_smoothing = request.level;
        reply(q, FX_OK, 0u, 0u, 0u);
        return;
    }
    if (command == FX_Z63_PHOTO_ENHANCE_REPORT) {
        FxZ63PhotoEnhanceReport report;
        memcpy(&report, q->data, sizeof(report));
        CHECK(q->bytes == sizeof(report) && report.reserved == 0u);
        ++report_calls;
        report_active = report.active;
        report_flicker = report.flicker_level;
        report_dark = report.dark_level;
        report_limit = report.flicker_limit_q8;
        report_floor = report.lenr_units_floor;
        reply(q, FX_OK, 0u, 0u, 0u);
        return;
    }
    if (command == FX_Z63_PHOTO_ENHANCE_CLEAR) {
        ++clear_calls;
        clear_order = ++order;
        reply(q, FX_OK, 0u, 0u, 0u);
        return;
    }
    CHECK(0);
}

static void pump(uint32_t count, int event)
{
    for (uint32_t i = 0u; i < count; ++i) {
        api.event = i == 0u ? (uint32_t)event : 0u;
        api.event_value = event == FX_EVENT_ACTION ? 0u : 0u;
        CHECK(fenestra_module_entry(&api.base) == 0);
        ++ticks;
        api.time_ms = ticks;
        if (exchange.request.sequence != last_sequence) {
            FxServiceRequest q = exchange.request;
            last_sequence = q.sequence;
            respond(&q);
        }
    }
}

static void action(uint32_t value)
{
    api.event = FX_EVENT_ACTION;
    api.event_value = value;
    CHECK(fenestra_module_entry(&api.base) == 0);
    api.event = 0u;
    pump(30u, 0);
}

static void reset_exchange(void)
{
    memset(&api, 0, sizeof(api));
    memset(&exchange, 0, sizeof(exchange));
    ++generation;
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.owner = 7u;
    api.generation = generation;
    api.capabilities = FX_SDK_CAPS;
    api.exchange = &exchange;
    api.time_ms = ticks;
    last_sequence = 0u;
}

int main(void)
{
    reset_exchange();
    app_ready = 0;
    gate_on = 0;
    menu_allowed = 0;
    stock_smoothing = 0u;
    pump(20u, 0);
    CHECK(photo_opens == 0u && menu_register == 0u);

    reset_exchange();
    app_ready = 1;
    gate_on = 1;
    menu_allowed = 1;
    stock_smoothing = 0u;
    config_reads = config_writes = write_calls = report_calls = clear_calls = 0u;
    menu_register = menu_show = menu_hide = menu_unregister = 0u;
    photo_opens = photo_closes = menu_closes = gate_closes = 0u;
    order = 0u;
    pump(80u, 0);
    CHECK(photo_opens == 1u && config_reads == 1u);
    CHECK(write_calls == 1u && stock_smoothing == 1u);
    CHECK(report_calls >= 1u && report_active == 1u &&
          report_flicker == PE_FLICKER_SMOOTH_HIGH &&
          report_dark == PE_DARK_CURRENT_EXTENDED &&
          report_limit == 43u && report_floor == 352u);
    CHECK(menu_register == 1u && menu_show == 1u);
    CHECK(dispatch_value == UINT32_C(0x00010002));
    CHECK(config_writes == 0u);

    config_writes = 0u;
    action(1u);
    CHECK(report_flicker == 1u && report_dark == 1u);
    CHECK(config_writes == 1u && dispatch_value == UINT32_C(0x00010001));

    config_writes = 0u;
    action(0u);
    CHECK(stock_smoothing == 0u && report_flicker == 0u);
    CHECK(config_writes == 1u && dispatch_value == UINT32_C(0x00010000));

    uint32_t writes_before = write_calls;
    uint32_t config_before = config_writes;
    fail_config_write = 1;
    action(2u);
    fail_config_write = 0;
    CHECK(write_calls >= writes_before + 2u);
    CHECK(config_writes >= config_before + 1u);
    CHECK(stock_smoothing == 0u && report_flicker == 0u &&
          report_dark == PE_DARK_CURRENT_EXTENDED);
    CHECK(dispatch_value == UINT32_C(0x00010000));

    clear_calls = 0u;
    photo_closes = menu_closes = gate_closes = 0u;
    menu_hide = menu_unregister = 0u;
    order = 0u;
    api.event = FX_EVENT_STOP;
    for (uint32_t i = 0u; i < 80u; ++i) {
        api.event = i == 0u ? FX_EVENT_STOP : 0u;
        CHECK(fenestra_module_entry(&api.base) == 0);
        if (exchange.request.sequence != last_sequence) {
            FxServiceRequest q = exchange.request;
            last_sequence = q.sequence;
            respond(&q);
        }
    }
    CHECK(clear_calls == 1u && clear_order != 0u);
    CHECK(photo_closes == 1u && menu_hide == 1u &&
          menu_unregister == 1u && menu_closes == 1u && gate_closes == 1u);
    CHECK(order >= 4u);
    printf("photo_enhance module contract: %d checks passed\n", checks);
    return 0;
}
