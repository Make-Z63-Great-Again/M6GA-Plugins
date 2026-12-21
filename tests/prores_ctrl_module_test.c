#include "fenestra_sdk.h"
#include "fenestra_services.h"
#include "fenestra_z63_sdk.h"
#include "prc_policy.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEST_FEATURE_ID 10u
#define TOKEN_GATE UINT64_C(0x101)
#define TOKEN_MENU UINT64_C(0x102)
#define TOKEN_PRO_RES UINT64_C(0x103)
#define TEST_MENU_HANDLE 0x55u

enum {
    EV_OPEN_GATE = 1,
    EV_OPEN_MENU,
    EV_GATE_GET,
    EV_OPEN_PRO_RES,
    EV_MENU_REGISTER,
    EV_MENU_SHOW,
    EV_GATE_PERSIST,
    EV_MENU_DISPATCH,
    EV_PRO_RES_APPLY,
    EV_PRO_RES_APPLY_BUSY,
    EV_PRO_RES_RESTORE,
    EV_PRO_RES_RESTORE_BUSY,
    EV_MENU_UNREGISTER
};

static int checks_run;

static void check(int condition, const char *expression, int line)
{
    ++checks_run;
    if (!condition) {
        fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        exit(1);
    }
}

#define CHECK(condition) check((condition) ? 1 : 0, #condition, __LINE__)

static FxServiceModule api;
static FxServiceExchange exchange;
static uint32_t generation = 3u;
static uint32_t last_dispatched_sequence;
static int app_ready;
static int gate_feature_on;
static int apply_busy_left;
static int restore_busy_left;

static uint32_t log_events[256];
static uint32_t log_count;
static uint32_t open_gate_attempts;
static uint32_t open_gate_success;
static uint32_t open_menu_success;
static uint32_t prores_open_attempts;
static uint32_t prores_open_success;
static uint32_t gate_get_calls;
static uint32_t persist_calls;
static uint32_t menu_register_calls;
static uint32_t menu_show_calls;
static uint32_t menu_dispatch_calls;
static uint32_t menu_unregister_calls;
static uint32_t prores_apply_attempts;
static uint32_t prores_apply_ok;
static uint32_t prores_restore_attempts;
static uint32_t prores_restore_ok;
static uint32_t last_applied;
static uint32_t last_dispatch_event;
static uint32_t last_dispatch_value;

int fenestra_module_entry(const FxModuleServices *base);

static void log_event(uint32_t event)
{
    CHECK(log_count < (uint32_t)(sizeof(log_events) / sizeof(log_events[0])));
    log_events[log_count++] = event;
}

