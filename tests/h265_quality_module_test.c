#include "fenestra_sdk.h"
#include "h265_quality_policy.h"
#include "h265_quality_service.h"

#include <stdio.h>
#include <string.h>

static FxServiceExchange exchange;
static FxServiceModule api;
static unsigned checks;
static unsigned failures;

int fenestra_module_entry(const FxModuleServices *base);

#define CHECK(expr)                                                            \
    do {                                                                       \
        ++checks;                                                              \
        if (!(expr)) {                                                         \
            ++failures;                                                        \
            printf("FAIL h265_quality_module_test.c:%u: %s\n",                 \
                   (unsigned)__LINE__, #expr);                                 \
        }                                                                      \
    } while (0)

static void set_reply(FxResult result, uint64_t value0, const void *data,
                      uint32_t bytes) {
    memset(&exchange.reply, 0, sizeof(exchange.reply));
    exchange.reply.sequence = exchange.request.sequence;
    exchange.reply.result = (uint32_t)result;
    exchange.reply.bytes = bytes;
    exchange.reply.value[0] = value0;
    if (data && bytes) memcpy(exchange.reply.data, data, bytes);
}

static void set_status(FxResult result, const FxH265QualityStatus *status) {
    set_reply(result, 0u, status, status ? (uint32_t)sizeof(*status) : 0u);
}

static FxH265QualityStatus stock_status(uint32_t revision) {
    FxH265QualityStatus status;
    memset(&status, 0, sizeof(status));
    status.revision = revision;
    status.readable = 1u;
    status.writable = 1u;
    status.tier = Z63_H265_TIER_100;
    return status;
}

static FxH265QualityStatus active_status(uint32_t revision, uint32_t tier) {
    FxH265QualityStatus status = stock_status(revision);
    status.tier = tier;
    status.active = 1u;
    status.last_index = Z63_H265_FIRST_ROW;
    status.last_source_bps = 225000000u;
    status.last_target_bps = fx_z63_h265_target_bps(status.last_source_bps, tier);
    status.last_result = 1u;
    status.applied = tier != Z63_H265_TIER_100 ? 1u : 0u;
    return status;
}

static int request_is(uint32_t operation, uint64_t arg0) {
    return exchange.request.operation == operation &&
           exchange.request.arg[0] == arg0;
}

static int binding_call_is(uint32_t command) {
    return request_is(FX_S_PLATFORM, FX_BIND_CALL) &&
           exchange.request.arg[1] == UINT64_C(0x1234) &&
           exchange.request.arg[2] == command;
}

static int menu_call_is(uint32_t command) {
    return request_is(FX_S_PLATFORM, FX_BIND_CALL) &&
           exchange.request.arg[1] == UINT64_C(0x5678) &&
           exchange.request.arg[2] == command;
}

static void take_control(FxUiControl *control) {
    memcpy(control, exchange.request.data, sizeof(*control));
}

static int event_change(uint32_t control, uint32_t value) {
    FxUiEvent event;
    memset(&event, 0, sizeof(event));
    event.serial = 1u;
    event.control = control;
    event.event = FX_INPUT_CHANGE;
    event.value = value;
    set_reply(FX_OK, 0u, &event, (uint32_t)sizeof(event));
    return fenestra_module_entry(&api.base);
}

int main(void) {
    memset(&api, 0, sizeof(api));
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.exchange = &exchange;
    api.time_ms = 0u;

    CHECK(fenestra_module_entry(NULL) == (int)FX_ARGUMENT);
    api.capabilities = 0u;
    CHECK(fenestra_module_entry(&api.base) == (int)FX_CAPABILITY);
    CHECK(exchange.request.sequence == 0u);

    api.capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(request_is(FX_S_PLATFORM, FX_BIND_OPEN));
    CHECK(exchange.request.arg[1] == FX_Z63_MENU_VERSION);
    CHECK(exchange.request.bytes == 64u);
    CHECK(strcmp((const char *)exchange.request.data,
                 FX_Z63_MENU_BINDING) == 0);

    /* z63.menu is ready-independent; capability refusal is a throttled wait. */
    uint32_t sequence = exchange.request.sequence;
    set_reply(FX_INTERRUPTED, 0u, NULL, 0u);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(exchange.request.sequence == sequence);
    api.time_ms = 100u;
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(exchange.request.sequence == sequence);

    api.time_ms = 250u;
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(request_is(FX_S_PLATFORM, FX_BIND_OPEN));
    sequence = exchange.request.sequence;
    set_reply(FX_CAPABILITY, 0u, NULL, 0u);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(exchange.request.sequence == sequence);

    api.time_ms = 500u;
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(request_is(FX_S_PLATFORM, FX_BIND_OPEN));
    CHECK(strcmp((const char *)exchange.request.data, FX_Z63_MENU_BINDING) == 0);
    set_reply(FX_OK, UINT64_C(0x5678), NULL, 0u);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(menu_call_is(FX_Z63_MENU_REGISTER));
    CHECK(exchange.request.bytes == sizeof(FxZ63MenuRegister));
    FxZ63MenuRegister menu_register;
    memcpy(&menu_register, exchange.request.data, sizeof(menu_register));
    CHECK(menu_register.id_code == 6u && !menu_register.reserved);
    set_reply(FX_OK, UINT64_C(0x33), NULL, 0u);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(menu_call_is(FX_Z63_MENU_SHOW));
    FxZ63MenuShow menu_show;
    memcpy(&menu_show, exchange.request.data, sizeof(menu_show));
    CHECK(menu_show.handle == 0x33u && menu_show.visible == 1u);
    set_reply(FX_OK, 0u, NULL, 0u);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(request_is(FX_S_PLATFORM, FX_BIND_OPEN));
    CHECK(exchange.request.arg[1] == FX_H265_QUALITY_VERSION);
    CHECK(strcmp((const char *)exchange.request.data,
                 FX_H265_QUALITY_BINDING) == 0);

    /* Before APP_READY / default-off gate: wait states, never a fault. */
    sequence = exchange.request.sequence;
    set_reply(FX_INTERRUPTED, 0u, NULL, 0u);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(exchange.request.sequence == sequence);
    api.time_ms = 520u;
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(request_is(FX_S_PLATFORM, FX_BIND_OPEN));
    CHECK(strcmp((const char *)exchange.request.data,
                 FX_H265_QUALITY_BINDING) == 0);
    sequence = exchange.request.sequence;
    set_reply(FX_CAPABILITY, 0u, NULL, 0u);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(exchange.request.sequence == sequence);
    api.time_ms = 800u;
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(strcmp((const char *)exchange.request.data,
                 FX_H265_QUALITY_BINDING) == 0);
    set_reply(FX_OK, UINT64_C(0x1234), NULL, 0u);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(binding_call_is(FX_H265_QUALITY_STATUS));
    CHECK(exchange.request.bytes == 0u);

    /* A malformed policy result is cleared to stock using live policy checks. */
    FxH265QualityStatus bad = active_status(7u, Z63_H265_TIER_60);
    bad.last_target_bps = 1000u;
    set_status(FX_OK, &bad);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(binding_call_is(FX_H265_QUALITY_CLEAR));
    CHECK(exchange.request.bytes == 0u);
    set_reply(FX_OK, 0u, NULL, 0u);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(binding_call_is(FX_H265_QUALITY_STATUS));

    FxH265QualityStatus status = stock_status(8u);
    set_status(FX_OK, &status);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(request_is(FX_S_UI, FX_UI_PUT));
    FxUiControl control;
    take_control(&control);
    CHECK(control.id == 1u && control.kind == FX_UI_PAGE);
    CHECK((control.flags & (FX_UI_VISIBLE | FX_UI_ENABLED)) ==
          (FX_UI_VISIBLE | FX_UI_ENABLED));
    set_reply(FX_OK, 0u, NULL, 0u);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(request_is(FX_S_UI, FX_UI_PUT));
    take_control(&control);
    CHECK(control.id == 2u && control.parent == 1u &&
          control.kind == FX_UI_CHOICE);
    CHECK(control.option_count == Z63_H265_TIER_COUNT);
    CHECK(strcmp(control.options[0], "100%") == 0);
    CHECK(strcmp(control.options[1], "60%") == 0);
    CHECK(strcmp(control.options[2], "45%") == 0);
    CHECK(strcmp(control.options[3], "30%") == 0);
    CHECK(strcmp(control.options[4], "20%") == 0);
    CHECK((control.flags & FX_UI_ENABLED) != 0u);
    set_reply(FX_OK, 0u, NULL, 0u);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(request_is(FX_S_UI, FX_UI_POLL));

    /* A non-stock tier already owned by the Port is read-only in this plugin. */
    api.time_ms = 2000u;
    set_reply(FX_EMPTY, 0u, NULL, 0u);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(binding_call_is(FX_H265_QUALITY_STATUS));
    status = active_status(10u, Z63_H265_TIER_45);
    set_status(FX_OK, &status);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(request_is(FX_S_UI, FX_UI_PUT));
    take_control(&control);
    CHECK(control.id == 2u && control.value == Z63_H265_TIER_45);
    CHECK((control.flags & FX_UI_ENABLED) == 0u);
    set_reply(FX_OK, 0u, NULL, 0u);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(request_is(FX_S_UI, FX_UI_POLL));

    /* Even a stale event cannot make the plugin fight the Port-owned tier. */
    CHECK(event_change(2u, Z63_H265_TIER_20) == 0);
    CHECK(request_is(FX_S_UI, FX_UI_POLL));
    CHECK(!binding_call_is(FX_H265_QUALITY_SET));
    CHECK(!binding_call_is(FX_H265_QUALITY_CLEAR));

    /* Once the Port returns stock, the plugin may own the user's 60% SET. */
    api.time_ms = 4000u;
    set_reply(FX_EMPTY, 0u, NULL, 0u);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(binding_call_is(FX_H265_QUALITY_STATUS));
    status = stock_status(11u);
    set_status(FX_OK, &status);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(request_is(FX_S_UI, FX_UI_PUT));
    take_control(&control);
    CHECK(control.id == 2u && control.value == Z63_H265_TIER_100);
    CHECK((control.flags & FX_UI_ENABLED) != 0u);
    set_reply(FX_OK, 0u, NULL, 0u);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(request_is(FX_S_UI, FX_UI_POLL));

    CHECK(event_change(2u, Z63_H265_TIER_60) == 0);
    CHECK(binding_call_is(FX_H265_QUALITY_SET));
    FxH265QualitySet set;
    memcpy(&set, exchange.request.data, sizeof(set));
    CHECK(exchange.request.bytes == sizeof(set));
    CHECK(set.expected_revision == 11u);
    CHECK(set.tier == Z63_H265_TIER_60);
    CHECK(set.reserved == 0u);
    CHECK(set.scale_numerator == 60u && set.scale_denominator == 100u);
    CHECK(set.rate_min_inclusive == 200000u && set.rate_max_exclusive == 240000u);
    CHECK(set.selector_key_expected == 1u);
    CHECK((set.eligible_rows & (UINT64_C(1) << Z63_H265_FIRST_ROW)) != 0u);
    CHECK((set.eligible_rows & (UINT64_C(1) << (Z63_H265_FIRST_ROW + 5u))) == 0u);
    set_reply(FX_OK, 0u, NULL, 0u);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(binding_call_is(FX_H265_QUALITY_STATUS));

    status = active_status(12u, Z63_H265_TIER_60);
    set_status(FX_OK, &status);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(request_is(FX_S_UI, FX_UI_PUT));
    take_control(&control);
    CHECK(control.id == 2u && control.value == Z63_H265_TIER_60);
    CHECK((control.flags & FX_UI_ENABLED) != 0u);
    set_reply(FX_OK, 0u, NULL, 0u);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(request_is(FX_S_UI, FX_UI_POLL));

    /* Disable after a plugin-owned SET; re-enable clears the stale native tier. */
    api.time_ms = 6000u;
    set_reply(FX_EMPTY, 0u, NULL, 0u);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(binding_call_is(FX_H265_QUALITY_STATUS));
    sequence = exchange.request.sequence;
    set_status(FX_CAPABILITY, NULL);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(exchange.request.sequence == sequence);

    api.time_ms = 6500u;
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(binding_call_is(FX_H265_QUALITY_STATUS));
    status = active_status(13u, Z63_H265_TIER_60);
    set_status(FX_OK, &status);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(binding_call_is(FX_H265_QUALITY_CLEAR));
    CHECK(exchange.request.bytes == 0u);
    set_reply(FX_OK, 0u, NULL, 0u);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(binding_call_is(FX_H265_QUALITY_STATUS));

    status = stock_status(14u);
    set_status(FX_OK, &status);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(request_is(FX_S_UI, FX_UI_PUT));
    take_control(&control);
    CHECK(control.id == 1u && control.kind == FX_UI_PAGE);
    set_reply(FX_OK, 0u, NULL, 0u);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(request_is(FX_S_UI, FX_UI_PUT));
    take_control(&control);
    CHECK(control.id == 2u && control.value == Z63_H265_TIER_100);
    CHECK((control.flags & FX_UI_ENABLED) != 0u);
    set_reply(FX_OK, 0u, NULL, 0u);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(request_is(FX_S_UI, FX_UI_POLL));

    /* Unload clears shared state before closing the binding. */
    api.event = FX_EVENT_STOP;
    set_reply(FX_EMPTY, 0u, NULL, 0u);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(binding_call_is(FX_H265_QUALITY_CLEAR));
    CHECK(exchange.request.bytes == 0u);
    set_reply(FX_OK, 0u, NULL, 0u);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(menu_call_is(FX_Z63_MENU_SHOW));
    memcpy(&menu_show, exchange.request.data, sizeof(menu_show));
    CHECK(menu_show.handle == 0x33u && menu_show.visible == 0u);
    set_reply(FX_OK, 0u, NULL, 0u);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(menu_call_is(FX_Z63_MENU_UNREGISTER));
    set_reply(FX_OK, 0u, NULL, 0u);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(request_is(FX_S_PLATFORM, FX_BIND_CLOSE));
    CHECK(exchange.request.arg[1] == UINT64_C(0x5678));
    set_reply(FX_OK, 0u, NULL, 0u);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(request_is(FX_S_PLATFORM, FX_BIND_CLOSE));
    CHECK(exchange.request.arg[1] == UINT64_C(0x1234));
    CHECK(exchange.request.bytes == 0u);
    sequence = exchange.request.sequence;
    set_reply(FX_OK, 0u, NULL, 0u);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(exchange.request.sequence == sequence);
    CHECK(fenestra_module_entry(&api.base) == 0);
    CHECK(exchange.request.sequence == sequence);

    if (failures) {
        printf("FAIL h265_quality_module: %u/%u checks failed\n",
               failures, checks);
        return 1;
    }
    printf("PASS h265_quality_module: %u checks\n", checks);
    return 0;
}
