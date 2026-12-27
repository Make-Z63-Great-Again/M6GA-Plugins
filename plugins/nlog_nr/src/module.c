/*
 * nlog_nr runtime adapter.
 *
 * The tier, N-Log interlock, apply/readback and restore policy remains the
 * compiled nlog_nr_policy.c implementation. This file only translates those
 * decisions into bounded z63.tone / z63.log_curve / z63.menu / z63.gate /
 * z63.nlog_nr service calls. It holds no firmware address, frame offset,
 * route assembly, or card I/O.
 */

#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "fenestra_z63_menu3.h"
#include "nlog_nr_policy.h"
#include "m6ga_menu2_toggle.h"

static M6gaMenu2Toggle m2;
static const M6gaMenu2Spec k_m2_spec = {
    .row_id = "nlog_nr.gate",
    .gate_id = "item51.nlog_nr",
    .place = FX_Z63_MENU_PLACE_CAT_VIDEO,
    .order = 20,
    .title_zh = u"N-Log 降噪",
    .title_en = u"N-Log NR",
    .help_zh = u"调节 N-Log 视频高感降噪强度。",
    .help_en = u"Adjust N-Log high ISO NR.",
};

#define NLOG_NR_LEVEL_POLL_MS 2000u
#define NLOG_NR_RETRY_MS 500u
#define NLOG_NR_BUSY_RETRY_MS 250u
#define NLOG_NR_REQUEST_POLL_MS 250u
#define NLOG_NR_STOP_RESTORE_ATTEMPTS 3u

_Static_assert(FX_Z63_TONE_VERSION == 1u, "nlog_nr tone ABI");
_Static_assert(FX_Z63_LOG_CURVE_VERSION == 1u, "nlog_nr log curve ABI");
_Static_assert(FX_Z63_MENU_VERSION == 1u, "nlog_nr menu ABI");
_Static_assert(FX_Z63_GATE_VERSION == 1u, "nlog_nr gate ABI");
_Static_assert(FX_Z63_NLOG_NR_VERSION == 2u, "nlog_nr ABI");
_Static_assert(NLOG_NR_LOG_NLOG == FX_Z63_LOG_CURVE_NLOG,
               "nlog_nr N-Log type");
_Static_assert(NLOG_NR_LOG_SLOG3 == FX_Z63_LOG_CURVE_SLOG3,
               "nlog_nr S-Log3 type");
_Static_assert(NLOG_NR_LOG_LOG3G10 == FX_Z63_LOG_CURVE_LOG3G10,
               "nlog_nr Log3G10 type");

typedef enum {
    NLOG_NR_CALL_NONE = 0,
    NLOG_NR_CALL_OPEN_MENU,
    NLOG_NR_CALL_OPEN_TONE,
    NLOG_NR_CALL_OPEN_LOG,
    NLOG_NR_CALL_OPEN_NR,
    NLOG_NR_CALL_MENU_REGISTER,
    NLOG_NR_CALL_MENU_SHOW,
    NLOG_NR_CALL_MENU_UNREGISTER,
    NLOG_NR_CALL_MENU_DISPATCH,
    NLOG_NR_CALL_LEVEL_MENU_REG,
    NLOG_NR_CALL_LEVEL_MENU_UPD,
    NLOG_NR_CALL_LEVEL_MENU_POLL,
    NLOG_NR_CALL_LEVEL_MENU_UNREG,
    NLOG_NR_CALL_LEVEL_READ,
    NLOG_NR_CALL_LOG_DETECT,
    NLOG_NR_CALL_FILE_TYPE,
    NLOG_NR_CALL_TONE,
    NLOG_NR_CALL_LEVEL_BEFORE_APPLY,
    NLOG_NR_CALL_NR_APPLY,
    NLOG_NR_CALL_LEVEL_VERIFY,
    NLOG_NR_CALL_NR_RESTORE,
    NLOG_NR_CALL_RESTORE_VERIFY,
    NLOG_NR_CALL_CLOSE,
    NLOG_NR_CALL_CONFIGURE,
    NLOG_NR_CALL_TAKE_REQUEST
} nlog_nr_call;

typedef struct {
    FxSdkClient client;
    nlog_nr_call call;
    nlog_nr_state policy;
    uint32_t owner;
    uint32_t generation;
    int session_ready;
    uint64_t menu_binding;
    uint64_t tone_binding;
    uint64_t log_binding;
    uint64_t nr_binding;
    FxZ63NlogNrPlan sent_plan;
    int wire_sent;
    int menu_open;
    int tone_open;
    int log_open;
    int nr_open;
    uint32_t menu_handle;
    int menu_registered;
    int menu_visible;
    uint32_t level_handle;
    int level_registered;
    uint32_t level_shown;
    uint32_t level_vis_shown;
    uint32_t level_en_shown;
    int level_shown_valid;
    uint64_t level_menu_due;
    uint64_t level_poll_due;
    int gate_on;
    uint32_t desired_tier;
    int desired_valid;
    int apply_requested;
    int verify_pending;
    int plan_valid;
    uint32_t plan_tier;
    uint32_t plan_previous;
    uint32_t native_level;
    int native_valid;
    int log_checked;
    int restore_pending;
    int restore_force;
    uint32_t restore_attempts;
    int menu_dispatch_pending;
    uint32_t menu_event;
    uint32_t menu_value;
    int menu_value_valid;
    uint32_t menu_value_last;
    uint64_t wait_until;
    uint64_t menu_due;
    uint64_t tone_due;
    uint64_t log_due;
    uint64_t nr_due;
    uint64_t native_due;
    uint64_t request_due;
    int stopping;
    int stopped;
} nlog_nr_runtime;

static nlog_nr_runtime runtime;
static int policy_checked;

static uint64_t deadline(const FxServiceModule *api, uint32_t delay_ms)
{
    if (api->time_ms > UINT64_MAX - (uint64_t)delay_ms)
        return UINT64_MAX;
    return api->time_ms + (uint64_t)delay_ms;
}

static void schedule(const FxServiceModule *api, uint32_t delay_ms)
{
    runtime.wait_until = deadline(api, delay_ms);
}

static int submitted(FxResult result, nlog_nr_call call)
{
    if (result != FX_OK)
        return 0;
    runtime.call = call;
    return 1;
}

static uint32_t reply_u32(const FxServiceReply *reply)
{
    return (uint32_t)reply->data[0] |
           ((uint32_t)reply->data[1] << 8) |
           ((uint32_t)reply->data[2] << 16) |
           ((uint32_t)reply->data[3] << 24);
}

static int open_reply_ok(const FxServiceReply *reply)
{
    return reply->result == (uint32_t)FX_OK &&
           reply->value[0] != 0u &&
           reply->value[1] == (uint64_t)FX_BIND_DEVICE &&
           reply->value[2] == (uint64_t)FX_CALL_DEVICE;
}

__attribute__((unused)) static int submit_open_menu(const FxServiceModule *api)
{
    return submitted(fx_sdk_open(&runtime.client, api, FX_Z63_MENU_BINDING,
                                 FX_Z63_MENU_VERSION),
                     NLOG_NR_CALL_OPEN_MENU);
}

