/* ProRes grade control plugin for C2.01.
 *
 * Enabling the module only opens z63.prores/v2, publishes policy and shows a
 * readback-backed UI. It never changes the camera format until the user picks
 * a grade. Port owns the privileged stock getters/setters and writer hooks.
 */
#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "prc_policy.h"
#include "prc_record_policy.h"

_Static_assert(sizeof(prc_policy_config_t) + sizeof(uint32_t) ==
               sizeof(FxZ63ProResPolicySet), "ProRes policy wire layout");
_Static_assert(sizeof(prc_record_policy_config_t) + sizeof(uint32_t) ==
               sizeof(FxZ63RecordPolicySet), "record policy wire layout");

enum {
    PH_BOOT = 0,
    PH_OPEN_WAIT,
    PH_OPEN_STATUS_WAIT,
    PH_POLICY_WAIT,
    PH_RECORD_OPEN_WAIT,
    PH_RECORD_OPEN_RETRY,
    PH_RECORD_STATUS_WAIT,
    PH_RECORD_POLICY_WAIT,
    PH_MENU_OPEN_WAIT,
    PH_M2_REG_WAIT,
    PH_M2_UPD_WAIT,
    PH_EVENTS_SUBMIT,
    PH_EVENTS_WAIT,
    PH_POLL_STATUS_WAIT,
    PH_APPLY_WAIT,
    PH_VERIFY_WAIT,
    PH_POST_VERIFY_WAIT,
    PH_RESTORE_WAIT,
    PH_CLOSE_AFTER_ERROR_WAIT,
    PH_CLOSE_RECORD_AFTER_ERROR_WAIT,
    PH_STOP_RESTORE_WAIT,
    PH_STOP_CLOSE_WAIT,
    PH_STOP_RECORD_CLOSE_WAIT,
    PH_STOPPED,
};

enum {
    UI_PAGE_ID = 1u,
    UI_CHOICE_ID = 2u,
};
enum { DESIRED_NONE = UINT32_MAX };

static FxSdkClient client;
static uint64_t binding;
static uint64_t record_binding;
static uint64_t menu_binding;
static uint32_t m2_handle;
static uint32_t m2_shown_valid;
static uint32_t phase;
static uint32_t revision;
static uint32_t record_revision;
static uint32_t ui_caps;
static uint32_t ui_choice_ready;
static uint32_t shown_value;
static uint32_t shown_enabled;
static uint32_t want_value;
static uint32_t want_enabled;
static uint32_t desired_grade = DESIRED_NONE;
static uint64_t next_retry_ms;
static uint64_t next_status_ms;
static uint32_t stop_requested;
static prc_state policy;
static FxZ63ProResStatus status;
static FxZ63RecordStatus record_status;

static const char *const grade_labels[PRC_GRADE_COUNT] = {
    "422 HQ", "422", "422 LT", "422 Proxy",
};