static int has_event(uint32_t event)
{
    for (uint32_t i = 0u; i < log_count; ++i)
        if (log_events[i] == event) return 1;
    return 0;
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

static void reset_log(void)
{
    log_count = 0u;
}

static void reply_begin(FxServiceReply *reply, const FxServiceRequest *request,
                        FxResult result)
{
    memset(reply, 0, sizeof(*reply));
    reply->sequence = request->sequence;
    reply->result = (uint32_t)result;
}

static void dispatch_open(const FxServiceRequest *request,
                          FxServiceReply *reply)
{
    char name[65];
    CHECK(request->bytes == 64u);
    CHECK(request->arg[1] == 1u && request->arg[2] == 0u &&
          request->arg[3] == 0u);
    memcpy(name, request->data, 64u);
    name[64] = 0;
    if (!app_ready) {
        if (strcmp(name, FX_Z63_GATE_BINDING) == 0) ++open_gate_attempts;
        reply_begin(reply, request, FX_INTERRUPTED);
        return;
    }
    uint64_t token = 0u;
    if (strcmp(name, FX_Z63_GATE_BINDING) == 0) {
        ++open_gate_attempts;
        ++open_gate_success;
        token = TOKEN_GATE;
        log_event(EV_OPEN_GATE);
    } else if (strcmp(name, FX_Z63_MENU_BINDING) == 0) {
        ++open_menu_success;
        token = TOKEN_MENU;
        log_event(EV_OPEN_MENU);
    } else if (strcmp(name, FX_Z63_PRO_RES_BINDING) == 0) {
        ++prores_open_attempts;
        if (!gate_feature_on) {
            reply_begin(reply, request, FX_CAPABILITY);
            return;
        }
        ++prores_open_success;
        token = TOKEN_PRO_RES;
        log_event(EV_OPEN_PRO_RES);
    } else {
        reply_begin(reply, request, FX_CAPABILITY);
        return;
    }
    reply_begin(reply, request, FX_OK);
    reply->value[0] = token;
    reply->value[1] = (uint64_t)FX_BIND_DEVICE;
    reply->value[2] = (uint64_t)FX_CALL_DEVICE;
}

static void dispatch_gate(const FxServiceRequest *request,
                          FxServiceReply *reply)
{
    const uint32_t op = (uint32_t)request->arg[2];
    if (op == FX_Z63_GATE_GET) {
        uint32_t fields[2];
        CHECK(request->bytes == (uint32_t)sizeof(FxZ63GateRequest));
        memcpy(fields, request->data, sizeof(fields));
        CHECK(fields[0] == TEST_FEATURE_ID && fields[1] == 0u);
        ++gate_get_calls;
        log_event(EV_GATE_GET);
        reply_begin(reply, request, FX_OK);
        reply->value[0] = gate_feature_on ? 1u : 0u;
        return;
    }
    if (op == FX_Z63_GATE_PERSIST) {
        CHECK(request->bytes == 0u);
        CHECK(app_ready);
        CHECK(open_gate_success != 0u);
        CHECK(prores_open_success != 0u);
        ++persist_calls;
        log_event(EV_GATE_PERSIST);
        reply_begin(reply, request, FX_OK);
        return;
    }
    CHECK(0 && "prores_ctrl must not SET or RESET_FACTORY");
    reply_begin(reply, request, FX_CAPABILITY);
}

static void dispatch_menu(const FxServiceRequest *request,
                          FxServiceReply *reply)
{
    const uint32_t op = (uint32_t)request->arg[2];
    if (op == FX_Z63_MENU_REGISTER) {
        uint32_t fields[2];
        CHECK(request->bytes == (uint32_t)sizeof(FxZ63MenuRegister));
        memcpy(fields, request->data, sizeof(fields));
        CHECK(fields[0] == TEST_FEATURE_ID && fields[1] == 0u);
        ++menu_register_calls;
        log_event(EV_MENU_REGISTER);
        reply_begin(reply, request, FX_OK);
        reply->value[0] = TEST_MENU_HANDLE;
        return;
    }
    if (op == FX_Z63_MENU_SHOW) {
        uint32_t fields[2];
        CHECK(request->bytes == (uint32_t)sizeof(FxZ63MenuShow));
        memcpy(fields, request->data, sizeof(fields));
        CHECK(fields[0] == TEST_MENU_HANDLE && fields[1] == 1u);
        ++menu_show_calls;
        log_event(EV_MENU_SHOW);
        reply_begin(reply, request, FX_OK);
        return;
    }
    if (op == FX_Z63_MENU_DISPATCH) {
        uint32_t fields[4];
        CHECK(request->bytes == (uint32_t)sizeof(FxZ63MenuDispatch));
        memcpy(fields, request->data, sizeof(fields));
        CHECK(fields[0] == TEST_MENU_HANDLE && fields[3] == 0u);
        ++menu_dispatch_calls;
        last_dispatch_event = fields[1];
        last_dispatch_value = fields[2];
        log_event(EV_MENU_DISPATCH);
        reply_begin(reply, request, FX_OK);
        return;
    }
    if (op == FX_Z63_MENU_UNREGISTER) {
        uint32_t fields[2];
        CHECK(request->bytes == (uint32_t)sizeof(FxZ63MenuHandle));
        memcpy(fields, request->data, sizeof(fields));
        CHECK(fields[0] == TEST_MENU_HANDLE && fields[1] == 0u);
        ++menu_unregister_calls;
        log_event(EV_MENU_UNREGISTER);
        reply_begin(reply, request, FX_OK);
        return;
    }
    CHECK(0 && "unexpected z63.menu operation");
    reply_begin(reply, request, FX_CAPABILITY);
}

static void dispatch_prores(const FxServiceRequest *request,
                            FxServiceReply *reply)
{
    const uint32_t op = (uint32_t)request->arg[2];
    if (op == FX_Z63_PRO_RES_APPLY) {
        uint32_t fields[2];
        CHECK(request->bytes == (uint32_t)sizeof(FxZ63ProResRequest));
        memcpy(fields, request->data, sizeof(fields));
        CHECK(fields[0] < PRC_GRADE_COUNT && fields[1] == 0u);
        CHECK(gate_feature_on);
        ++prores_apply_attempts;
        if (apply_busy_left > 0) {
            --apply_busy_left;
            log_event(EV_PRO_RES_APPLY_BUSY);
            reply_begin(reply, request, FX_BUSY);
            return;
        }
        last_applied = fields[0];
        ++prores_apply_ok;
        log_event(EV_PRO_RES_APPLY);
        reply_begin(reply, request, FX_OK);
        return;
    }
    if (op == FX_Z63_PRO_RES_RESTORE) {
        CHECK(request->bytes == 0u);
        ++prores_restore_attempts;
        if (restore_busy_left > 0) {
            --restore_busy_left;
            log_event(EV_PRO_RES_RESTORE_BUSY);
            reply_begin(reply, request, FX_BUSY);
            return;
        }
        ++prores_restore_ok;
        log_event(EV_PRO_RES_RESTORE);
        reply_begin(reply, request, FX_OK);
        return;
    }
    CHECK(0 && "unexpected z63.prores operation");
    reply_begin(reply, request, FX_CAPABILITY);
}

static void dispatch(const FxServiceRequest *request, FxServiceReply *reply)
{
    CHECK(request->generation == generation);
    CHECK(request->operation == FX_S_PLATFORM);
    if (request->arg[0] == FX_BIND_OPEN) {
        dispatch_open(request, reply);
        return;
    }
    CHECK(request->arg[0] == FX_BIND_CALL);
    CHECK(request->arg[3] == 0u);
    if (request->arg[1] == TOKEN_GATE)
        dispatch_gate(request, reply);
    else if (request->arg[1] == TOKEN_MENU)
        dispatch_menu(request, reply);
    else if (request->arg[1] == TOKEN_PRO_RES)
        dispatch_prores(request, reply);
    else
        CHECK(0 && "unknown binding token");
}

static void invoke_event(uint32_t event, uint32_t value)
{
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.owner = 7u;
    api.generation = generation;
    api.capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    api.time_ms += 33u;
    api.exchange = &exchange;
    api.event = event;
    api.event_value = value;
    CHECK(fenestra_module_entry(&api.base) == 0);
    if (exchange.request.sequence != last_dispatched_sequence) {
        dispatch(&exchange.request, &exchange.reply);
        last_dispatched_sequence = exchange.request.sequence;
    }
}

static void tick(uint32_t count)
{
    for (uint32_t i = 0u; i < count; ++i)
        invoke_event(FX_EVENT_TICK, 0u);
}

int main(void)
{
    FxServiceModule invalid;
    memset(&invalid, 0, sizeof(invalid));
    invalid.base.abi = FX_ABI;
    invalid.base.bytes = (uint32_t)sizeof(invalid);
    invalid.exchange = &exchange;
    CHECK(fenestra_module_entry(NULL) == FX_ARGUMENT);
    CHECK(fenestra_module_entry(&invalid.base) == FX_ARGUMENT);
    invalid.service_abi = FX_SERVICE_ABI;
    invalid.capabilities = 0u;
    CHECK(fenestra_module_entry(&invalid.base) == FX_CAPABILITY);

    app_ready = 0;
    gate_feature_on = 0;
    reset_log();
    tick(8u);
    CHECK(open_gate_attempts != 0u);
    CHECK(open_gate_success == 0u);
    CHECK(!has_event(EV_OPEN_PRO_RES));
    CHECK(!has_event(EV_MENU_REGISTER));
    CHECK(!has_event(EV_GATE_PERSIST));
    CHECK(!has_event(EV_PRO_RES_APPLY));

    app_ready = 1;
    reset_log();
    tick(90u);
    CHECK(open_gate_success == 1u);
    CHECK(open_menu_success == 1u);
    CHECK(gate_get_calls != 0u);
    CHECK(prores_open_attempts == 0u);
    CHECK(menu_register_calls == 0u);
    CHECK(persist_calls == 0u);
    CHECK(prores_apply_attempts == 0u);
    CHECK(!has_event(EV_OPEN_PRO_RES));
    CHECK(!has_event(EV_MENU_REGISTER));
    CHECK(!has_event(EV_MENU_SHOW));
    CHECK(!has_event(EV_GATE_PERSIST));
    CHECK(!has_event(EV_PRO_RES_APPLY));
    CHECK(!has_event(EV_PRO_RES_RESTORE));

    gate_feature_on = 1;
    apply_busy_left = 1;
    tick(120u);
    CHECK(prores_open_success == 1u);
    CHECK(menu_register_calls == 1u);
    CHECK(menu_show_calls == 1u);
    CHECK(persist_calls == 1u);
    CHECK(prores_apply_attempts == 2u);
    CHECK(prores_apply_ok == 1u);
    CHECK(count_event(EV_PRO_RES_APPLY) == 1u);
    CHECK(last_applied == PRC_GRADE_HQ);
    CHECK(has_event(EV_PRO_RES_APPLY_BUSY));
    CHECK(first_event(EV_OPEN_GATE) < first_event(EV_OPEN_MENU));
    CHECK(first_event(EV_OPEN_MENU) < first_event(EV_GATE_GET));
    CHECK(first_event(EV_GATE_GET) < first_event(EV_OPEN_PRO_RES));
    CHECK(first_event(EV_OPEN_PRO_RES) < first_event(EV_MENU_REGISTER));
    CHECK(first_event(EV_MENU_REGISTER) < first_event(EV_MENU_SHOW));
    CHECK(first_event(EV_MENU_SHOW) < first_event(EV_GATE_PERSIST));
    CHECK(first_event(EV_GATE_PERSIST) < first_event(EV_PRO_RES_APPLY));
    CHECK(menu_dispatch_calls != 0u);
    CHECK(last_dispatch_event == FX_INPUT_ACCEPT);
    CHECK(last_dispatch_value == PRC_GRADE_HQ);
    tick(60u);
    CHECK(prores_apply_ok == 1u);
    CHECK(persist_calls == 1u);

    const uint32_t dispatches_before = menu_dispatch_calls;
    invoke_event(FX_EVENT_ACTION, PRC_GRADE_422);
    tick(20u);
    CHECK(prores_apply_ok == 2u);
    CHECK(last_applied == PRC_GRADE_422);
    CHECK(menu_dispatch_calls > dispatches_before);
    CHECK(last_dispatch_event == FX_INPUT_ACCEPT);
    CHECK(last_dispatch_value == PRC_GRADE_422);

    gate_feature_on = 0;
    restore_busy_left = 1;
    reset_log();
    tick(120u);
    CHECK(menu_unregister_calls == 1u);
    CHECK(prores_restore_attempts == 2u);
    CHECK(prores_restore_ok == 1u);
    CHECK(count_event(EV_PRO_RES_RESTORE) == 1u);
    CHECK(prores_apply_ok == 2u);
    CHECK(has_event(EV_PRO_RES_RESTORE_BUSY));
    CHECK(has_event(EV_PRO_RES_RESTORE));
    CHECK(has_event(EV_MENU_UNREGISTER));
    tick(60u);
    CHECK(prores_restore_attempts == 2u);
    CHECK(prores_restore_ok == 1u);
    CHECK(prores_apply_ok == 2u);
    CHECK(menu_unregister_calls == 1u);

    gate_feature_on = 1;
    tick(120u);
    CHECK(prores_apply_ok == 3u);
    CHECK(last_applied == PRC_GRADE_HQ);
    CHECK(menu_register_calls == 2u);
    CHECK(menu_show_calls == 2u);
    CHECK(persist_calls == 2u);
    CHECK(prores_restore_ok == 1u);

    invoke_event(FX_EVENT_ACTION, PRC_GRADE_422);
    tick(20u);
    CHECK(prores_apply_ok == 4u);
    CHECK(last_applied == PRC_GRADE_422);

    invoke_event(FX_EVENT_STOP, 0u);
    tick(20u);
    CHECK(prores_restore_ok == 2u);
    CHECK(count_event(EV_PRO_RES_RESTORE) == 2u);
    CHECK(menu_unregister_calls == 2u);
    const uint32_t logged_after_stop = log_count;
    const uint32_t sequence_after_stop = last_dispatched_sequence;
    tick(20u);
    CHECK(log_count == logged_after_stop);
    CHECK(last_dispatched_sequence == sequence_after_stop);

    printf("prores_ctrl module contract: %d checks passed\n", checks_run);
    return 0;
}