static int submit_open_tone(const FxServiceModule *api)
{
    return submitted(fx_sdk_open(&runtime.client, api, FX_Z63_TONE_BINDING,
                                 FX_Z63_TONE_VERSION),
                     NLOG_NR_CALL_OPEN_TONE);
}

static int submit_open_log(const FxServiceModule *api)
{
    return submitted(fx_sdk_open(&runtime.client, api,
                                 FX_Z63_LOG_CURVE_BINDING,
                                 FX_Z63_LOG_CURVE_VERSION),
                     NLOG_NR_CALL_OPEN_LOG);
}

static int submit_open_nr(const FxServiceModule *api)
{
    return submitted(fx_sdk_open(&runtime.client, api,
                                 FX_Z63_NLOG_NR_BINDING,
                                 FX_Z63_NLOG_NR_VERSION),
                     NLOG_NR_CALL_OPEN_NR);
}

__attribute__((unused)) static int submit_menu_register(const FxServiceModule *api)
{
    return submitted(fx_sdk_z63_menu_register(&runtime.client, api,
                                              runtime.menu_binding,
                                              m2.feature_code),
                     NLOG_NR_CALL_MENU_REGISTER);
}

__attribute__((unused)) static int submit_menu_show(const FxServiceModule *api)
{
    return submitted(fx_sdk_z63_menu_show(&runtime.client, api,
                                          runtime.menu_binding,
                                          runtime.menu_handle, 1u),
                     NLOG_NR_CALL_MENU_SHOW);
}

static int submit_menu_unregister(const FxServiceModule *api)
{
    return submitted(fx_sdk_z63_menu_unregister(&runtime.client, api,
                                                runtime.menu_binding,
                                                runtime.menu_handle),
                     NLOG_NR_CALL_MENU_UNREGISTER);
}

static int submit_menu_dispatch(const FxServiceModule *api)
{
    return submitted(fx_sdk_z63_menu_dispatch(
                         &runtime.client, api, runtime.menu_binding,
                         runtime.menu_handle, runtime.menu_event,
                         runtime.menu_value),
                     NLOG_NR_CALL_MENU_DISPATCH);
}

static void fill_nr_level_options(uint16_t out[FX_Z63_MENU2_OPTIONS][FX_Z63_MENU2_OPTION_UTF16])
{
    static const uint16_t *const k_opts[NLOG_NR_TIER_COUNT] = {
        u"关闭", u"低", u"标准", u"高",
    };
    for (uint32_t i = 0u; i < NLOG_NR_TIER_COUNT; ++i)
        mm2_copy_u16(out[i], FX_Z63_MENU2_OPTION_UTF16, k_opts[i]);
}

static uint32_t level_menu_value(void)
{
    if (runtime.native_valid && runtime.native_level < NLOG_NR_TIER_COUNT)
        return runtime.native_level;
    return NLOG_NR_TIER_OFF;
}

static uint32_t level_menu_visible(void)
{
    /* Keep slot.visible = 1 so Port's 2/0x117 page always collects the row even
     * when toggled while staying on 0x117; Port hides it via fx_z63_nlog_nr_menu_level. */
    return 1u;
}

static int level_menu_prereg_ok(void)
{
    /* Only pre-register once the Port proved feature code 40, gate value is
     * ready, and the gate row is registered. Older Ports must never show it. */
    return m2.menu_open && m2.menu_binding &&
           m2.feature_code == FX_Z63_NLOG_NR_GATE_CODE && m2.value_ready && m2.row_registered;
}

static uint32_t level_menu_enabled(void)
{
    return (runtime.gate_on && runtime.wire_sent && runtime.sent_plan.active &&
            runtime.native_valid && nlog_nr_active(&runtime.policy)) ? 1u : 0u;
}

static int submit_level_menu_reg(const FxServiceModule *api)
{
    FxZ63Menu3Insert ins;
    mm2_zero(&ins, (uint32_t)sizeof(ins));
    ins.size = (uint32_t)sizeof(ins);
    ins.version = FX_Z63_MENU3_VERSION;
    ins.group = 2u;
    ins.page_id = FX_Z63_M3_PAGE_VIDEO_TONE;
    ins.anchor_row_id = FX_Z63_M3_ROW_H265_NLOG;
    ins.position = FX_Z63_M3_POS_AFTER;
    ins.control = FX_Z63_MENU2_CONTROL_CHOICE;
    ins.order = 21;
    ins.option_count = NLOG_NR_TIER_COUNT;
    ins.value = level_menu_value();
    mm2_copy_id(ins.id, "nlog_nr.level");
    mm2_copy_u16(ins.title_zh, FX_Z63_MENU3_TITLE_UTF16, u"N-Log 降噪档位");
    mm2_copy_u16(ins.title_en, FX_Z63_MENU3_TITLE_UTF16, u"N-Log NR level");
    mm2_copy_u16(ins.help_zh, FX_Z63_MENU3_HELP_UTF16, u"调节 N-Log 高感降噪强度。");
    mm2_copy_u16(ins.help_en, FX_Z63_MENU3_HELP_UTF16, u"N-Log high ISO NR level.");
    fill_nr_level_options(ins.options);
    ins.cond[0].kind = FX_Z63_M3_COND_PARENT_ROW_EQ;
    ins.cond[0].value = FX_Z63_M3_ROW_PRORES_NLOG;
    ins.cond[1].kind = FX_Z63_M3_COND_PARENT_ROW_EQ;
    ins.cond[1].flags = FX_Z63_M3_COND_OR;
    ins.cond[1].value = FX_Z63_M3_ROW_H265_NLOG;
    ins.cond[2].kind = FX_Z63_M3_COND_FEATURE_GATE_ON;
    ins.cond[2].target = m2.feature_code;
    return submitted(fx_sdk_platform(&runtime.client, api, FX_BIND_CALL,
                                     m2.menu_binding,
                                     FX_Z63_M3_CMD(FX_Z63_MENU3_INSERT_ROW), 0u,
                                     &ins, (uint32_t)sizeof(ins)),
                     NLOG_NR_CALL_LEVEL_MENU_REG);
}

static int submit_level_menu_upd(const FxServiceModule *api)
{
    FxZ63Menu3SetValue sv = {runtime.level_handle, (int32_t)level_menu_value()};
    return submitted(fx_sdk_platform(&runtime.client, api, FX_BIND_CALL,
                                     m2.menu_binding,
                                     FX_Z63_M3_CMD(FX_Z63_MENU3_SET_VALUE), 0u,
                                     &sv, (uint32_t)sizeof(sv)),
                     NLOG_NR_CALL_LEVEL_MENU_UPD);
}

static int submit_level_menu_poll(const FxServiceModule *api)
{
    return submitted(fx_sdk_platform(&runtime.client, api, FX_BIND_CALL,
                                     m2.menu_binding,
                                     FX_Z63_M3_CMD(FX_Z63_MENU3_POLL_EVENT), 0u,
                                     0, 0u),
                     NLOG_NR_CALL_LEVEL_MENU_POLL);
}

static int submit_level_menu_unreg(const FxServiceModule *api)
{
    uint32_t h = runtime.level_handle;
    return submitted(fx_sdk_platform(&runtime.client, api, FX_BIND_CALL,
                                     m2.menu_binding,
                                     FX_Z63_M3_CMD(FX_Z63_MENU3_UNREGISTER), 0u,
                                     &h, (uint32_t)sizeof(h)),
                     NLOG_NR_CALL_LEVEL_MENU_UNREG);
}