static void copy_text(char *dst, uint32_t capacity, const char *src) {
    uint32_t i = 0u;
    if (!dst || !capacity)
        return;
    while (src && src[i] && i + 1u < capacity) {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = 0;
}

static uint32_t read_u32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void load_status(const FxZ63ProResStatus *s) {
    policy.file_type = s->file_type;
    policy.tone = s->tone;
    policy.movie = s->movie;
    policy.writer_slot = (prc_slot)s->writer_slot;
    policy.writer_ready = s->writer_ready ? 1 : 0;
    policy.writer_active = s->writer_active ? 1 : 0;
    policy.master = 1;
    policy.admitted = 1;
    policy.captured = s->captured ? 1 : 0;
    policy.pending = s->pending ? 1 : 0;
    policy.saved_type = s->saved_type;
    policy.saved_tone = s->saved_tone;
    policy.grade = s->captured ? (s->grade & 3u) : PRC_GRADE_HQ;
}

static int status_reply_ok(const FxServiceReply *reply) {
    return reply->result == (uint32_t)FX_OK &&
           reply->bytes == (uint32_t)sizeof(status);
}

static int parse_status(const FxServiceReply *reply) {
    if (!status_reply_ok(reply))
        return 0;
    {
        const uint8_t *src = reply->data;
        uint8_t *dst = (uint8_t *)&status;
        for (uint32_t i = 0u; i < (uint32_t)sizeof(status); ++i)
            dst[i] = src[i];
    }
    revision = status.revision;
    load_status(&status);
    return 1;
}

static int submit_open(const FxServiceModule *api) {
    if (fx_sdk_open(&client, api, FX_Z63_PRO_RES_BINDING,
                    FX_Z63_PRO_RES_VERSION) != FX_OK)
        return 0;
    phase = PH_OPEN_WAIT;
    return 1;
}

static int submit_status(const FxServiceModule *api, uint32_t next_phase) {
    if (fx_sdk_z63_prores_status(&client, api, binding) != FX_OK)
        return 0;
    phase = next_phase;
    return 1;
}

static int submit_policy(const FxServiceModule *api) {
    prc_policy_config_t config;
    if (!prc_policy_config(&config))
        return 0;
    FxZ63ProResPolicySet set = {0};
    set.expected_revision = revision;
    const uint8_t *src = (const uint8_t *)&config;
    uint8_t *dst = (uint8_t *)&set + sizeof(set.expected_revision);
    for (uint32_t i = 0u; i < (uint32_t)sizeof(config); ++i)
        dst[i] = src[i];
    if (fx_sdk_z63_prores_policy(&client, api, binding, &set) != FX_OK)
        return 0;
    phase = PH_POLICY_WAIT;
    return 1;
}

static int parse_record_status(const FxServiceReply *reply) {
    if (reply->result != (uint32_t)FX_OK ||
        reply->bytes != (uint32_t)sizeof(record_status))
        return 0;
    for (uint32_t i = 0u; i < (uint32_t)sizeof(record_status); ++i)
        ((uint8_t *)&record_status)[i] = reply->data[i];
    record_revision = record_status.revision;
    return 1;
}

static int submit_record_open(const FxServiceModule *api) {
    if (fx_sdk_open(&client, api, FX_Z63_RECORD_BINDING,
                    FX_Z63_RECORD_VERSION) != FX_OK)
        return 0;
    phase = PH_RECORD_OPEN_WAIT;
    return 1;
}

static void schedule_record_open(const FxServiceModule *api, uint32_t delay) {
    record_binding = 0u;
    phase = PH_RECORD_OPEN_RETRY;
    next_retry_ms = api->time_ms + delay;
}

static int submit_record_status(const FxServiceModule *api, uint32_t next_phase) {
    if (fx_sdk_z63_record_status(&client, api, record_binding) != FX_OK)
        return 0;
    phase = next_phase;
    return 1;
}

static int submit_record_policy(const FxServiceModule *api) {
    prc_record_policy_config_t config;
    if (!prc_record_policy_config(&config))
        return 0;
    FxZ63RecordPolicySet set = {0};
    set.expected_revision = record_revision;
    const uint8_t *src = (const uint8_t *)&config;
    uint8_t *dst = (uint8_t *)&set + sizeof(set.expected_revision);
    for (uint32_t i = 0u; i < (uint32_t)sizeof(config); ++i)
        dst[i] = src[i];
    if (fx_sdk_z63_record_policy(&client, api, record_binding, &set) != FX_OK)
        return 0;
    phase = PH_RECORD_POLICY_WAIT;
    return 1;
}

static const uint16_t k_prc_title_zh[] = {'P','r','o','R','e','s',' ',0x6863u,0x4f4du,0u}; /* ProRes 档位 */
static const uint16_t k_prc_title_en[] = {'P','r','o','R','e','s',' ','G','r','a','d','e',0u};
static const uint16_t k_prc_opt0[] = {'H','Q',0u};
static const uint16_t k_prc_opt1[] = {'4','2','2',0u};
static const uint16_t k_prc_opt2[] = {'L','T',0u};
static const uint16_t k_prc_opt3[] = {'P','r','o','x','y',0u};

static void copy_u16_p(uint16_t *dst, uint32_t cap, const uint16_t *src) {
    uint32_t i = 0u;
    while (i + 1u < cap && src && src[i]) { dst[i] = src[i]; ++i; }
    while (i < cap) dst[i++] = 0u;
}

static void prc_fill_opts(uint16_t opts[FX_Z63_MENU2_OPTIONS][FX_Z63_MENU2_OPTION_UTF16]) {
    copy_u16_p(opts[0], FX_Z63_MENU2_OPTION_UTF16, k_prc_opt0);
    copy_u16_p(opts[1], FX_Z63_MENU2_OPTION_UTF16, k_prc_opt1);
    copy_u16_p(opts[2], FX_Z63_MENU2_OPTION_UTF16, k_prc_opt2);
    copy_u16_p(opts[3], FX_Z63_MENU2_OPTION_UTF16, k_prc_opt3);
}

static int queue_choice(const FxServiceModule *api, uint32_t value,
                        uint32_t enabled) {
    if (value >= PRC_GRADE_COUNT)
        value = PRC_GRADE_HQ;
    enabled = enabled ? 1u : 0u;
    if (!menu_binding || !m2_handle)
        return 0;
    FxZ63Menu2Update upd = {0};
    upd.handle = m2_handle;
    upd.value = value;
    upd.visible = 1u;
    upd.enabled = enabled;
    prc_fill_opts(upd.options);
    want_value = value;
    want_enabled = enabled;
    if (fx_sdk_z63_menu2_update(&client, api, menu_binding, &upd) != FX_OK)
        return 0;
    phase = PH_M2_UPD_WAIT;
    return 1;
}

static int queue_page(const FxServiceModule *api) {
    if (!menu_binding) {
        if (fx_sdk_open(&client, api, FX_Z63_MENU_BINDING, FX_Z63_MENU_VERSION) != FX_OK)
            return 0;
        phase = PH_MENU_OPEN_WAIT;
        return 1;
    }
    prc_row_status row_st = prc_read_row(&policy);
    FxZ63Menu2Row row = {0};
    row.size = (uint32_t)sizeof(row);
    row.version = FX_Z63_MENU2_VERSION;
    copy_text(row.id, (uint32_t)sizeof(row.id), "prorctl.grade");
    row.place = FX_Z63_MENU_PLACE_CAT_VIDEO;
    row.control = FX_Z63_MENU2_CONTROL_CHOICE;
    row.order = 40;
    copy_u16_p(row.title_zh, FX_Z63_MENU2_TEXT_UTF16, k_prc_title_zh);
    copy_u16_p(row.title_en, FX_Z63_MENU2_TEXT_UTF16, k_prc_title_en);
    prc_fill_opts(row.options);
    row.option_count = PRC_GRADE_COUNT;
    row.value = row_st.value < PRC_GRADE_COUNT ? row_st.value : PRC_GRADE_HQ;
    row.visible = 1u;
    row.enabled = 1u;
    if (fx_sdk_z63_menu2_register(&client, api, menu_binding, &row) != FX_OK)
        return 0;
    phase = PH_M2_REG_WAIT;
    return 1;
}

static int refresh_choice(const FxServiceModule *api, int force) {
    prc_row_status row = prc_read_row(&policy);
    uint32_t value = row.value;
    uint32_t enabled = row.writable ? 1u : 0u;
    if (!force && ui_choice_ready && m2_shown_valid &&
        shown_value == value && shown_enabled == enabled) {
        phase = PH_EVENTS_SUBMIT;
        return 1;
    }
    return queue_choice(api, value, enabled);
}

static void schedule_boot(const FxServiceModule *api, uint32_t delay) {
    binding = 0u;
    phase = PH_BOOT;
    next_retry_ms = api->time_ms + delay;
}

static int begin_close(const FxServiceModule *api, uint32_t wait_phase) {
    if (!binding) {
        if (record_binding) {
            if (fx_sdk_platform(&client, api, FX_BIND_CLOSE, record_binding,
                                0u, 0u, 0, 0u) != FX_OK)
                return 0;
            phase = wait_phase == PH_STOP_CLOSE_WAIT
                        ? PH_STOP_RECORD_CLOSE_WAIT
                        : PH_CLOSE_RECORD_AFTER_ERROR_WAIT;
            return 1;
        }
        phase = wait_phase == PH_STOP_CLOSE_WAIT ? PH_STOPPED : PH_BOOT;
        next_retry_ms = api->time_ms + 500u;
        return 0;
    }
    if (fx_sdk_platform(&client, api, FX_BIND_CLOSE, binding,
                        0u, 0u, 0, 0u) != FX_OK)
        return 0;
    phase = wait_phase;
    return 1;
}

static int submit_restore(const FxServiceModule *api, const prc_restore_plan *plan,
                          uint32_t next_phase) {
    uint32_t flags = 0u;
    if (plan->restore_type) flags |= FX_Z63_PRO_RES_RESTORE_TYPE;
    if (plan->restore_tone) flags |= FX_Z63_PRO_RES_RESTORE_TONE;
    if (plan->writer_restore) flags |= FX_Z63_PRO_RES_RESTORE_WRITER_RESTORE;
    if (plan->clear_capture) flags |= FX_Z63_PRO_RES_RESTORE_CLEAR_CAPTURE;
    if (plan->reset_grade) flags |= FX_Z63_PRO_RES_RESTORE_RESET_GRADE;
    if (!flags)
        flags = FX_Z63_PRO_RES_RESTORE_WRITER_RESTORE |
                FX_Z63_PRO_RES_RESTORE_RESET_GRADE;
    FxZ63ProResRestore request = {
        revision, flags, policy.saved_type, policy.saved_tone
    };
    if (fx_sdk_z63_prores_restore(&client, api, binding, &request) != FX_OK)
        return 0;
    phase = next_phase;
    return 1;
}

static int begin_user_apply(const FxServiceModule *api, uint32_t grade) {
    prc_apply_plan plan = prc_plan_apply(&policy, grade);
    if (plan.result != PRC_OK) {
        (void)refresh_choice(api, 1);
        return 1;
    }
    uint32_t flags = 0u;
    if (plan.capture) flags |= FX_Z63_PRO_RES_APPLY_CAPTURE;
    if (plan.set_type) flags |= FX_Z63_PRO_RES_APPLY_SET_TYPE;
    if (plan.reset_tone) flags |= FX_Z63_PRO_RES_APPLY_RESET_TONE;
    if (plan.writer_install) flags |= FX_Z63_PRO_RES_APPLY_WRITER_INSTALL;
    if (plan.writer_restore) flags |= FX_Z63_PRO_RES_APPLY_WRITER_RESTORE;
    FxZ63ProResApply request = {
        revision, grade, flags, policy.file_type, policy.tone
    };
    desired_grade = grade;
    if (fx_sdk_z63_prores_apply(&client, api, binding, &request) != FX_OK) {
        desired_grade = DESIRED_NONE;
        return 0;
    }
    phase = PH_APPLY_WAIT;
    return 1;
}

static int handle_event(const FxServiceModule *api, const FxUiEvent *event) {
    if (event->control != UI_CHOICE_ID ||
        (event->event != (uint32_t)FX_INPUT_CHANGE &&
         event->event != (uint32_t)FX_INPUT_ACCEPT))
        return refresh_choice(api, 0);
    prc_row_status row = prc_read_row(&policy);
    prc_menu_action action = prc_menu_select(
        prc_effective_grade(&policy), event->value, row.writable,
        policy.movie != 0u);
    if (action == PRC_MENU_SUBMIT)
        return begin_user_apply(api, event->value);
    return refresh_choice(api, 1);
}

static int begin_stop(const FxServiceModule *api) {
    if (!binding) {
        (void)begin_close(api, PH_STOP_CLOSE_WAIT);
        return 0;
    }
    if (policy.captured || policy.pending) {
        prc_restore_plan plan = prc_plan_restore(&policy);
        if (plan.result == PRC_OK && submit_restore(api, &plan, PH_STOP_RESTORE_WAIT))
            return 0;
    }
    if (!begin_close(api, PH_STOP_CLOSE_WAIT))
        return 0;
    return 0;
}

static int finish_stop_close(const FxServiceModule *api) {
    binding = 0u;
    desired_grade = DESIRED_NONE;
    if (record_binding) {
        if (fx_sdk_platform(&client, api, FX_BIND_CLOSE, record_binding,
                            0u, 0u, 0, 0u) == FX_OK)
            phase = PH_STOP_RECORD_CLOSE_WAIT;
        return 0;
    }
    phase = PH_STOPPED;
    return 0;
}

static int handle_stop_reply(const FxServiceModule *api,
                             const FxServiceReply *reply) {
    if (phase == PH_STOP_RESTORE_WAIT) {
        if (reply->result == (uint32_t)FX_OK) {
            prc_commit_restore(&policy, PRC_OK);
            if (reply->value[0])
                revision = (uint32_t)reply->value[0];
            (void)begin_close(api, PH_STOP_CLOSE_WAIT);
        } else if (reply->result == (uint32_t)FX_STATE) {
            (void)begin_close(api, PH_STOP_CLOSE_WAIT);
        }
        return 0;
    }
    if (phase == PH_STOP_CLOSE_WAIT &&
        (reply->result == (uint32_t)FX_OK ||
         reply->result == (uint32_t)FX_STATE))
        return finish_stop_close(api);
    if (phase == PH_STOP_RECORD_CLOSE_WAIT &&
        (reply->result == (uint32_t)FX_OK ||
         reply->result == (uint32_t)FX_STATE)) {
        record_binding = 0u;
        desired_grade = DESIRED_NONE;
        phase = PH_STOPPED;
    }
    return 0;
}

static int handle_reply(const FxServiceModule *api, const FxServiceReply *reply) {
    switch (phase) {
    case PH_OPEN_WAIT:
        if (reply->result == (uint32_t)FX_OK && reply->value[0]) {
            binding = reply->value[0];
            if (!submit_status(api, PH_OPEN_STATUS_WAIT))
                schedule_boot(api, 100u);
        } else {
            schedule_boot(api, 500u);
        }
        break;
    case PH_OPEN_STATUS_WAIT:
        if (parse_status(reply)) {
            if (!submit_policy(api))
                schedule_boot(api, 100u);
        } else if (reply->result == (uint32_t)FX_BUSY) {
            if (!submit_status(api, PH_OPEN_STATUS_WAIT))
                schedule_boot(api, 100u);
        } else {
            (void)begin_close(api, PH_CLOSE_AFTER_ERROR_WAIT);
        }
        break;
    case PH_POLICY_WAIT:
        if (reply->result == (uint32_t)FX_OK) {
            if (!submit_record_open(api))
                (void)begin_close(api, PH_CLOSE_AFTER_ERROR_WAIT);
        } else if (reply->result == (uint32_t)FX_STALE) {
            if (!submit_status(api, PH_OPEN_STATUS_WAIT))
                (void)begin_close(api, PH_CLOSE_AFTER_ERROR_WAIT);
        } else {
            (void)begin_close(api, PH_CLOSE_AFTER_ERROR_WAIT);
        }
        break;
    case PH_RECORD_OPEN_WAIT:
        if (reply->result == (uint32_t)FX_OK && reply->value[0]) {
            record_binding = reply->value[0];
            if (!submit_record_status(api, PH_RECORD_STATUS_WAIT))
                (void)begin_close(api, PH_CLOSE_AFTER_ERROR_WAIT);
        } else if (reply->result == (uint32_t)FX_BUSY) {
            schedule_record_open(api, 100u);
        } else {
            schedule_record_open(api, 500u);
        }
        break;
    case PH_RECORD_STATUS_WAIT:
        if (parse_record_status(reply)) {
            if (!submit_record_policy(api))
                (void)begin_close(api, PH_CLOSE_AFTER_ERROR_WAIT);
        } else if (reply->result == (uint32_t)FX_BUSY) {
            if (!submit_record_status(api, PH_RECORD_STATUS_WAIT))
                (void)begin_close(api, PH_CLOSE_AFTER_ERROR_WAIT);
        } else {
            (void)begin_close(api, PH_CLOSE_AFTER_ERROR_WAIT);
        }
        break;
    case PH_RECORD_POLICY_WAIT:
        if (reply->result == (uint32_t)FX_OK) {
            if (!queue_page(api)) {
                phase = PH_EVENTS_SUBMIT;
                next_status_ms = api->time_ms + 500u;
            }
        } else if (reply->result == (uint32_t)FX_STALE ||
                   reply->result == (uint32_t)FX_BUSY) {
            if (!submit_record_status(api, PH_RECORD_STATUS_WAIT))
                (void)begin_close(api, PH_CLOSE_AFTER_ERROR_WAIT);
        } else {
            (void)begin_close(api, PH_CLOSE_AFTER_ERROR_WAIT);
        }
        break;
    case PH_MENU_OPEN_WAIT:
        if (reply->result == (uint32_t)FX_OK && reply->value[0]) {
            menu_binding = reply->value[0];
            if (!queue_page(api)) {
                phase = PH_EVENTS_SUBMIT;
                next_status_ms = api->time_ms + 500u;
            }
        } else {
            phase = PH_EVENTS_SUBMIT;
            next_status_ms = api->time_ms + 500u;
        }
        break;
    case PH_M2_REG_WAIT:
        if (reply->result == (uint32_t)FX_OK && reply->value[0]) {
            m2_handle = (uint32_t)reply->value[0];
            m2_shown_valid = 0u;
            ui_choice_ready = 1u;
            if (!refresh_choice(api, 1)) {
                phase = PH_EVENTS_SUBMIT;
                next_status_ms = api->time_ms + 500u;
            }
        } else {
            m2_handle = 0u;
            phase = PH_EVENTS_SUBMIT;
            next_status_ms = api->time_ms + 500u;
        }
        break;
    case PH_M2_UPD_WAIT:
        if (reply->result == (uint32_t)FX_OK) {
            ui_choice_ready = 1u;
            m2_shown_valid = 1u;
            shown_value = want_value;
            shown_enabled = want_enabled;
        } else {
            m2_shown_valid = 0u;
        }
        phase = PH_EVENTS_SUBMIT;
        next_status_ms = api->time_ms + 500u;
        break;
    case PH_EVENTS_WAIT:
        if (reply->result == (uint32_t)FX_OK && reply->bytes >= 8u) {
            uint32_t ev = read_u32(reply->data);
            uint32_t val = read_u32(reply->data + 4u);
            if (ev == FX_Z63_MENU2_CONTROL_CHOICE && val < PRC_GRADE_COUNT) {
                m2_shown_valid = 0u;
                FxUiEvent event = {0};
                event.control = UI_CHOICE_ID;
                event.event = (uint32_t)FX_INPUT_CHANGE;
                event.value = val;
                (void)handle_event(api, &event);
                break;
            }
        }
        phase = PH_EVENTS_SUBMIT;
        break;
    case PH_POLL_STATUS_WAIT:
        if (parse_status(reply)) {
            if (!refresh_choice(api, 0))
                phase = PH_EVENTS_SUBMIT;
            next_status_ms = api->time_ms + 500u;
        } else if (reply->result == (uint32_t)FX_BUSY) {
            next_status_ms = api->time_ms + 100u;
            phase = PH_EVENTS_SUBMIT;
        } else {
            (void)begin_close(api, PH_CLOSE_AFTER_ERROR_WAIT);
        }
        break;
    case PH_APPLY_WAIT:
        if (reply->result == (uint32_t)FX_OK) {
            if (!submit_status(api, PH_VERIFY_WAIT)) {
                desired_grade = DESIRED_NONE;
                phase = PH_EVENTS_SUBMIT;
            }
        } else {
            desired_grade = DESIRED_NONE;
            if (!submit_status(api, PH_POST_VERIFY_WAIT)) {
                next_status_ms = api->time_ms + 250u;
                phase = PH_EVENTS_SUBMIT;
            }
        }
        break;
    case PH_VERIFY_WAIT:
        if (!parse_status(reply)) {
            if (reply->result == (uint32_t)FX_BUSY) {
                if (!submit_status(api, PH_VERIFY_WAIT)) {
                    desired_grade = DESIRED_NONE;
                    phase = PH_EVENTS_SUBMIT;
                }
            } else {
                desired_grade = DESIRED_NONE;
                phase = PH_EVENTS_SUBMIT;
            }
            break;
        }
        if (desired_grade < PRC_GRADE_COUNT &&
            prc_verify_after_apply(policy.file_type, policy.tone) == PRC_OK &&
            policy.grade == prc_writer_type_value(desired_grade)) {
            prc_commit_apply(&policy, desired_grade);
            desired_grade = DESIRED_NONE;
            if (!refresh_choice(api, 0))
                phase = PH_EVENTS_SUBMIT;
        } else {
            prc_fail_apply(&policy);
            prc_restore_plan plan = prc_plan_restore(&policy);
            desired_grade = DESIRED_NONE;
            if (plan.result != PRC_OK ||
                !submit_restore(api, &plan, PH_POST_VERIFY_WAIT)) {
                if (!submit_status(api, PH_POST_VERIFY_WAIT)) {
                    next_status_ms = api->time_ms + 250u;
                    phase = PH_EVENTS_SUBMIT;
                }
            }
        }
        break;
    case PH_POST_VERIFY_WAIT:
        if (parse_status(reply)) {
            if (!refresh_choice(api, 0))
                phase = PH_EVENTS_SUBMIT;
            next_status_ms = api->time_ms + 500u;
        } else {
            next_status_ms = api->time_ms + 250u;
            phase = PH_EVENTS_SUBMIT;
        }
        break;
    case PH_RESTORE_WAIT:
        if (!submit_status(api, PH_POST_VERIFY_WAIT)) {
            next_status_ms = api->time_ms + 250u;
            phase = PH_EVENTS_SUBMIT;
        }
        break;
    case PH_CLOSE_AFTER_ERROR_WAIT:
        binding = 0u;
        if (record_binding) {
            if (fx_sdk_platform(&client, api, FX_BIND_CLOSE, record_binding,
                                0u, 0u, 0, 0u) == FX_OK) {
                phase = PH_CLOSE_RECORD_AFTER_ERROR_WAIT;
                break;
            }
        }
        record_binding = 0u;
        phase = PH_BOOT;
        next_retry_ms = api->time_ms + 500u;
        break;
    case PH_CLOSE_RECORD_AFTER_ERROR_WAIT:
        record_binding = 0u;
        phase = PH_BOOT;
        next_retry_ms = api->time_ms + 500u;
        break;
    case PH_STOP_RESTORE_WAIT:
    case PH_STOP_CLOSE_WAIT:
    case PH_STOP_RECORD_CLOSE_WAIT:
        return handle_stop_reply(api, reply);
    default:
        (void)begin_close(api, PH_CLOSE_AFTER_ERROR_WAIT);
        break;
    }
    return 0;
}

static int drive(const FxServiceModule *api) {
    if (stop_requested)
        return begin_stop(api);
    switch (phase) {
    case PH_BOOT:
        if (api->time_ms >= next_retry_ms)
            (void)submit_open(api);
        break;
    case PH_RECORD_OPEN_RETRY:
        if (api->time_ms >= next_retry_ms)
            (void)submit_record_open(api);
        break;
    case PH_EVENTS_SUBMIT:
        if (!m2_handle && api->time_ms >= next_status_ms) {
            if (!queue_page(api))
                next_status_ms = api->time_ms + 500u;
        } else if (api->time_ms >= next_status_ms) {
            if (!submit_status(api, PH_POLL_STATUS_WAIT) && m2_handle)
                (void)fx_sdk_z63_menu2_event(&client, api, menu_binding, m2_handle);
        } else if (m2_handle &&
                   fx_sdk_z63_menu2_event(&client, api, menu_binding, m2_handle) == FX_OK) {
            phase = PH_EVENTS_WAIT;
        }
        break;
    case PH_STOPPED:
        break;
    default:
        break;
    }
    return 0;
}

int fenestra_module_entry(const FxModuleServices *base) {
    if (!base || base->bytes < (uint32_t)sizeof(FxServiceModule))
        return (int)FX_ARGUMENT;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange)
        return (int)FX_ARGUMENT;
    const uint32_t required = (uint32_t)FX_SDK_QUERY |
                              (uint32_t)FX_SDK_MENU |
                              (uint32_t)FX_SDK_BINDING;
    if ((api->capabilities & required) != required)
        return (int)FX_CAPABILITY;
    if (api->event == (uint32_t)FX_EVENT_STOP)
        stop_requested = 1u;
    if (phase == PH_STOPPED)
        return 0;
    if (client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&client, api, &reply);
        if (taken == FX_BUSY)
            return 0;
        if (taken != FX_OK)
            return (int)taken;
        if (stop_requested && (phase == PH_STOP_RESTORE_WAIT ||
                               phase == PH_STOP_CLOSE_WAIT ||
                               phase == PH_STOP_RECORD_CLOSE_WAIT))
            return handle_stop_reply(api, &reply);
        (void)handle_reply(api, &reply);
    }
    if (stop_requested)
        return begin_stop(api);
    return drive(api);
}
