/* Shared driver for plugins that offer one group of tier rows on their own
 * page (nraw_tier): service first, then menu v2. */
#ifndef M6GA_TEST_TIER_MODULE_H
#define M6GA_TEST_TIER_MODULE_H

#include "menu2_fake_host.h"

#include <stdio.h>

#define TIER_BINDING UINT64_C(0x1234)
enum { ROW_IDLE = 0u, ROW_ACTIVE = 1u, ROW_FAILED = 2u };

int fenestra_module_entry(const FxModuleServices *base);

static FxServiceModule api;
static FxServiceExchange exchange;
static FakeMenu menu;
static FxResult service_open = FX_OK, menu_open = FX_OK;
static uint32_t service_opens, menu_opens, service_closes, menu_closes;
static uint32_t menu_open_before_service, clear_after_close;
static unsigned checks, failures;

/* Provided by each test: answer a call on the tier service. */
static void tier_call(uint32_t op, const FxServiceRequest *request,
                      FxServiceReply *reply);

#define CHECK(expr)                                                       \
    do {                                                                  \
        ++checks;                                                         \
        if (!(expr)) {                                                    \
            ++failures;                                                   \
            printf("FAIL line %u: %s\n", (unsigned)__LINE__, #expr);      \
        }                                                                 \
    } while (0)

static void answer(const char *service, uint32_t version) {
    const FxServiceRequest *request = &exchange.request;
    FxServiceReply reply;
    if (request->sequence == exchange.reply.sequence) return;
    memset(&reply, 0, sizeof(reply));
    reply.sequence = request->sequence;
    reply.result = (uint32_t)FX_ARGUMENT;
    if (request->operation == FX_S_PLATFORM && request->arg[0] == FX_BIND_OPEN) {
        const char *name = (const char *)request->data;
        if (strcmp(name, service) == 0 && request->arg[1] == version) {
            ++service_opens;
            reply.result = (uint32_t)service_open;
            reply.value[0] = service_open == FX_OK ? TIER_BINDING : 0u;
        } else if (strcmp(name, FX_Z63_MENU_BINDING) == 0 &&
                   request->arg[1] == FX_Z63_MENU_VERSION) {
            ++menu_opens;
            if (!service_opens || service_open != FX_OK) ++menu_open_before_service;
            reply.result = (uint32_t)menu_open;
            reply.value[0] = menu_open == FX_OK ? FAKE_MENU_BINDING : 0u;
        }
    } else if (request->operation == FX_S_PLATFORM && request->arg[0] == FX_BIND_CALL) {
        if (request->arg[1] == TIER_BINDING && service_opens > service_closes)
            tier_call((uint32_t)request->arg[2], request, &reply);
        else if (request->arg[1] == TIER_BINDING)
            ++clear_after_close;
        else if (request->arg[1] == FAKE_MENU_BINDING && !menu_closes)
            fake_menu_call(&menu, request, &reply);
    } else if (request->operation == FX_S_PLATFORM && request->arg[0] == FX_BIND_CLOSE) {
        if (request->arg[1] == TIER_BINDING) ++service_closes;
        if (request->arg[1] == FAKE_MENU_BINDING) ++menu_closes;
        reply.result = (uint32_t)FX_OK;
    }
    exchange.reply = reply;
}

/* Run the module for `ticks` ticks of 10 ms, answering every request. */
static void run(const char *service, uint32_t version, uint32_t ticks) {
    for (uint32_t i = 0u; i < ticks; ++i) {
        CHECK(fenestra_module_entry(&api.base) == 0);
        answer(service, version);
        api.time_ms += 10u;
    }
}

static uint32_t shown(const char *id) {
    FxZ63Menu2Row *row = fake_menu_row(&menu, fake_menu_handle(&menu, id));
    return row ? row->value : UINT32_MAX;
}

/* Exactly one tier row is shown as active and none as failed. */
static int only_active(const char *const ids[5], uint32_t active) {
    for (uint32_t i = 0u; i < 5u; ++i)
        if (shown(ids[i]) != (i == active ? ROW_ACTIVE : ROW_IDLE)) return 0;
    return 1;
}

static void init_api(void) {
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.exchange = &exchange;
}

static void check_page(const char *parent, uint32_t place, const char *const ids[5]) {
    (void)parent; (void)place;
    CHECK(menu.live_count == 6u);
    CHECK(fake_menu_handle(&menu, "nraw.tier") == 0u);
    CHECK(fake_menu_handle(&menu, "nrawtier.gate") != 0u);
    CHECK(menu.m3_inserts == 1u && menu.m3_badges >= 2u && menu.m3_bad == 0u);
    CHECK(menu.m3_last_insert.group == 2u &&
          menu.m3_last_insert.page_id == FX_Z63_M3_PAGE_VIDEO_TONE &&
          menu.m3_last_insert.cond[0].kind == FX_Z63_M3_COND_PARENT_ROW_EQ &&
          menu.m3_last_insert.cond[0].value == FX_Z63_M3_ROW_NRAW_A &&
          menu.m3_last_insert.cond[1].value == FX_Z63_M3_ROW_NRAW_B);
    for (uint32_t i = 0u; i < 5u; ++i) {
        FxZ63Menu2Row *row = fake_menu_row(&menu, fake_menu_handle(&menu, ids[i]));
        CHECK(row && row->place == FX_Z63_MENU_PLACE_OWN_PAGE &&
              row->control == FX_Z63_MENU2_CONTROL_RADIO && row->option_count == 3u &&
              row->visible == 1u && row->enabled == 1u);
    }
}

/* STOP removes every row and closes both bindings, once. */
static void check_stop(const char *service, uint32_t version) {
    uint32_t sequence;
    api.event = FX_EVENT_STOP;
    run(service, version, 1u);
    api.event = 0u;
    run(service, version, 40u);
    CHECK(menu.live_count == 0u && menu.m3_live == 0u);
    CHECK(menu_closes == 1u && service_closes == 1u && clear_after_close == 0u);
    CHECK(menu.bad_requests == 0u);
    sequence = exchange.request.sequence;
    run(service, version, 5u);
    CHECK(exchange.request.sequence == sequence);
}
#endif