static int submit_get(const FxServiceModule *api, uint32_t key, nlog_nr_call call)
{
    return submitted(fx_sdk_z63_tone(&runtime.client, api,
                                     runtime.tone_binding,
                                     FX_Z63_TONE_GET,
                                     key, 0u),
                     call);
}

static int submit_tone_get(const FxServiceModule *api, nlog_nr_call call)
{
    return submit_get(api, FX_Z63_TONE_KEY_NLOG_NR_LEVEL, call);
}

static int submit_log_detect(const FxServiceModule *api)
{
    return submitted(fx_sdk_z63_log_curve_detect(
                         &runtime.client, api, runtime.log_binding),
                     NLOG_NR_CALL_LOG_DETECT);
}

static int submit_nr_apply(const FxServiceModule *api, uint32_t tier)
{
    return submitted(fx_sdk_z63_tone(
                         &runtime.client, api, runtime.tone_binding,
                         FX_Z63_TONE_SET, FX_Z63_TONE_KEY_NLOG_NR_LEVEL, tier),
                     NLOG_NR_CALL_NR_APPLY);
}

static int submit_nr_restore(const FxServiceModule *api, uint32_t level)
{
    return submitted(fx_sdk_z63_tone(
                         &runtime.client, api, runtime.tone_binding,
                         FX_Z63_TONE_SET, FX_Z63_TONE_KEY_NLOG_NR_LEVEL, level),
                     NLOG_NR_CALL_NR_RESTORE);
}

static void build_hook_plan(FxZ63NlogNrPlan *plan)
{
    if (!plan)
        return;
    *plan = (FxZ63NlogNrPlan){0};
    plan->active = runtime.gate_on && !runtime.restore_pending && runtime.native_valid &&
                   nlog_nr_active(&runtime.policy) ? 1u : 0u;
    plan->r115_stock_result = NLOG_NR_STOCK_TONE_SHARED;
    plan->r115_key0 = NLOG_NR_TONE_KEY_H265;
    plan->r115_key1 = NLOG_NR_TONE_KEY_PRORES;
    plan->frame_tone = NLOG_NR_STOCK_TONE_SHARED;
    plan->file_type_key = NLOG_NR_FILE_TYPE_KEY;
    plan->file_type0 = NLOG_NR_FILE_H265;
    plan->file_type1 = NLOG_NR_FILE_PRORES;
    plan->level_key = FX_Z63_TONE_KEY_NLOG_NR_LEVEL;
    plan->level_count = NLOG_NR_TIER_COUNT;
    plan->rollback_valid = runtime.policy.saved_valid ? 1u : 0u;
    plan->rollback_level = runtime.policy.saved_level;
    plan->mirror_allowed = plan->active ? 1u : 0u;
    plan->mirror_selected = plan->active &&
                            runtime.policy.nlog_nr_selected ? 1u : 0u;
    plan->mirror_level = nlog_nr_selected_tier(&runtime.policy);
}

static int plan_same(const FxZ63NlogNrPlan *left,
                     const FxZ63NlogNrPlan *right)
{
    const uint32_t *a = (const uint32_t *)left;
    const uint32_t *b = (const uint32_t *)right;
    if (!left || !right)
        return 0;
    for (uint32_t i = 0u; i < (uint32_t)(sizeof(*left) / sizeof(uint32_t)); ++i)
        if (a[i] != b[i])
            return 0;
    return 1;
}

static int submit_configure(const FxServiceModule *api)
{
    FxZ63NlogNrPlan plan;
    build_hook_plan(&plan);
    if (!submitted(fx_sdk_z63_nlog_nr_configure(
                       &runtime.client, api, runtime.nr_binding, &plan),
                   NLOG_NR_CALL_CONFIGURE))
        return 0;
    runtime.sent_plan = plan;
    return 1;
}

static int submit_take_request(const FxServiceModule *api)
{
    return submitted(fx_sdk_z63_nlog_nr_take_request(
                         &runtime.client, api, runtime.nr_binding),
                     NLOG_NR_CALL_TAKE_REQUEST);
}

static void queue_menu_event(uint32_t event, uint32_t value)
{
    if (!runtime.menu_registered || !runtime.menu_visible)
        return;
    runtime.menu_dispatch_pending = 1;
    runtime.menu_event = event;
    runtime.menu_value = value;
}

static void sync_menu_value(void)
{
    uint32_t value = nlog_nr_selected_tier(&runtime.policy);
    if (value >= NLOG_NR_TIER_COUNT)
        value = NLOG_NR_TIER_OFF;
    if (runtime.menu_value_valid &&
        runtime.menu_value_last == value)
        return;
    runtime.menu_value_valid = 1;
    runtime.menu_value_last = value;
    queue_menu_event(FX_INPUT_CHANGE, value);
}

static void set_gate_on(void)
{
    runtime.gate_on = 1;
    runtime.policy = (nlog_nr_state){0};
    runtime.policy.master = 1u;
    runtime.policy.allow_nlog_nr = 1u;
    runtime.native_valid = 0;
    runtime.desired_valid = 0;
    runtime.apply_requested = 0;
    runtime.verify_pending = 0;
    runtime.plan_valid = 0;
    runtime.log_checked = 0;
    runtime.log_due = 0u;
    runtime.native_due = 0u;
    runtime.menu_value_valid = 0;
    runtime.wire_sent = 0;
    runtime.request_due = 0u;
}

static void set_gate_off(int restore)
{
    const int had_work = runtime.gate_on &&
                         (runtime.policy.saved_valid ||
                          runtime.policy.nlog_nr_selected ||
                          runtime.verify_pending || runtime.plan_valid);
    runtime.gate_on = 0;
    runtime.policy.master = 0u;
    runtime.policy.allow_nlog_nr = 0u;
    runtime.apply_requested = 0;
    runtime.verify_pending = 0;
    runtime.native_valid = 0;
    runtime.desired_valid = 0;
    runtime.native_due = 0u;
    runtime.menu_value_valid = 0;
    runtime.menu_due = 0u;
    runtime.wire_sent = 0;
    runtime.request_due = 0u;
    if (restore && had_work) {
        runtime.restore_pending = 1;
        runtime.restore_force = 1;
    }
}

static void finish_restore(const FxServiceModule *api)
{
    runtime.restore_pending = 0;
    runtime.restore_force = 0;
    runtime.restore_attempts = 0u;
    runtime.apply_requested = 0;
    runtime.verify_pending = 0;
    runtime.plan_valid = 0;
    runtime.native_valid = 0;
    runtime.desired_valid = 0;
    runtime.desired_tier = NLOG_NR_TIER_OFF;
    runtime.native_due = 0u;
    runtime.menu_value_valid = 0;
    runtime.wire_sent = 0;
    runtime.policy.nlog_nr = NLOG_NR_TIER_OFF;
    runtime.policy.nlog_nr_selected = 0u;
    runtime.wait_until = api->time_ms;
}

