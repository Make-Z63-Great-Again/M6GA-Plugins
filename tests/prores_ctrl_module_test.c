#include "fenestra_sdk.h"
#include "fenestra_services.h"
#include "fenestra_z63_sdk.h"
#include "prc_policy.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TOKEN_PRO_RES UINT64_C(0x55)

enum {
    EV_OPEN = 1,
    EV_CLOSE,
    EV_STATUS,
    EV_POLICY,
    EV_APPLY,
    EV_RESTORE,
    EV_UI_QUERY,
    EV_UI_PAGE,
    EV_UI_CHOICE,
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
static uint32_t last_dispatched_sequence;
static uint32_t log_events[256];
static uint32_t log_count;

static FxZ63ProResStatus sim;
static uint32_t open_fail_left;
static uint32_t status_busy_left;
static uint32_t policy_stale_left;
static uint32_t close_busy_left;
static int apply_readback_mismatch;
static int apply_override_result;
static uint32_t pending_ui_serial;
static FxUiEvent pending_ui_event;
static int pending_ui_ready;

int fenestra_module_entry(const FxModuleServices *base);

static uint32_t open_attempts, open_success;
static uint32_t close_calls, close_ok;
static uint32_t status_calls, policy_calls, apply_calls, restore_calls;
static uint32_t ui_query_calls, ui_page_calls, ui_choice_calls;
static uint32_t ui_poll_calls;
static FxZ63ProResPolicySet last_policy;
static FxZ63ProResApply last_apply;
static FxZ63ProResRestore last_restore;
static FxUiControl last_page;
static FxUiControl last_choice;

static void log_event(uint32_t event)
{
    CHECK(log_count < (uint32_t)(sizeof(log_events) / sizeof(log_events[0])));
    log_events[log_count++] = event;
}

static uint32_t count_event(uint32_t event)
{
    uint32_t count = 0u;
    for (uint32_t i = 0u; i < log_count; ++i)
        if (log_events[i] == event) ++count;
    return count;
}

static void reset_log(void)
{
    log_count = 0u;
}

static void reset_sim(void)
{
    memset(&sim, 0, sizeof(sim));
    sim.revision = 1u;
    sim.file_type = 2u;
    sim.tone = 0u;
    sim.grade = FX_Z63_PRO_RES_GRADE_HQ;
    sim.movie = 0u;
    sim.writer_slot = FX_Z63_PRO_RES_SLOT_STOCK;
    sim.writer_ready = 1u;
    sim.writer_active = 0u;
    sim.owner = 7u;
    sim.generation = 3u;
    sim.bound = 1u;
    sim.active = 0u;
    open_fail_left = 0u;
    status_busy_left = 0u;
    policy_stale_left = 0u;
    close_busy_left = 0u;
    apply_readback_mismatch = 0;
    apply_override_result = FX_OK;
    pending_ui_serial = 0u;
    pending_ui_ready = 0;
    memset(&pending_ui_event, 0, sizeof(pending_ui_event));
    open_attempts = open_success = close_calls = close_ok = 0u;
    status_calls = policy_calls = apply_calls = restore_calls = 0u;
    ui_query_calls = ui_page_calls = ui_choice_calls = 0u;
    ui_poll_calls = 0u;
    memset(&last_policy, 0, sizeof(last_policy));
    memset(&last_apply, 0, sizeof(last_apply));
    memset(&last_restore, 0, sizeof(last_restore));
    memset(&last_page, 0, sizeof(last_page));
    memset(&last_choice, 0, sizeof(last_choice));
    log_count = 0u;
}

static void reply_begin(FxServiceReply *reply, const FxServiceRequest *request,
                        FxResult result)
{
    memset(reply, 0, sizeof(*reply));
    reply->sequence = request->sequence;
    reply->result = (uint32_t)result;
}

static void dispatch_open(const FxServiceRequest *request, FxServiceReply *reply)
{
    char name[65];
    CHECK(request->bytes == 64u);
    CHECK(request->arg[1] == FX_Z63_PRO_RES_VERSION);
    CHECK(request->arg[2] == 0u && request->arg[3] == 0u);
    memcpy(name, request->data, 64u);
    name[64] = 0;
    CHECK(strcmp(name, FX_Z63_PRO_RES_BINDING) == 0);
    ++open_attempts;
    log_event(EV_OPEN);
    if (open_fail_left > 0u) {
        --open_fail_left;
        reply_begin(reply, request, FX_INTERRUPTED);
        return;
    }
    ++open_success;
    sim.bound = 1u;
    reply_begin(reply, request, FX_OK);
    reply->value[0] = TOKEN_PRO_RES;
    reply->value[1] = (uint64_t)FX_BIND_DEVICE;
    reply->value[2] = (uint64_t)FX_CALL_DEVICE;
}

static void dispatch_status(const FxServiceRequest *request,
                            FxServiceReply *reply)
{
    CHECK(request->bytes == 0u);
    ++status_calls;
    log_event(EV_STATUS);
    if (status_busy_left > 0u) {
        --status_busy_left;
        reply_begin(reply, request, FX_BUSY);
        return;
    }
    sim.owner = api.owner;
    sim.generation = api.generation;
    sim.bound = 1u;
    reply_begin(reply, request, FX_OK);
    memcpy(reply->data, &sim, sizeof(sim));
    reply->bytes = (uint32_t)sizeof(sim);
}

static void dispatch_policy(const FxServiceRequest *request,
                            FxServiceReply *reply)
{
    FxZ63ProResPolicySet policy;
    CHECK(request->bytes == (uint32_t)sizeof(policy));
    memcpy(&policy, request->data, sizeof(policy));
    ++policy_calls;
    log_event(EV_POLICY);
    if (policy_stale_left > 0u) {
        --policy_stale_left;
        ++sim.revision;
        reply_begin(reply, request, FX_STALE);
        return;
    }
    CHECK(policy.expected_revision == sim.revision);
    CHECK(policy.grade_count == PRC_GRADE_COUNT);
    CHECK(policy.file_type_prores == PRC_FILE_TYPE_PRO_RES);
    CHECK(policy.file_type_max == PRC_FILE_TYPE_MAX);
    CHECK(policy.tone_max == PRC_TONE_MAX);
    CHECK(policy.template_len == PRC_TEMPLATE_LEN);
    CHECK(policy.name_len_off == PRC_TEMPLATE_NAME_LEN_OFF);
    CHECK(policy.name_off == PRC_TEMPLATE_NAME_OFF);
    CHECK(policy.name_capacity == PRC_TEMPLATE_NAME_BYTES);
    CHECK(policy.reserved[0] == 0u && policy.reserved[1] == 0u &&
          policy.reserved[2] == 0u);
    CHECK(memcmp(policy.names[PRC_GRADE_LT], "Apple ProRes 422 LT", 19u) == 0);
    CHECK(policy.fourcc_to[0] == UINT32_C(0x61706368));
    CHECK(policy.rate_den == PRC_RATE_DEN);
    CHECK(policy.rate_num[PRC_GRADE_422] == 147u);
    CHECK(policy.nctg_to_class == 1u);
    last_policy = policy;
    sim.active = 1u;
    reply_begin(reply, request, FX_OK);
}

static void dispatch_apply(const FxServiceRequest *request,
                           FxServiceReply *reply)
{
    FxZ63ProResApply apply;
    CHECK(request->bytes == (uint32_t)sizeof(apply));
    memcpy(&apply, request->data, sizeof(apply));
    ++apply_calls;
    log_event(EV_APPLY);
    last_apply = apply;
    if (sim.movie != 0u) {
        reply_begin(reply, request, FX_BUSY);
        return;
    }
    if (apply.expected_revision != sim.revision) {
        reply_begin(reply, request, FX_STALE);
        return;
    }
    if (apply_override_result != FX_OK) {
        const FxResult forced = (FxResult)apply_override_result;
        apply_override_result = FX_OK;
        reply_begin(reply, request, forced);
        return;
    }
    if (!sim.captured && (apply.flags & FX_Z63_PRO_RES_APPLY_CAPTURE)) {
        sim.saved_type = sim.file_type;
        sim.saved_tone = sim.tone;
        sim.captured = 1u;
    }
    if (apply.flags & FX_Z63_PRO_RES_APPLY_SET_TYPE)
        sim.file_type = PRC_FILE_TYPE_PRO_RES;
    if ((apply.flags & FX_Z63_PRO_RES_APPLY_RESET_TONE) && sim.tone > 2u)
        sim.tone = 0u;
    if ((apply.flags & FX_Z63_PRO_RES_APPLY_WRITER_INSTALL) &&
        apply.grade != FX_Z63_PRO_RES_GRADE_HQ) {
        sim.writer_active = 1u;
        sim.writer_slot = FX_Z63_PRO_RES_SLOT_OWN;
    }
    if (apply.flags & FX_Z63_PRO_RES_APPLY_WRITER_RESTORE) {
        sim.writer_active = 0u;
        sim.writer_slot = FX_Z63_PRO_RES_SLOT_STOCK;
    }
    sim.grade = apply.grade;
    if (apply_readback_mismatch)
        sim.grade = FX_Z63_PRO_RES_GRADE_HQ;
    ++sim.revision;
    reply_begin(reply, request, FX_OK);
    reply->value[0] = sim.revision;
}

static void dispatch_restore(const FxServiceRequest *request,
                             FxServiceReply *reply)
{
    FxZ63ProResRestore restore;
    CHECK(request->bytes == (uint32_t)sizeof(restore));
    memcpy(&restore, request->data, sizeof(restore));
    ++restore_calls;
    log_event(EV_RESTORE);
    last_restore = restore;
    if (restore.expected_revision != sim.revision) {
        reply_begin(reply, request, FX_STALE);
        return;
    }
    CHECK(restore.saved_type == sim.saved_type ||
          !(restore.flags & FX_Z63_PRO_RES_RESTORE_TYPE));
    if (restore.flags & FX_Z63_PRO_RES_RESTORE_TYPE)
        sim.file_type = restore.saved_type;
    if (restore.flags & FX_Z63_PRO_RES_RESTORE_TONE)
        sim.tone = restore.saved_tone;
    if (restore.flags & FX_Z63_PRO_RES_RESTORE_WRITER_RESTORE) {
        sim.writer_active = 0u;
        sim.writer_slot = FX_Z63_PRO_RES_SLOT_STOCK;
    }
    if (restore.flags & FX_Z63_PRO_RES_RESTORE_CLEAR_CAPTURE) {
        sim.captured = 0u;
        sim.saved_type = 0u;
        sim.saved_tone = 0u;
    }
    if (restore.flags & FX_Z63_PRO_RES_RESTORE_RESET_GRADE) {
        sim.grade = FX_Z63_PRO_RES_GRADE_HQ;
        sim.pending = 0u;
    }
    ++sim.revision;
    reply_begin(reply, request, FX_OK);
    reply->value[0] = sim.revision;
}

static void dispatch_call(const FxServiceRequest *request,
                          FxServiceReply *reply)
{
    CHECK(request->arg[1] == TOKEN_PRO_RES);
    CHECK(request->arg[3] == 0u);
    if (request->arg[2] == FX_Z63_PRO_RES_STATUS) {
        dispatch_status(request, reply);
        return;
    }
    if (request->arg[2] == FX_Z63_PRO_RES_POLICY) {
        dispatch_policy(request, reply);
        return;
    }
    if (request->arg[2] == FX_Z63_PRO_RES_APPLY) {
        dispatch_apply(request, reply);
        return;
    }
    if (request->arg[2] == FX_Z63_PRO_RES_RESTORE) {
        dispatch_restore(request, reply);
        return;
    }
    CHECK(0 && "unexpected z63.prores operation");
    reply_begin(reply, request, FX_ARGUMENT);
}

static void dispatch_platform(const FxServiceRequest *request,
                              FxServiceReply *reply)
{
    if (request->arg[0] == FX_BIND_OPEN) {
        dispatch_open(request, reply);
        return;
    }
    if (request->arg[0] == FX_BIND_CALL) {
        dispatch_call(request, reply);
        return;
    }
    if (request->arg[0] == FX_BIND_CLOSE) {
        CHECK(request->arg[1] == TOKEN_PRO_RES);
        CHECK(request->bytes == 0u);
        ++close_calls;
        log_event(EV_CLOSE);
        if (close_busy_left > 0u) {
            --close_busy_left;
            reply_begin(reply, request, FX_BUSY);
            return;
        }
        ++close_ok;
        sim.bound = 0u;
        reply_begin(reply, request, FX_OK);
        return;
    }
    CHECK(0 && "unexpected platform binding operation");
    reply_begin(reply, request, FX_ARGUMENT);
}

static void dispatch_ui(const FxServiceRequest *request, FxServiceReply *reply)
{
    const uint32_t op = (uint32_t)request->arg[0];
    if (op == FX_UI_QUERY) {
        FxUiInfo info;
        memset(&info, 0, sizeof(info));
        info.abi = FX_PLATFORM_ABI;
        info.bytes = (uint32_t)sizeof(info);
        info.capabilities = FX_UI_CAP_ROOT;
        info.controls = 8u;
        info.events = 8u;
        reply_begin(reply, request, FX_OK);
        memcpy(reply->data, &info, sizeof(info));
        reply->bytes = (uint32_t)sizeof(info);
        ++ui_query_calls;
        log_event(EV_UI_QUERY);
        return;
    }
    if (op == FX_UI_PUT) {
        FxUiControl control;
        CHECK(request->bytes == (uint32_t)sizeof(control));
        memcpy(&control, request->data, sizeof(control));
        CHECK(control.abi == FX_PLATFORM_ABI);
        CHECK(control.id != 0u);
        if (control.kind == FX_UI_PAGE) {
            last_page = control;
            ++ui_page_calls;
            log_event(EV_UI_PAGE);
        } else if (control.kind == FX_UI_CHOICE) {
            last_choice = control;
            ++ui_choice_calls;
            log_event(EV_UI_CHOICE);
        } else {
            CHECK(0 && "unexpected UI control kind");
        }
        reply_begin(reply, request, FX_OK);
        reply->value[0] = 1u;
        return;
    }
    if (op == FX_UI_POLL) {
        ++ui_poll_calls;
        if (!pending_ui_ready) {
            reply_begin(reply, request, FX_EMPTY);
            return;
        }
        pending_ui_ready = 0;
        reply_begin(reply, request, FX_OK);
        memcpy(reply->data, &pending_ui_event, sizeof(pending_ui_event));
        reply->bytes = (uint32_t)sizeof(pending_ui_event);
        return;
    }
    CHECK(0 && "unexpected UI operation");
    reply_begin(reply, request, FX_ARGUMENT);
}

static void dispatch(const FxServiceRequest *request, FxServiceReply *reply)
{
    CHECK(request->generation == api.generation);
    if (request->operation == FX_S_PLATFORM) {
        dispatch_platform(request, reply);
        return;
    }
    if (request->operation == FX_S_UI) {
        dispatch_ui(request, reply);
        return;
    }
    CHECK(0 && "unexpected service operation");
    reply_begin(reply, request, FX_ARGUMENT);
}

static void invoke(uint32_t event, uint32_t value)
{
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.owner = 7u;
    api.generation = 3u;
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
        invoke(FX_EVENT_TICK, 0u);
}

static void queue_ui(uint32_t control, uint32_t event, uint32_t value)
{
    memset(&pending_ui_event, 0, sizeof(pending_ui_event));
    pending_ui_event.serial = ++pending_ui_serial;
    pending_ui_event.control = control;
    pending_ui_event.event = event;
    pending_ui_event.value = value;
    pending_ui_ready = 1;
}

static void expect_choice(const char *option0, const char *option3)
{
    CHECK(last_choice.id == 2u);
    CHECK(last_choice.parent == 1u);
    CHECK(last_choice.kind == FX_UI_CHOICE);
    CHECK((last_choice.flags & FX_UI_VISIBLE) != 0u);
    CHECK((last_choice.flags & FX_UI_ENABLED) != 0u);
    CHECK(last_choice.option_count == PRC_GRADE_COUNT);
    CHECK(strcmp(last_choice.label, "ProRes grade") == 0);
    CHECK(strcmp(last_choice.options[0], option0) == 0);
    CHECK(strcmp(last_choice.options[1], "422") == 0);
    CHECK(strcmp(last_choice.options[2], "422 LT") == 0);
    CHECK(strcmp(last_choice.options[3], option3) == 0);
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

    memset(&api, 0, sizeof(api));
    memset(&exchange, 0, sizeof(exchange));
    last_dispatched_sequence = 0u;
    reset_sim();
    open_fail_left = 2u;
    status_busy_left = 1u;
    policy_stale_left = 1u;

    /* Boot retries and transient BUSY/STALE never publish an APPLY. */
    for (uint32_t i = 0u; i < 300u && ui_choice_calls == 0u; ++i)
        invoke(FX_EVENT_TICK, 0u);
    CHECK(open_attempts == 3u);
    CHECK(open_success == 1u);
    CHECK(status_calls >= 3u);
    CHECK(policy_calls == 2u);
    CHECK(ui_query_calls == 1u);
    CHECK(ui_page_calls == 1u);
    CHECK(ui_choice_calls == 1u);
    CHECK(apply_calls == 0u && restore_calls == 0u);
    CHECK(sim.file_type == 2u && sim.tone == 0u && sim.grade == 0u);
    CHECK(sim.captured == 0u && sim.writer_active == 0u);
    CHECK(last_policy.expected_revision == sim.revision);
    CHECK(last_page.id == 1u && last_page.parent == 0u);
    CHECK(last_page.kind == FX_UI_PAGE);
    CHECK((last_page.flags & (FX_UI_VISIBLE | FX_UI_ENABLED | FX_UI_ROOT)) ==
          (FX_UI_VISIBLE | FX_UI_ENABLED | FX_UI_ROOT));
    CHECK(strcmp(last_page.label, "ProRes") == 0);
    expect_choice("422 HQ", "422 Proxy");
    CHECK(last_choice.value == FX_Z63_PRO_RES_GRADE_HQ);

    /* Idle status polling keeps the current format and grade. */
    tick(30u);
    CHECK(status_calls >= 4u && apply_calls == 0u);
    CHECK(ui_poll_calls != 0u);
    CHECK(last_choice.value == FX_Z63_PRO_RES_GRADE_HQ);

    /* Choosing 422 captures, switches format, installs writer and verifies. */
    queue_ui(2u, FX_INPUT_ACCEPT, FX_Z63_PRO_RES_GRADE_422);
    for (uint32_t i = 0u; i < 60u && apply_calls == 0u; ++i)
        invoke(FX_EVENT_TICK, 0u);
    CHECK(apply_calls == 1u && restore_calls == 0u);
    CHECK(last_apply.grade == FX_Z63_PRO_RES_GRADE_422);
    CHECK(last_apply.flags == (FX_Z63_PRO_RES_APPLY_CAPTURE |
                               FX_Z63_PRO_RES_APPLY_SET_TYPE |
                               FX_Z63_PRO_RES_APPLY_WRITER_INSTALL));
    CHECK(last_apply.saved_type == 2u && last_apply.saved_tone == 0u);
    for (uint32_t i = 0u; i < 60u && last_choice.value != 1u; ++i)
        invoke(FX_EVENT_TICK, 0u);
    CHECK(sim.file_type == 4u && sim.grade == 1u && sim.captured == 1u);
    CHECK(sim.saved_type == 2u && sim.saved_tone == 0u);
    CHECK(sim.writer_active == 1u &&
          sim.writer_slot == FX_Z63_PRO_RES_SLOT_OWN);
    CHECK(last_choice.value == 1u);
    CHECK((last_choice.flags & FX_UI_ENABLED) != 0u);
    CHECK(restore_calls == 0u);

    /* Re-selecting the same grade is a refresh, not another APPLY. */
    queue_ui(2u, FX_INPUT_ACCEPT, FX_Z63_PRO_RES_GRADE_422);
    tick(40u);
    CHECK(apply_calls == 1u);

    /* A mismatched readback fails verification and restores the snapshot. */
    apply_readback_mismatch = 1;
    queue_ui(2u, FX_INPUT_ACCEPT, PRC_GRADE_LT);
    for (uint32_t i = 0u; i < 80u &&
         (apply_calls < 2u || restore_calls == 0u); ++i)
        invoke(FX_EVENT_TICK, 0u);
    CHECK(apply_calls == 2u && restore_calls == 1u);
    CHECK(last_apply.grade == PRC_GRADE_LT);
    CHECK(last_restore.flags == (FX_Z63_PRO_RES_RESTORE_TYPE |
                                 FX_Z63_PRO_RES_RESTORE_WRITER_RESTORE |
                                 FX_Z63_PRO_RES_RESTORE_CLEAR_CAPTURE |
                                 FX_Z63_PRO_RES_RESTORE_RESET_GRADE));
    CHECK(last_restore.saved_type == 2u && last_restore.saved_tone == 0u);
    for (uint32_t i = 0u; i < 80u && last_choice.value != 0u; ++i)
        invoke(FX_EVENT_TICK, 0u);
    apply_readback_mismatch = 0;
    CHECK(sim.file_type == 2u && sim.tone == 0u && sim.captured == 0u);
    CHECK(sim.grade == FX_Z63_PRO_RES_GRADE_HQ);
    CHECK(sim.writer_active == 0u &&
          sim.writer_slot == FX_Z63_PRO_RES_SLOT_STOCK);
    CHECK(last_choice.value == 0u);

    /* Selecting Proxy after rollback applies cleanly from the fresh state. */
    queue_ui(2u, FX_INPUT_ACCEPT, PRC_GRADE_PROXY);
    for (uint32_t i = 0u; i < 80u &&
         (apply_calls < 3u || last_choice.value != 3u); ++i)
        invoke(FX_EVENT_TICK, 0u);
    CHECK(apply_calls == 3u);
    CHECK(last_apply.grade == PRC_GRADE_PROXY);
    CHECK(last_apply.flags == (FX_Z63_PRO_RES_APPLY_CAPTURE |
                               FX_Z63_PRO_RES_APPLY_SET_TYPE |
                               FX_Z63_PRO_RES_APPLY_WRITER_INSTALL));
    CHECK(sim.file_type == 4u && sim.grade == 3u && sim.captured == 1u);
    CHECK(sim.saved_type == 2u && sim.saved_tone == 0u);
    CHECK(last_choice.value == 3u);

    /* Recording and a foreign writer make the choice read-only. */
    sim.movie = 1u;
    for (uint32_t i = 0u; i < 60u &&
         (last_choice.flags & FX_UI_ENABLED) != 0u; ++i)
        invoke(FX_EVENT_TICK, 0u);
    CHECK((last_choice.flags & FX_UI_ENABLED) == 0u);
    queue_ui(2u, FX_INPUT_ACCEPT, PRC_GRADE_422);
    tick(40u);
    CHECK(apply_calls == 3u);
    sim.movie = 0u;
    for (uint32_t i = 0u; i < 60u &&
         (last_choice.flags & FX_UI_ENABLED) == 0u; ++i)
        invoke(FX_EVENT_TICK, 0u);
    CHECK((last_choice.flags & FX_UI_ENABLED) != 0u);
    sim.writer_slot = FX_Z63_PRO_RES_SLOT_FOREIGN;
    sim.writer_ready = 0u;
    for (uint32_t i = 0u; i < 60u &&
         (last_choice.flags & FX_UI_ENABLED) != 0u; ++i)
        invoke(FX_EVENT_TICK, 0u);
    CHECK((last_choice.flags & FX_UI_ENABLED) == 0u);
    queue_ui(2u, FX_INPUT_ACCEPT, PRC_GRADE_422);
    tick(40u);
    CHECK(apply_calls == 3u);
    sim.writer_slot = FX_Z63_PRO_RES_SLOT_OWN;
    sim.writer_ready = 1u;
    for (uint32_t i = 0u; i < 60u &&
         (last_choice.flags & FX_UI_ENABLED) == 0u; ++i)
        invoke(FX_EVENT_TICK, 0u);
    CHECK((last_choice.flags & FX_UI_ENABLED) != 0u);

    /* STOP restores before closing; a BUSY close is retried, not dropped. */
    reset_log();
    close_busy_left = 1u;
    invoke(FX_EVENT_STOP, 0u);
    for (uint32_t i = 0u; i < 60u && close_ok == 0u; ++i)
        invoke(FX_EVENT_TICK, 0u);
    CHECK(restore_calls == 2u);
    CHECK(close_calls == 2u && close_ok == 1u);
    CHECK(count_event(EV_RESTORE) == 1u);
    CHECK(count_event(EV_CLOSE) == 2u);
    uint32_t rest = UINT32_MAX, close = UINT32_MAX;
    for (uint32_t i = 0u; i < log_count; ++i) {
        if (log_events[i] == EV_RESTORE && rest == UINT32_MAX) rest = i;
        if (log_events[i] == EV_CLOSE && close == UINT32_MAX) close = i;
    }
    CHECK(rest < close);
    CHECK(sim.file_type == 2u && sim.tone == 0u && sim.captured == 0u);
    CHECK(sim.grade == FX_Z63_PRO_RES_GRADE_HQ);
    CHECK(sim.writer_active == 0u &&
          sim.writer_slot == FX_Z63_PRO_RES_SLOT_STOCK);
    CHECK(last_restore.flags == (FX_Z63_PRO_RES_RESTORE_TYPE |
                                 FX_Z63_PRO_RES_RESTORE_WRITER_RESTORE |
                                 FX_Z63_PRO_RES_RESTORE_CLEAR_CAPTURE |
                                 FX_Z63_PRO_RES_RESTORE_RESET_GRADE));
    const uint32_t logged = log_count;
    const uint32_t sequence = last_dispatched_sequence;
    tick(20u);
    CHECK(log_count == logged);
    CHECK(last_dispatched_sequence == sequence);
    CHECK(apply_calls == 3u);

    printf("prores_ctrl module contract: %d checks passed\n", checks_run);
    return 0;
}