static void begin_stop(void)
{
    if (runtime.stopping)
        return;
    const int had_work = runtime.gate_on &&
                         (runtime.policy.saved_valid ||
                          runtime.policy.nlog_nr_selected ||
                          runtime.verify_pending || runtime.plan_valid);
    runtime.stopping = 1;
    runtime.apply_requested = 0;
    runtime.verify_pending = 0;
    runtime.policy.master = 0u;
    runtime.policy.allow_nlog_nr = 0u;
    if (had_work) {
        runtime.restore_pending = 1;
        runtime.restore_force = 1;
    }
    runtime.wait_until = 0u;
    runtime.wire_sent = 0;
}

static int select_tier(uint32_t tier)
{
    if (!runtime.gate_on || !runtime.wire_sent || !runtime.sent_plan.active ||
        !nlog_nr_active(&runtime.policy) || !nlog_nr_tier_valid(tier))
        return 0;
    runtime.desired_tier = tier;
    runtime.desired_valid = 1;
    runtime.apply_requested = 1;
    runtime.log_checked = 0;
    runtime.log_due = 0u;
    runtime.wait_until = 0u;
    return 1;
}

/* Keep every extracted policy branch linked and fail closed on ABI drift. */
static int policy_self_check(void)
{
    nlog_nr_state state = {0};
    uint32_t log_type = 99u;
    nlog_nr_apply_plan apply;
    nlog_nr_restore_plan restore;
    nlog_nr_frame_result frame;

    if (!nlog_nr_tier_valid(NLOG_NR_TIER_HIGH) ||
        nlog_nr_tier_valid(NLOG_NR_TIER_COUNT))
        return 0;
    if (!nlog_nr_file_type_supported(NLOG_NR_FILE_H265) ||
        !nlog_nr_file_type_supported(NLOG_NR_FILE_PRORES) ||
        nlog_nr_file_type_supported(6u))
        return 0;
    state.master = 1u;
    state.allow_nlog_nr = 1u;
    state.allow_log_type = 1u;
    state.log_type_selected = 1u;
    state.log_type = NLOG_NR_LOG_NLOG;
    if (!nlog_nr_log_type_effective(&state, &log_type) ||
        log_type != NLOG_NR_LOG_NLOG || !nlog_nr_active(&state))
        return 0;
    if (!nlog_nr_seed_from_native(&state, 1, NLOG_NR_TIER_LOW) ||
        nlog_nr_selected_tier(&state) != NLOG_NR_TIER_LOW)
        return 0;
    if (nlog_nr_r115_result(&state, NLOG_NR_TONE_H265,
                            NLOG_NR_STOCK_TONE_SHARED) != 0u)
        return 0;
    if (!nlog_nr_frame_should_apply(&state, 1, 1,
                                    NLOG_NR_STOCK_TONE_SHARED, 1,
                                    NLOG_NR_FILE_H265))
        return 0;
    frame = nlog_nr_frame_result_for(NLOG_NR_TIER_HIGH);
    if (frame.level != NLOG_NR_TIER_HIGH || frame.nr_enabled != 1u)
        return 0;
    apply = nlog_nr_plan_apply(&state, NLOG_NR_TIER_NORMAL, 0);
    if (apply.result != NLOG_NR_OK || !apply.read_current ||
        apply.tier != NLOG_NR_TIER_NORMAL)
        return 0;
    if (nlog_nr_check_write(1, 1, NLOG_NR_TIER_NORMAL, apply.tier) !=
        NLOG_NR_OK)
        return 0;
    if (!nlog_nr_apply_rollback(NLOG_NR_ERR_READBACK))
        return 0;
    nlog_nr_commit_apply(&state, NLOG_NR_TIER_LOW, apply.tier);
    if (!state.saved_valid || state.saved_level != NLOG_NR_TIER_LOW)
        return 0;
    restore = nlog_nr_plan_restore(&state);
    if (restore.result != NLOG_NR_OK || !restore.needs_write ||
        restore.level != NLOG_NR_TIER_LOW)
        return 0;
    if (nlog_nr_check_restore_write(&state, 1, 1, restore.level) !=
        NLOG_NR_OK)
        return 0;
    nlog_nr_commit_restore(&state);
    return !state.saved_valid;
}

static int step_restore(const FxServiceModule *api)
{
    if (!runtime.policy.saved_valid) {
        finish_restore(api);
        return 0;
    }
    if (runtime.nr_open && (!runtime.wire_sent || runtime.sent_plan.active)) {
        /* Never let a repeated restore turn into a fresh request after native input. */
        if (!submit_configure(api)) schedule(api, NLOG_NR_BUSY_RETRY_MS);
        return 1;
    }
    nlog_nr_restore_plan plan = nlog_nr_plan_restore(&runtime.policy);
    if (plan.result != NLOG_NR_OK) {
        schedule(api, NLOG_NR_BUSY_RETRY_MS);
        return 1;
    }
    if (!plan.needs_write && !runtime.restore_force) {
        finish_restore(api);
        return 0;
    }
    runtime.policy.saved_level = plan.level;
    if (!runtime.tone_open) {
        if (submit_open_tone(api))
            return 1;
        schedule(api, NLOG_NR_BUSY_RETRY_MS);
        return 1;
    }
    if (!submit_nr_restore(api, plan.level)) {
        schedule(api, NLOG_NR_BUSY_RETRY_MS);
        return 1;
    }
    return 1;
}

static void finish_probe(const FxServiceModule *api, int nlog)
{
    runtime.policy.allow_log_type = runtime.policy.log_type_selected = nlog ? 1u : 0u;
    runtime.policy.log_type = NLOG_NR_LOG_NLOG;
    runtime.log_checked = 1;
    runtime.log_due = deadline(api, NLOG_NR_LEVEL_POLL_MS);
    runtime.wait_until = api->time_ms;
}

static void handle_reply(const FxServiceModule *api,
                         const FxServiceReply *reply)
{
    const nlog_nr_call done = runtime.call;
    runtime.call = NLOG_NR_CALL_NONE;

    if (runtime.stopping &&
        done != NLOG_NR_CALL_OPEN_MENU &&
        done != NLOG_NR_CALL_OPEN_TONE &&
        done != NLOG_NR_CALL_OPEN_LOG &&
        done != NLOG_NR_CALL_OPEN_NR &&
        done != NLOG_NR_CALL_CONFIGURE &&
        done != NLOG_NR_CALL_CLOSE &&
        done != NLOG_NR_CALL_MENU_UNREGISTER &&
        done != NLOG_NR_CALL_LEVEL_MENU_UNREG &&
        done != NLOG_NR_CALL_NR_RESTORE &&
        done != NLOG_NR_CALL_RESTORE_VERIFY) {
        runtime.wait_until = api->time_ms;
        return;
    }

    if (reply->result == FX_STALE &&
        (done == NLOG_NR_CALL_LEVEL_MENU_REG ||
         done == NLOG_NR_CALL_LEVEL_MENU_UPD ||
         done == NLOG_NR_CALL_LEVEL_MENU_POLL ||
         done == NLOG_NR_CALL_LEVEL_MENU_UNREG)) {
        runtime.level_registered = 0;
        runtime.level_handle = 0u;
        runtime.level_shown_valid = 0;
        runtime.level_menu_due = deadline(api, NLOG_NR_RETRY_MS);
        runtime.wait_until = api->time_ms;
        return;
    }

    if (reply->result == FX_STALE && done != NLOG_NR_CALL_CLOSE) {
        /* Master-off detaches service resources even when the saved switch stays on. */
        set_gate_off(0);
        runtime.restore_pending = runtime.policy.saved_valid = 0;
        runtime.wait_until = api->time_ms;
        return;
    }
    switch (done) {
    case NLOG_NR_CALL_CLOSE:
        if (reply->result == FX_OK || reply->result == FX_STALE) {
            if (runtime.nr_open) runtime.nr_open = 0;
            else if (runtime.log_open) runtime.log_open = 0;
            else runtime.tone_open = 0;
        } else {
            schedule(api, NLOG_NR_BUSY_RETRY_MS);
        }
        break;
    case NLOG_NR_CALL_OPEN_MENU:
        if (open_reply_ok(reply)) {
            runtime.menu_binding = reply->value[0];
            runtime.menu_open = 1;
            runtime.menu_due = 0u;
            runtime.wait_until = api->time_ms;
        } else {
            runtime.menu_due = deadline(api, 1000u);
            runtime.wait_until = api->time_ms;
        }
        break;
    case NLOG_NR_CALL_OPEN_TONE:
        if (open_reply_ok(reply)) {
            runtime.tone_binding = reply->value[0];
            runtime.tone_open = 1;
            runtime.tone_due = 0u;
            runtime.wait_until = api->time_ms;
        } else {
            runtime.tone_due = deadline(api, NLOG_NR_RETRY_MS);
            schedule(api, 100u);
        }
        break;
    case NLOG_NR_CALL_OPEN_LOG:
        if (open_reply_ok(reply)) {
            runtime.log_binding = reply->value[0];
            runtime.log_open = 1;
            runtime.log_due = 0u;
            runtime.log_checked = 0;
            runtime.wait_until = api->time_ms;
        } else {
            runtime.log_open = 0;
            runtime.log_binding = 0u;
            runtime.log_checked = 1;
            runtime.log_due = deadline(api, NLOG_NR_LEVEL_POLL_MS);
            runtime.policy.allow_log_type = 0u;
            runtime.policy.log_type_selected = 0u;
            schedule(api, 100u);
        }
        break;
    case NLOG_NR_CALL_OPEN_NR:
        if (open_reply_ok(reply)) {
            runtime.nr_binding = reply->value[0];
            runtime.nr_open = 1;
            runtime.nr_due = 0u;
            runtime.wait_until = api->time_ms;
        } else {
            runtime.nr_due = deadline(api, NLOG_NR_RETRY_MS);
            schedule(api, 100u);
        }
        break;
    case NLOG_NR_CALL_CONFIGURE:
        if (reply->result == (uint32_t)FX_OK) {
            runtime.wire_sent = 1;
            runtime.request_due = api->time_ms;
        } else {
            runtime.wire_sent = 0;
            if (runtime.restore_pending &&
                ++runtime.restore_attempts >= NLOG_NR_STOP_RESTORE_ATTEMPTS) {
                /* Never issue a restore SET under an unconfirmed active plan.
                 * Closing the service hands its protected rollback to the Port. */
                runtime.policy.saved_valid = 0u;
                runtime.gate_on = 0;
                finish_restore(api);
            } else schedule(api, runtime.stopping ? 0u : NLOG_NR_BUSY_RETRY_MS);
        }
        break;
    case NLOG_NR_CALL_TAKE_REQUEST:
        if (reply->result == (uint32_t)FX_OK && reply->value[0] <= 3u) {
            (void)select_tier((uint32_t)reply->value[0]);
            runtime.request_due = 0u;
            runtime.wait_until = api->time_ms;
        } else if (reply->result == (uint32_t)FX_EMPTY) {
            runtime.request_due = deadline(api, NLOG_NR_REQUEST_POLL_MS);
            runtime.wait_until = api->time_ms;
        } else {
            runtime.request_due = deadline(api, NLOG_NR_RETRY_MS);
            schedule(api, NLOG_NR_BUSY_RETRY_MS);
        }
        break;
    case NLOG_NR_CALL_MENU_REGISTER:
        if (reply->result == (uint32_t)FX_OK &&
            reply->value[0] != 0u && reply->value[0] <= UINT32_MAX) {
            runtime.menu_handle = (uint32_t)reply->value[0];
            runtime.menu_registered = 1;
            runtime.menu_visible = 0;
            runtime.menu_due = 0u;
        } else if (reply->result == (uint32_t)FX_STATE) {
            runtime.menu_registered = 0;
            runtime.menu_handle = 0u;
            runtime.menu_due = deadline(api, 3000u);
        } else {
            runtime.menu_due = deadline(api, 1000u);
        }
        runtime.wait_until = api->time_ms;
        break;
    case NLOG_NR_CALL_MENU_SHOW:
        if (reply->result == (uint32_t)FX_OK) {
            runtime.menu_visible = 1;
            runtime.menu_due = deadline(api, 3000u);
            runtime.menu_value_valid = 0;
            sync_menu_value();
        } else if (reply->result == (uint32_t)FX_STALE) {
            runtime.menu_handle = 0u;
            runtime.menu_registered = 0;
            runtime.menu_visible = 0;
            runtime.menu_due = 0u;
        } else {
            runtime.menu_due = deadline(api, 1000u);
        }
        runtime.wait_until = api->time_ms;
        break;
    case NLOG_NR_CALL_MENU_UNREGISTER:
        if (reply->result == (uint32_t)FX_OK ||
            reply->result == (uint32_t)FX_STALE ||
            reply->result == (uint32_t)FX_CAPABILITY ||
            reply->result == (uint32_t)FX_ARGUMENT ||
            runtime.stopping) {
            runtime.menu_registered = 0;
            runtime.menu_visible = 0;
            runtime.menu_handle = 0u;
            runtime.menu_dispatch_pending = 0;
            runtime.menu_value_valid = 0;
            runtime.wait_until = api->time_ms;
        } else {
            runtime.menu_due = deadline(api, 300u);
            schedule(api, 300u);
        }
        break;
    case NLOG_NR_CALL_MENU_DISPATCH:
        runtime.menu_dispatch_pending = 0;
        if (reply->result == (uint32_t)FX_STALE) {
            runtime.menu_registered = 0;
            runtime.menu_visible = 0;
            runtime.menu_handle = 0u;
        }
        runtime.wait_until = api->time_ms;
        break;
    case NLOG_NR_CALL_LEVEL_MENU_REG:
        if (reply->result == (uint32_t)FX_OK &&
            reply->value[0] != 0u && reply->value[0] <= UINT32_MAX) {
            runtime.level_handle = (uint32_t)reply->value[0];
            runtime.level_registered = 1;
            runtime.level_shown = level_menu_value();
            runtime.level_vis_shown = level_menu_visible();
            runtime.level_en_shown = level_menu_enabled();
            runtime.level_shown_valid = 1;
            runtime.level_menu_due = 0u;
            runtime.level_poll_due = deadline(api, NLOG_NR_REQUEST_POLL_MS);
        } else {
            runtime.level_registered = 0;
            runtime.level_handle = 0u;
            runtime.level_shown_valid = 0;
            runtime.level_menu_due = deadline(api, 1000u);
        }
        runtime.wait_until = api->time_ms;
        break;
    case NLOG_NR_CALL_LEVEL_MENU_UPD:
        if (reply->result == (uint32_t)FX_OK) {
            runtime.level_shown = level_menu_value();
            runtime.level_vis_shown = level_menu_visible();
            runtime.level_en_shown = level_menu_enabled();
            runtime.level_shown_valid = 1;
        } else {
            runtime.level_shown_valid = 0;
            runtime.level_menu_due = deadline(api, NLOG_NR_RETRY_MS);
        }
        runtime.wait_until = api->time_ms;
        break;
    case NLOG_NR_CALL_LEVEL_MENU_POLL: {
        if (reply->result == (uint32_t)FX_OK && reply->bytes == sizeof(FxZ63Menu3Event)) {
            FxZ63Menu3Event ev;
            uint8_t *dst = (uint8_t *)&ev;
            for (uint32_t i = 0u; i < sizeof(ev); ++i) dst[i] = reply->data[i];
            if (ev.handle == runtime.level_handle &&
                (ev.kind == FX_Z63_M3_EV_CHOICE || ev.kind == FX_Z63_M3_EV_ROW_CLICK) &&
                ev.value < NLOG_NR_TIER_COUNT) {
                (void)select_tier(ev.value);
            }
        }
        runtime.level_poll_due = deadline(api, NLOG_NR_REQUEST_POLL_MS);
        runtime.wait_until = api->time_ms;
        break;
    }
    case NLOG_NR_CALL_LEVEL_MENU_UNREG:
        runtime.level_registered = 0;
        runtime.level_handle = 0u;
        runtime.level_shown_valid = 0;
        runtime.wait_until = api->time_ms;
        break;
    case NLOG_NR_CALL_LEVEL_READ:
        if (reply->result == (uint32_t)FX_OK && reply->bytes == 4u) {
            const uint32_t value = reply_u32(reply);
            runtime.native_level = value;
            runtime.native_valid = nlog_nr_tier_valid(value);
            if (runtime.native_valid && !runtime.apply_requested) {
                /* A later stock selection supersedes the previous temporary override. */
                if (runtime.policy.saved_valid && value != runtime.policy.nlog_nr)
                    nlog_nr_commit_restore(&runtime.policy);
                (void)nlog_nr_seed_from_native(
                    &runtime.policy, runtime.native_valid, value);
                runtime.desired_tier =
                    nlog_nr_selected_tier(&runtime.policy);
                runtime.desired_valid = 1;
            }
            runtime.native_due = deadline(api, NLOG_NR_LEVEL_POLL_MS);
            runtime.wait_until = api->time_ms;
            sync_menu_value();
        } else {
            runtime.native_valid = 0;
            runtime.native_due = deadline(api, NLOG_NR_RETRY_MS);
            runtime.wait_until = api->time_ms;
        }
        break;
    case NLOG_NR_CALL_LOG_DETECT:
        /* The curve can be stock even in SDR. Check the current codec's tone too. */
        if (reply->result == FX_OK && !reply->bytes && reply->value[0] == NLOG_NR_LOG_NLOG &&
            submit_get(api, FX_Z63_TONE_KEY_FILE_TYPE, NLOG_NR_CALL_FILE_TYPE))
            break;
        finish_probe(api, 0);
        break;
    case NLOG_NR_CALL_FILE_TYPE:
        if (reply->result == FX_OK && reply->bytes == 4u &&
            nlog_nr_file_type_supported(reply_u32(reply))) {
            const uint32_t key = reply_u32(reply) == NLOG_NR_FILE_H265 ?
                FX_Z63_TONE_KEY_TONE_H265 : FX_Z63_TONE_KEY_TONE_PRORES;
            if (submit_get(api, key, NLOG_NR_CALL_TONE)) break;
        }
        finish_probe(api, 0);
        break;
    case NLOG_NR_CALL_TONE:
        finish_probe(api, reply->result == FX_OK && reply->bytes == 4u &&
                     reply_u32(reply) == NLOG_NR_STOCK_TONE_SHARED);
        break;
    case NLOG_NR_CALL_LEVEL_BEFORE_APPLY:
        if (reply->result == (uint32_t)FX_OK && reply->bytes == 4u) {
            const uint32_t value = reply_u32(reply);
            runtime.native_level = value;
            runtime.native_valid = nlog_nr_tier_valid(value);
            runtime.plan_previous = value;
            if (!runtime.native_valid) {
                queue_menu_event(FX_INPUT_CANCEL, NLOG_NR_TIER_OFF);
                runtime.policy.nlog_nr = NLOG_NR_TIER_OFF;
                runtime.policy.nlog_nr_selected = 0u;
                runtime.desired_tier = NLOG_NR_TIER_OFF;
                runtime.desired_valid = 1;
                runtime.apply_requested = 0;
                runtime.wait_until = api->time_ms;
                break;
            }
            if (value == runtime.desired_tier &&
                !runtime.verify_pending) {
                runtime.apply_requested = 0;
                queue_menu_event(FX_INPUT_ACCEPT, value);
                runtime.wait_until = api->time_ms;
                break;
            }
            nlog_nr_apply_plan plan = nlog_nr_plan_apply(
                &runtime.policy, runtime.desired_tier, 0);
            if (plan.result == NLOG_NR_OK && plan.read_current) {
                runtime.plan_tier = plan.tier;
                runtime.plan_valid = 1;
                if (!runtime.policy.saved_valid) {
                    runtime.policy.saved_level = value;
                    runtime.policy.saved_valid = 1u;
                }
                if (!submit_nr_apply(api, plan.tier))
                    schedule(api, NLOG_NR_BUSY_RETRY_MS);
            } else if (plan.result == NLOG_NR_ERR_INACTIVE) {
                queue_menu_event(FX_INPUT_CANCEL, value);
                runtime.policy.nlog_nr = value;
                runtime.policy.nlog_nr_selected = 1u;
                runtime.desired_tier = value;
                runtime.desired_valid = 1;
                runtime.apply_requested = 0;
                runtime.log_checked = 0;
                runtime.log_due = deadline(api, NLOG_NR_RETRY_MS);
                runtime.wait_until = api->time_ms;
            } else if (plan.result == NLOG_NR_ERR_BUSY) {
                schedule(api, NLOG_NR_BUSY_RETRY_MS);
            } else {
                queue_menu_event(FX_INPUT_CANCEL, value);
                runtime.policy.nlog_nr = value;
                runtime.policy.nlog_nr_selected = 1u;
                runtime.desired_tier = value;
                runtime.desired_valid = 1;
                runtime.apply_requested = 0;
                schedule(api, NLOG_NR_RETRY_MS);
            }
        } else {
            runtime.native_valid = 0;
            runtime.native_due = deadline(api, NLOG_NR_BUSY_RETRY_MS);
            schedule(api, NLOG_NR_BUSY_RETRY_MS);
        }
        break;
    case NLOG_NR_CALL_NR_APPLY:
        if (reply->result == (uint32_t)FX_OK) {
            runtime.verify_pending = 1;
            if (!submit_tone_get(api, NLOG_NR_CALL_LEVEL_VERIFY))
                schedule(api, 100u);
        } else if (reply->result == (uint32_t)FX_CAPABILITY ||
                   reply->result == (uint32_t)FX_BUSY ||
                   reply->result == (uint32_t)FX_INTERRUPTED ||
                   reply->result == (uint32_t)FX_STATE) {
            runtime.apply_requested = 1;
            runtime.log_checked = 0;
            runtime.log_due = deadline(api, 350u);
            queue_menu_event(FX_INPUT_CANCEL,
                             runtime.native_valid
                                 ? runtime.native_level
                                 : NLOG_NR_TIER_OFF);
            schedule(api, reply->result == (uint32_t)FX_BUSY
                              ? 100u
                              : 350u);
        } else {
            const nlog_nr_result check = nlog_nr_check_write(
                0, 0, 0u, runtime.plan_tier);
            runtime.plan_valid = 0;
            runtime.apply_requested = 0;
            if (nlog_nr_apply_rollback(check)) {
                runtime.restore_pending = 1;
                runtime.restore_force = 1;
            }
            if (runtime.native_valid) {
                runtime.policy.nlog_nr = runtime.native_level;
                runtime.policy.nlog_nr_selected = 1u;
                runtime.desired_tier = runtime.native_level;
            }
            queue_menu_event(FX_INPUT_CANCEL,
                             runtime.native_valid
                                 ? runtime.native_level
                                 : NLOG_NR_TIER_OFF);
            schedule(api, NLOG_NR_RETRY_MS);
        }
        break;
    case NLOG_NR_CALL_LEVEL_VERIFY:
        if (reply->result == (uint32_t)FX_OK && reply->bytes == 4u) {
            const uint32_t value = reply_u32(reply);
            const nlog_nr_result check = nlog_nr_check_write(
                1, nlog_nr_tier_valid(value), value, runtime.plan_tier);
            if (check == NLOG_NR_OK) {
                nlog_nr_commit_apply(&runtime.policy,
                                     runtime.plan_previous,
                                     runtime.plan_tier);
                runtime.native_level = value;
                runtime.native_valid = 1;
                runtime.desired_tier = runtime.plan_tier;
                runtime.desired_valid = 1;
                runtime.apply_requested = 0;
                runtime.verify_pending = 0;
                runtime.plan_valid = 0;
                runtime.native_due = deadline(api, NLOG_NR_LEVEL_POLL_MS);
                const uint32_t effective =
                    nlog_nr_selected_tier(&runtime.policy);
                runtime.menu_value_valid = 1;
                runtime.menu_value_last = effective;
                queue_menu_event(FX_INPUT_ACCEPT, effective);
                runtime.wait_until = api->time_ms;
            } else if (nlog_nr_apply_rollback(check)) {
                runtime.plan_valid = 0;
                runtime.verify_pending = 0;
                runtime.apply_requested = 0;
                runtime.restore_pending = 1;
                runtime.restore_force = 1;
                if (runtime.native_valid) {
                    runtime.policy.nlog_nr = runtime.native_level;
                    runtime.policy.nlog_nr_selected = 1u;
                    runtime.desired_tier = runtime.native_level;
                }
                queue_menu_event(FX_INPUT_CANCEL,
                                 runtime.native_valid
                                     ? runtime.native_level
                                     : NLOG_NR_TIER_OFF);
                runtime.wait_until = api->time_ms;
            }
        } else {
            runtime.verify_pending = 0;
            runtime.restore_pending = 1;
            runtime.native_valid = 0;
        }
        break;
    case NLOG_NR_CALL_NR_RESTORE:
    case NLOG_NR_CALL_RESTORE_VERIFY:
        if (done == NLOG_NR_CALL_NR_RESTORE && reply->result == FX_OK &&
            submit_tone_get(api, NLOG_NR_CALL_RESTORE_VERIFY))
            break;
        if (done == NLOG_NR_CALL_RESTORE_VERIFY && reply->result == FX_OK &&
            reply->bytes == 4u && nlog_nr_check_restore_write(
                &runtime.policy, 1, 1, reply_u32(reply)) == NLOG_NR_OK) {
            nlog_nr_commit_restore(&runtime.policy);
            finish_restore(api);
        } else {
            ++runtime.restore_attempts;
            if (runtime.restore_attempts >= NLOG_NR_STOP_RESTORE_ATTEMPTS) {
                /* Retire the lease. Port owns any unconfirmed rollback across detach. */
                runtime.policy.saved_valid = 0u;
                runtime.gate_on = 0;
                finish_restore(api);
            } else {
                schedule(api, runtime.stopping ? 0u : 350u);
            }
        }
        break;
    default:
        runtime.wait_until = api->time_ms;
        break;
    }
}

static void close_next_binding(const FxServiceModule *api)
{
    uint64_t binding = runtime.nr_open ? runtime.nr_binding :
                       runtime.log_open ? runtime.log_binding :
                       runtime.tone_open ? runtime.tone_binding : 0u;
    if (binding)
        (void)submitted(fx_sdk_platform(&runtime.client, api, FX_BIND_CLOSE,
                                        binding, 0u, 0u, 0, 0u), NLOG_NR_CALL_CLOSE);
}

static void step_normal(const FxServiceModule *api)
{
    const uint64_t now = api->time_ms;

    if (runtime.gate_on && (!m2.value_ready || !m2.gate_value))
        set_gate_off(1);
    if (runtime.restore_pending) {
        (void)step_restore(api);
        return;
    }
    if (!runtime.gate_on && !runtime.nr_open && !runtime.log_open && !runtime.tone_open &&
        m2.value_ready && m2.gate_value)
        set_gate_on();
    if (!runtime.gate_on) {
        if (runtime.menu_registered &&
            runtime.menu_due <= now) {
            if (submit_menu_unregister(api))
                return;
            runtime.menu_due = deadline(api, 300u);
        }
        if (level_menu_prereg_ok() && !runtime.level_registered &&
            runtime.level_menu_due <= now) {
            if (submit_level_menu_reg(api))
                return;
            runtime.level_menu_due = deadline(api, 1000u);
            return;
        }
        if (m2.menu_open && m2.menu_binding && runtime.level_registered &&
            runtime.level_menu_due <= now &&
            (!runtime.level_shown_valid ||
             runtime.level_shown != level_menu_value())) {
            if (submit_level_menu_upd(api))
                return;
            runtime.level_menu_due = deadline(api, NLOG_NR_RETRY_MS);
            return;
        }
        /* Closing the NR lease also removes its active frame policy. */
        close_next_binding(api);
        return;
    }
    if (level_menu_prereg_ok() && !runtime.level_registered &&
        runtime.level_menu_due <= now) {
        if (submit_level_menu_reg(api))
            return;
        runtime.level_menu_due = deadline(api, 1000u);
        return;
    }
    if (m2.menu_open && m2.menu_binding && runtime.level_registered &&
        runtime.level_menu_due <= now &&
        (!runtime.level_shown_valid ||
         runtime.level_shown != level_menu_value())) {
        if (submit_level_menu_upd(api))
            return;
        runtime.level_menu_due = deadline(api, NLOG_NR_RETRY_MS);
        return;
    }
    if (!runtime.tone_open) {
        if (runtime.tone_due <= now) {
            if (submit_open_tone(api))
                return;
            runtime.tone_due = deadline(api, NLOG_NR_RETRY_MS);
        }
        return;
    }
    if (runtime.verify_pending) {
        if (submit_tone_get(api, NLOG_NR_CALL_LEVEL_VERIFY))
            return;
        schedule(api, 100u);
        return;
    }
    if (runtime.log_due <= now) {
        runtime.log_checked = 0;
        if (!runtime.log_open) {
            if (submit_open_log(api))
                return;
            runtime.log_due = deadline(api, NLOG_NR_RETRY_MS);
            schedule(api, 100u);
            return;
        }
        if (submit_log_detect(api))
            return;
        runtime.log_due = deadline(api, NLOG_NR_RETRY_MS);
        schedule(api, 100u);
        return;
    }
    if (!runtime.log_checked) {
        if (runtime.log_open)
            return;
        runtime.policy.allow_log_type = 0u;
        runtime.policy.log_type_selected = 0u;
        runtime.log_checked = 1;
    }
    if (!nlog_nr_active(&runtime.policy) || !runtime.native_valid) {
        if (runtime.nr_open && (runtime.sent_plan.active || !runtime.wire_sent)) {
            if (!submit_configure(api)) schedule(api, NLOG_NR_BUSY_RETRY_MS);
            return;
        }
        if (runtime.policy.saved_valid) {
            runtime.restore_pending = 1;
            (void)step_restore(api);
            return;
        }
        if (!nlog_nr_active(&runtime.policy)) {
            runtime.apply_requested = runtime.desired_valid = runtime.native_valid = 0;
            runtime.native_due = 0u;
            return;
        }
    }
    if (!runtime.native_valid || runtime.native_due <= now) {
        if (runtime.native_due <= now) {
            if (submit_tone_get(api, NLOG_NR_CALL_LEVEL_READ))
                return;
            runtime.native_due = deadline(api, 300u);
        }
        schedule(api, 100u);
        return;
    }

    FxZ63NlogNrPlan plan;
    build_hook_plan(&plan);
    if (!runtime.wire_sent || !plan_same(&plan, &runtime.sent_plan)) {
        if (!runtime.nr_open) {
            if (runtime.nr_due <= now) {
                if (submit_open_nr(api))
                    return;
                runtime.nr_due = deadline(api, NLOG_NR_RETRY_MS);
            }
            schedule(api, 100u);
            return;
        }
        if (submit_configure(api)) {
            runtime.request_due = deadline(api, 100u);
            schedule(api, 50u);
            return;
        }
        schedule(api, NLOG_NR_BUSY_RETRY_MS);
        return;
    }
    if (!runtime.apply_requested && runtime.request_due <= now) {
        if (submit_take_request(api)) {
            runtime.request_due = deadline(api, NLOG_NR_REQUEST_POLL_MS);
            schedule(api, 50u);
            return;
        }
        runtime.request_due = deadline(api, NLOG_NR_BUSY_RETRY_MS);
        schedule(api, 50u);
        return;
    }
    if (!runtime.apply_requested && m2.menu_open && m2.menu_binding &&
        runtime.level_registered && runtime.level_poll_due <= now) {
        if (submit_level_menu_poll(api)) {
            runtime.level_poll_due = deadline(api, NLOG_NR_REQUEST_POLL_MS);
            return;
        }
        runtime.level_poll_due = deadline(api, NLOG_NR_BUSY_RETRY_MS);
        return;
    }

    if (!runtime.desired_valid) {
        runtime.desired_tier =
            nlog_nr_selected_tier(&runtime.policy);
        runtime.desired_valid = 1;
    }
    if (runtime.apply_requested) {
        if (!runtime.nr_open) {
            if (runtime.nr_due <= now) {
                if (submit_open_nr(api))
                    return;
                runtime.nr_due = deadline(api, NLOG_NR_RETRY_MS);
            }
            schedule(api, 100u);
            return;
        }
        if (submit_tone_get(api, NLOG_NR_CALL_LEVEL_BEFORE_APPLY))
            return;
        runtime.native_due = deadline(api, 300u);
        schedule(api, 100u);
        return;
    }
    runtime.apply_requested = 0;
    sync_menu_value();
    if (runtime.menu_dispatch_pending) {
        if (submit_menu_dispatch(api))
            return;
        runtime.menu_dispatch_pending = 0;
        schedule(api, 100u);
    }
}

static void step_stop(const FxServiceModule *api)
{
    if (runtime.stopped)
        return;
    if (runtime.restore_pending && step_restore(api))
        return;
    if (runtime.nr_open || runtime.log_open || runtime.tone_open) {
        close_next_binding(api);
        return;
    }
    if (runtime.level_registered && m2.menu_open && m2.menu_binding) {
        if (submit_level_menu_unreg(api))
            return;
        schedule(api, 100u);
        return;
    }
    if (runtime.menu_registered) {
        if (submit_menu_unregister(api))
            return;
        schedule(api, 100u);
        return;
    }
    runtime.stopped = 1;
}

static void reset_session(const FxServiceModule *api)
{
    runtime = (nlog_nr_runtime){0};
    runtime.owner = api->owner;
    runtime.generation = api->generation;
    runtime.session_ready = 1;
}

int fenestra_module_entry(const FxModuleServices *base)
{
    if (!base || base->abi != FX_ABI ||
        base->bytes < (uint32_t)sizeof(FxServiceModule))
        return FX_ARGUMENT;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange)
        return FX_ARGUMENT;
    const uint32_t required =
        FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    if ((api->capabilities & required) != required)
        return FX_CAPABILITY;
    if (!policy_checked) {
        if (!policy_self_check())
            return FX_INTEGRITY;
        policy_checked = 1;
    }
    if (!runtime.session_ready || runtime.owner != api->owner ||
        runtime.generation != api->generation)
        reset_session(api);

    if (api->event == FX_EVENT_STOP) {
        if (!runtime.stopping && !api->exchange->reply.sequence) {
            /* The first grace step may wipe the previous reply. A SET may
             * already have taken effect, so preserve the saved level. */
            runtime.client.pending = 0u;
            runtime.call = NLOG_NR_CALL_NONE;
        }
        begin_stop();
    } else if (api->event == FX_EVENT_ACTION) {
        (void)select_tier(api->event_value);
    }

    if (runtime.client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&runtime.client, api, &reply);
        if (taken == FX_BUSY)
            return 0;
        if (taken != FX_OK) {
            runtime.client.pending = 0u;
            runtime.call = NLOG_NR_CALL_NONE;
            schedule(api, NLOG_NR_BUSY_RETRY_MS);
            return 0;
        }
        handle_reply(api, &reply);
        if (!runtime.stopping || runtime.client.pending) return 0;
    }
    if ((!runtime.stopping || api->exchange->reply.sequence) && mm2_waiting(&m2, api))
        return 0;
    if (!runtime.stopping && runtime.wait_until > api->time_ms)
        return 0;
    if (runtime.stopping) {
        step_stop(api);
        return 0;
    }
    if (mm2_step(&m2, &runtime.client, api, &k_m2_spec))
        return 0;
    step_normal(api);
    return 0;
}
