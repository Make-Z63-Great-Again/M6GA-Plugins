/* AI model menu and policy state machine for the C2.01 IPU model switch. */
#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "fenestra_z63_menu3.h"
#include "ai_models_policy.h"

#define UI_PAGE_ID 1u
#define UI_CHOICE_ID 2u
#define UI_ACTION_ID 3u

typedef struct {
    FxSdkClient client;
    FxServiceReply reply;
    uint32_t main_line, ui_line, action_line;
    uint64_t callback_binding, ai_binding, menu_binding;
    uint32_t m2_ext_handle, m2_ext_on, m2_ext_poll_turn, m2_ext_dirty;
    uint32_t m3_handles[4], m3_idx, m3_poll_turn, m3_synced_val, m3_unreg_idx, m3_sync_idx;
    uint32_t ui_ready, ui_dirty;
    uint32_t subject, variants[FX_Z63_AI_SLOT_COUNT], active_mask, last_result;
    uint32_t request_sequence, request_kind;
    uint32_t action_active, action_mode, action_subject, action_slot;
    uint32_t action_variant, action_want_apply, action_drive_try, action_legacy_try;
    int32_t action_ack_result;
    char status[FX_UI_TEXT];
    /* Restore finishes before the first apply, including fallback attempts. */
    union {
        FxZ63AiSpec specs[FX_Z63_AI_SLOT_COUNT];
        FxZ63AiApply apply;
    };
} AiState;

static AiState g;

static void zero_bytes(void *dst, uint32_t bytes)
{
    uint8_t *p = (uint8_t *)dst;
    for (uint32_t i = 0u; i < bytes; ++i) p[i] = 0u;
}

static void copy_text(char *dst, uint32_t capacity, const char *src)
{
    uint32_t i = 0u;
    if (!dst || !capacity) return;
    while (src && src[i] && i + 1u < capacity) { dst[i] = src[i]; ++i; }
    dst[i] = '\0';
}

static void append_text(char *dst, uint32_t capacity, const char *src)
{
    uint32_t i = 0u;
    while (i < capacity && dst[i]) ++i;
    while (src && *src && i + 1u < capacity) dst[i++] = *src++;
    if (capacity) dst[i < capacity ? i : capacity - 1u] = '\0';
}

static void publish_status_text(const char *text)
{
    copy_text(g.status, (uint32_t)sizeof(g.status), text);
    g.ui_dirty = 1u;
}

#define AI_TAKE() do { \
    if (g.client.pending) { \
        FxResult _taken = fx_sdk_take(&g.client, api, &g.reply); \
        if (_taken == FX_BUSY) return 0; \
        if (_taken != FX_OK) return -(int)_taken; \
    } \
} while (0)
#define AI_START(line) switch (line) { case 0: ;
#define AI_CALL(line, expression) do { \
    (line) = __LINE__; \
    FxResult _submitted = (expression); \
    if (_submitted == FX_BUSY) return 0; \
    if (_submitted != FX_OK) { (line) = 0; return -(int)_submitted; } \
    return 0; \
    case __LINE__: ; \
} while (0)
#define AI_YIELD(line) do { (line) = __LINE__; return 0; case __LINE__: ; } while (0)
#define AI_END() }
#define MAIN_WAIT_UI() do { \
    (g.main_line) = __LINE__; \
    if (!ui_step(api)) return 0; \
    case __LINE__: \
    if (!ui_step(api)) return 0; \
} while (0)

static void build_page(FxUiControl *control)
{
    zero_bytes(control, (uint32_t)sizeof(*control));
    control->abi = 1u;
    control->bytes = (uint32_t)sizeof(*control);
    control->id = UI_PAGE_ID;
    control->kind = FX_UI_PAGE;
    control->flags = FX_UI_VISIBLE | FX_UI_ENABLED;
    copy_text(control->label, (uint32_t)sizeof(control->label), "AI 模型");
}

static void build_choice(FxUiControl *control)
{
    zero_bytes(control, (uint32_t)sizeof(*control));
    control->abi = 1u;
    control->bytes = (uint32_t)sizeof(*control);
    control->id = UI_CHOICE_ID;
    control->parent = UI_PAGE_ID;
    control->kind = FX_UI_CHOICE;
    control->flags = FX_UI_VISIBLE | FX_UI_ENABLED;
    control->value = g.subject;
    control->option_count = FX_Z63_AI_SUBJECT_COUNT;
    copy_text(control->label, (uint32_t)sizeof(control->label), "AF 主体");
    for (uint32_t i = 0u; i < FX_Z63_AI_SUBJECT_COUNT; ++i)
        copy_text(control->options[i], (uint32_t)sizeof(control->options[i]),
                  ai_subject_label(i));
}

static void build_action(FxUiControl *control)
{
    zero_bytes(control, (uint32_t)sizeof(*control));
    control->abi = 1u;
    control->bytes = (uint32_t)sizeof(*control);
    control->id = UI_ACTION_ID;
    control->parent = UI_PAGE_ID;
    control->kind = FX_UI_ACTION;
    control->flags = FX_UI_VISIBLE | FX_UI_ENABLED;
    copy_text(control->label, (uint32_t)sizeof(control->label), "切换模型版本");
    copy_text(control->text, (uint32_t)sizeof(control->text), g.status);
}

static int ui_step(const FxServiceModule *api)
{
    if (g.ui_ready && !g.ui_dirty) return 1;
    AI_TAKE();
    AI_START(g.ui_line)
    FxUiControl control;
    if (!g.ui_ready) {
        if (!ai_models_layout_present() && !g.status[0])
            copy_text(g.status, (uint32_t)sizeof(g.status),
                      ai_slot_unavailable_hint(FX_Z63_AI_SLOT_COUNT));
        build_page(&control);
        AI_CALL(g.ui_line, fx_sdk_ui(&g.client, api, &control));
        if (g.reply.result != FX_OK) goto retry;
        build_choice(&control);
        AI_CALL(g.ui_line, fx_sdk_ui(&g.client, api, &control));
        if (g.reply.result != FX_OK) goto retry;
        g.ui_ready = 1u;
        g.ui_dirty = 1u;
    }
    build_choice(&control);
    AI_CALL(g.ui_line, fx_sdk_ui(&g.client, api, &control));
    if (g.reply.result != FX_OK) goto retry;
    build_action(&control);
    AI_CALL(g.ui_line, fx_sdk_ui(&g.client, api, &control));
    if (g.reply.result != FX_OK) goto retry;
    g.ui_dirty = 0u;
    g.ui_line = 0u;
    return 1;
retry:
    g.ui_ready = 0u;
    g.ui_dirty = 1u;
    g.ui_line = 0u;
    return 0;
    AI_END()
    return 1;
}

static void describe_model(void)
{
    int slot = ai_subject_slot(g.subject);
    if (slot < 0) {
        publish_status_text("原厂模型");
        return;
    }
    uint32_t variant = g.variants[(uint32_t)slot];
    if (variant == FX_Z63_AI_VARIANT_STOCK) {
        append_text(g.status, (uint32_t)sizeof(g.status), " / 原厂");
        return;
    }
    if (slot == FX_Z63_AI_SLOT_BIRD) {
        const char *label = variant == FX_Z63_AI_VARIANT_BIRD_V2 ? " / V2" :
            variant == FX_Z63_AI_VARIANT_BIRD_V3 ? " / V3" :
            variant == FX_Z63_AI_VARIANT_BIRD_V3_CAL ? " / V3_CAL" : " / V4";
        append_text(g.status, (uint32_t)sizeof(g.status), label);
    } else {
        append_text(g.status, (uint32_t)sizeof(g.status), " / 优化");
    }
}

static void start_action(uint32_t mode, uint32_t subject, uint32_t slot,
                         uint32_t variant)
{
    g.action_mode = mode;
    g.action_subject = subject;
    g.action_slot = slot;
    g.action_variant = variant;
    g.action_want_apply = slot < FX_Z63_AI_SLOT_COUNT &&
        variant != FX_Z63_AI_VARIANT_STOCK ? 1u : 0u;
    g.action_drive_try = 0u;
    g.action_legacy_try = 0u;
    g.action_ack_result = 0;
    g.action_line = 0u;
    g.action_active = 1u;
    if (mode == 1u) {
        g.subject = subject;
        publish_status_text(slot < FX_Z63_AI_SLOT_COUNT
            ? ai_slot_status_prefix(slot) : ai_subject_label(subject));
    }
}

static int action_step(const FxServiceModule *api)
{
    AI_TAKE();
    AI_START(g.action_line)
    if (!g.action_mode && g.request_kind != FX_Z63_CB_AI_ROLLBACK) {
        g.action_ack_result = FX_ARGUMENT;
        goto done;
    }
    if (!ai_models_layout_present()) {
        g.action_ack_result = FX_CAPABILITY;
        publish_status_text(ai_slot_unavailable_hint(g.action_slot));
        goto done;
    }
    ai_copy_specs(g.specs);
    AI_CALL(g.action_line,
            fx_sdk_z63_ai_restore_all(&g.client, api, g.ai_binding,
                                      g.specs, FX_Z63_AI_SLOT_COUNT));
    if (g.reply.result != FX_OK) {
        g.action_ack_result = (int32_t)g.reply.result;
        g.last_result = (uint32_t)g.reply.result;
        publish_status_text("恢复原厂失败");
        goto done;
    }
    g.active_mask = 0u;
    g.last_result = FX_OK;
    for (uint32_t i = 0u; i < FX_Z63_AI_SLOT_COUNT; ++i)
        g.variants[i] = FX_Z63_AI_VARIANT_STOCK;
    if (g.action_want_apply) {
        for (;;) {
            if (!ai_build_apply_on_drive(&g.apply, g.action_slot,
                                         g.action_variant,
                                         g.action_legacy_try ? 1 : 0,
                                         g.action_drive_try ? 'B' : 'A')) {
                g.action_ack_result = (int32_t)FX_ARGUMENT;
                publish_status_text(ai_slot_unavailable_hint(g.action_slot));
                goto done;
            }
            AI_CALL(g.action_line,
                    fx_sdk_z63_ai_apply(&g.client, api, g.ai_binding, &g.apply));
            /* An A-only Port rejects B before trying the legacy filename. */
            if (g.reply.result == FX_IO ||
                (g.action_drive_try && g.reply.result == FX_ARGUMENT)) {
                if (!g.action_drive_try) {
                    g.action_drive_try = 1u;
                    continue;
                }
                if (!g.action_legacy_try) {
                    g.action_drive_try = 0u;
                    g.action_legacy_try = 1u;
                    continue;
                }
            }
            break;
        }
        if (g.reply.result != FX_OK) {
            g.action_ack_result = (int32_t)g.reply.result;
            g.last_result = (uint32_t)g.reply.result;
            publish_status_text(ai_slot_unavailable_hint(g.action_slot));
            goto done;
        }
        g.variants[g.action_slot] = g.action_variant;
        g.active_mask |= UINT32_C(1) << g.action_slot;
        g.last_result = FX_OK;
        if (g.action_mode == 1u) {
            copy_text(g.status, (uint32_t)sizeof(g.status),
                      ai_slot_status_prefix(g.action_slot));
            describe_model();
            g.ui_dirty = 1u;
        }
    } else if (g.action_mode == 1u) {
        if (g.action_slot == FX_Z63_AI_SLOT_AIRPLANE) {
            copy_text(g.status, (uint32_t)sizeof(g.status),
                      ai_slot_status_prefix(g.action_slot));
            describe_model();
            g.ui_dirty = 1u;
        } else {
            publish_status_text("原厂模型");
        }
    }
done:
    if (g.action_mode == 0u) {
        AI_CALL(g.action_line,
                fx_sdk_z63_callback_ack(&g.client, api, g.callback_binding,
                                        FX_Z63_CB_AI_MODEL, g.request_sequence,
                                        g.action_ack_result));
        g.request_sequence = 0u;
        if (g.action_ack_result == FX_OK) publish_status_text("已恢复原厂模型");
    }
    g.action_active = 0u;
    g.action_line = 0u;
    g.ui_dirty = 1u;
    AI_END()
    return 0;
}

static void copy_u16_ai(uint16_t *dst, uint32_t cap, const uint16_t *src)
{
    uint32_t i = 0u;
    while (i + 1u < cap && src && src[i]) { dst[i] = src[i]; ++i; }
    while (i < cap) dst[i++] = 0u;
}

static void build_m2_gate(FxZ63Menu2Row *row)
{
    zero_bytes(row, (uint32_t)sizeof(*row));
    row->size = (uint32_t)sizeof(*row);
    row->version = FX_Z63_MENU2_VERSION;
    copy_text(row->id, FX_Z63_MENU2_ID_BYTES, "ai_model.gate");
    row->place = FX_Z63_MENU_PLACE_CAT_FOCUS;
    row->control = FX_Z63_MENU2_CONTROL_TOGGLE;
    row->order = 30;
    copy_u16_ai(row->title_zh, FX_Z63_MENU2_TEXT_UTF16, u"AI 对焦模型");
    copy_u16_ai(row->title_en, FX_Z63_MENU2_TEXT_UTF16, u"AI AF model");
    copy_u16_ai(row->help_zh, FX_Z63_MENU2_HELP_UTF16, u"开关 AI 主体识别模型切换功能。");
    copy_u16_ai(row->help_en, FX_Z63_MENU2_HELP_UTF16, u"Toggle AI AF model switch.");
    row->value = g.m2_ext_on ? 1u : 0u;
    row->visible = 1u;
    row->enabled = 1u;
}

static uint32_t ai_cur_variant(void)
{
    int slot = ai_subject_slot(g.subject);
    if (slot < 0 || (uint32_t)slot >= FX_Z63_AI_SLOT_COUNT) return 0u;
    uint32_t v = g.variants[(uint32_t)slot];
    return v < 4u ? v : 0u;
}

static void build_m3_ai_row(FxZ63Menu3Insert *ins, uint32_t page_id, const char *id)
{
    zero_bytes(ins, (uint32_t)sizeof(*ins));
    ins->size = (uint32_t)sizeof(*ins);
    ins->version = FX_Z63_MENU3_VERSION;
    ins->group = 2u;
    ins->page_id = page_id;
    ins->position = FX_Z63_M3_POS_APPEND;
    ins->control = FX_Z63_MENU2_CONTROL_CHOICE;
    ins->order = 50;
    ins->option_count = 4u;
    ins->value = ai_cur_variant();
    copy_text(ins->id, FX_Z63_MENU3_ID_BYTES, id);
    copy_u16_ai(ins->title_zh, FX_Z63_MENU3_TITLE_UTF16, u"AI 识别模型");
    copy_u16_ai(ins->title_en, FX_Z63_MENU3_TITLE_UTF16, u"AI AF model");
    copy_u16_ai(ins->help_zh, FX_Z63_MENU3_HELP_UTF16, u"切换 AF 主体识别模型版本。");
    copy_u16_ai(ins->help_en, FX_Z63_MENU3_HELP_UTF16, u"Switch AF detection model.");
    copy_u16_ai(ins->options[0], FX_Z63_MENU3_OPT_UTF16, u"原厂");
    copy_u16_ai(ins->options[1], FX_Z63_MENU3_OPT_UTF16, u"增强 A");
    copy_u16_ai(ins->options[2], FX_Z63_MENU3_OPT_UTF16, u"增强 B");
    copy_u16_ai(ins->options[3], FX_Z63_MENU3_OPT_UTF16, u"增强 C");
}

static int main_step(const FxServiceModule *api)
{
    /* AI_CALL completes the gate registration before any native insert. */
    static union { FxZ63Menu2Row m2_row; FxZ63Menu3Insert m3_ins; FxZ63Menu3SetValue m3_sv; FxZ63Menu3PageHook m3_hk; } request;
    AI_TAKE();
    AI_START(g.main_line)
    g.m2_ext_on = 1u;
    g.m3_synced_val = UINT32_MAX;
    AI_CALL(g.main_line,
            fx_sdk_open(&g.client, api, FX_Z63_CALLBACK_BINDING,
                        FX_Z63_CALLBACK_VERSION));
    if (g.reply.result != FX_OK || !g.reply.value[0]) return 1;
    g.callback_binding = g.reply.value[0];
    AI_CALL(g.main_line,
            fx_sdk_z63_callback_attach(&g.client, api, g.callback_binding,
                                       FX_Z63_CB_AI_MODEL));
    if (g.reply.result != FX_OK) return 2;
    AI_CALL(g.main_line,
            fx_sdk_open(&g.client, api, FX_Z63_AI_MODEL_BINDING,
                        FX_Z63_AI_MODEL_VERSION));
    if (g.reply.result != FX_OK || !g.reply.value[0]) return 3;
    g.ai_binding = g.reply.value[0];

    /* Best-effort z63.menu v2 Extensions switch registration (AGENTS.md §0). */
    AI_CALL(g.main_line,
            fx_sdk_open(&g.client, api, FX_Z63_MENU_BINDING,
                        FX_Z63_MENU_VERSION));
    if (g.reply.result == FX_OK && g.reply.value[0]) {
        g.menu_binding = g.reply.value[0];
        build_m2_gate(&request.m2_row);
        AI_CALL(g.main_line,
                fx_sdk_z63_menu2_register(&g.client, api, g.menu_binding,
                                          &request.m2_row));
        if (g.reply.result == FX_OK && g.reply.value[0])
            g.m2_ext_handle = (uint32_t)g.reply.value[0];

        /* z63.menu v3 native UX entries on photo AF (0x0092), video AF (0x016A),
         * and subject quick-select (0x0266), paired with Port ai_model_bridge.c. */
        static const uint32_t k_ai_pages[3] = {0x0092u, 0x016Au, 0x0266u};
        static const char *const k_ai_ids[3] = {"ai_model.p92", "ai_model.p16a", "ai_model.p266"};
        for (g.m3_idx = 0u; g.m3_idx < 3u; ++g.m3_idx) {
            build_m3_ai_row(&request.m3_ins, k_ai_pages[g.m3_idx], k_ai_ids[g.m3_idx]);
            AI_CALL(g.main_line,
                    fx_sdk_platform(&g.client, api, FX_BIND_CALL, g.menu_binding,
                                    FX_Z63_M3_CMD(FX_Z63_MENU3_INSERT_ROW), 0u,
                                    &request.m3_ins, (uint32_t)sizeof(request.m3_ins)));
            if (g.reply.result == FX_OK && g.reply.value[0])
                g.m3_handles[g.m3_idx] = (uint32_t)g.reply.value[0];
        }
        {
            static FxZ63Menu3PageHook m3_hk;
            zero_bytes(&m3_hk, (uint32_t)sizeof(m3_hk));
            m3_hk.size = (uint32_t)sizeof(m3_hk);
            m3_hk.version = FX_Z63_MENU3_VERSION;
            m3_hk.group = 2u;
            m3_hk.page_id = 0x0092u;
            m3_hk.event_mask = FX_Z63_M3_HOOK_ENTER;
            AI_CALL(g.main_line,
                    fx_sdk_platform(&g.client, api, FX_BIND_CALL, g.menu_binding,
                                    FX_Z63_M3_CMD(FX_Z63_MENU3_PAGE_HOOK), 0u,
                                    &m3_hk, (uint32_t)sizeof(m3_hk)));
            if (g.reply.result == FX_OK && g.reply.value[0])
                g.m3_handles[3] = (uint32_t)g.reply.value[0];
        }
    }

    for (;;) {
        MAIN_WAIT_UI();

        if (g.m2_ext_handle && g.m2_ext_dirty) {
            FxZ63Menu2Update upd;
            zero_bytes(&upd, (uint32_t)sizeof(upd));
            upd.handle = g.m2_ext_handle;
            upd.value = g.m2_ext_on ? 1u : 0u;
            upd.visible = 1u;
            upd.enabled = 1u;
            g.m2_ext_dirty = 0u;
            AI_CALL(g.main_line,
                    fx_sdk_z63_menu2_update(&g.client, api, g.menu_binding,
                                            &upd));
        }

        if (g.menu_binding && !g.m2_ext_on) {
            for (g.m3_unreg_idx = 0u; g.m3_unreg_idx < 4u; ++g.m3_unreg_idx) {
                if (!g.m3_handles[g.m3_unreg_idx]) continue;
                AI_CALL(g.main_line,
                        fx_sdk_platform(&g.client, api, FX_BIND_CALL, g.menu_binding,
                                        FX_Z63_M3_CMD(FX_Z63_MENU3_UNREGISTER), 0u,
                                        &g.m3_handles[g.m3_unreg_idx], 4u));
                g.m3_handles[g.m3_unreg_idx] = 0u;
            }
            g.m3_synced_val = UINT32_MAX;
        }

        if (g.menu_binding && g.m2_ext_on && !g.m3_handles[0]) {
            static const uint32_t k_ai_pages_r[3] = {0x0092u, 0x016Au, 0x0266u};
            static const char *const k_ai_ids_r[3] = {"ai_model.p92", "ai_model.p16a", "ai_model.p266"};
            for (g.m3_idx = 0u; g.m3_idx < 3u; ++g.m3_idx) {
                build_m3_ai_row(&request.m3_ins, k_ai_pages_r[g.m3_idx], k_ai_ids_r[g.m3_idx]);
                AI_CALL(g.main_line,
                        fx_sdk_platform(&g.client, api, FX_BIND_CALL, g.menu_binding,
                                        FX_Z63_M3_CMD(FX_Z63_MENU3_INSERT_ROW), 0u,
                                        &request.m3_ins, (uint32_t)sizeof(request.m3_ins)));
                if (g.reply.result == FX_OK && g.reply.value[0])
                    g.m3_handles[g.m3_idx] = (uint32_t)g.reply.value[0];
            }
            if (!g.m3_handles[3]) {
                zero_bytes(&request.m3_hk, (uint32_t)sizeof(request.m3_hk));
                request.m3_hk.size = (uint32_t)sizeof(request.m3_hk);
                request.m3_hk.version = FX_Z63_MENU3_VERSION;
                request.m3_hk.group = 2u;
                request.m3_hk.page_id = 0x0092u;
                request.m3_hk.event_mask = FX_Z63_M3_HOOK_ENTER;
                AI_CALL(g.main_line,
                        fx_sdk_platform(&g.client, api, FX_BIND_CALL, g.menu_binding,
                                        FX_Z63_M3_CMD(FX_Z63_MENU3_PAGE_HOOK), 0u,
                                        &request.m3_hk, (uint32_t)sizeof(request.m3_hk)));
                if (g.reply.result == FX_OK && g.reply.value[0])
                    g.m3_handles[3] = (uint32_t)g.reply.value[0];
            }
            g.m3_synced_val = UINT32_MAX;
        }

        if (g.menu_binding && g.m2_ext_on && g.m3_handles[0] &&
            g.m3_synced_val != ai_cur_variant()) {
            for (g.m3_sync_idx = 0u; g.m3_sync_idx < 3u; ++g.m3_sync_idx) {
                if (!g.m3_handles[g.m3_sync_idx]) continue;
                request.m3_sv.handle = g.m3_handles[g.m3_sync_idx];
                request.m3_sv.value = (int32_t)ai_cur_variant();
                AI_CALL(g.main_line,
                        fx_sdk_platform(&g.client, api, FX_BIND_CALL, g.menu_binding,
                                        FX_Z63_M3_CMD(FX_Z63_MENU3_SET_VALUE), 0u,
                                        &request.m3_sv, (uint32_t)sizeof(request.m3_sv)));
            }
            g.m3_synced_val = ai_cur_variant();
        }

        if (g.m2_ext_handle && ((++g.m2_ext_poll_turn & 3u) == 0u)) {
            AI_CALL(g.main_line,
                    fx_sdk_z63_menu2_event(&g.client, api, g.menu_binding,
                                           g.m2_ext_handle));
            FxZ63Menu2Event mev;
            if (fx_sdk_z63_menu2_take_event(&g.reply, &mev) == FX_OK &&
                mev.handle == g.m2_ext_handle && !mev.reserved &&
                (mev.event == 1u || mev.event == FX_Z63_MENU2_CONTROL_TOGGLE) &&
                mev.value <= 1u) {
                g.m2_ext_on = mev.value;
                g.m2_ext_dirty = 1u;
                if (!g.m2_ext_on) {
                    start_action(1u, g.subject, FX_Z63_AI_SLOT_COUNT,
                                 FX_Z63_AI_VARIANT_STOCK);
                    goto next;
                }
            }
        }

        if (g.m3_handles[0] && ((++g.m3_poll_turn & 3u) == 0u)) {
            AI_CALL(g.main_line,
                    fx_sdk_platform(&g.client, api, FX_BIND_CALL, g.menu_binding,
                                    FX_Z63_M3_CMD(FX_Z63_MENU3_POLL_EVENT), 0u,
                                    0, 0u));
            if (g.reply.result == FX_OK && g.reply.bytes == sizeof(FxZ63Menu3Event)) {
                FxZ63Menu3Event ev;
                const uint8_t *src = g.reply.data;
                uint8_t *dst = (uint8_t *)&ev;
                for (uint32_t i = 0u; i < sizeof(ev); ++i) dst[i] = src[i];
                if (g.m2_ext_on && (ev.kind == FX_Z63_M3_EV_CHOICE || ev.kind == FX_Z63_M3_EV_ROW_CLICK)) {
                    int slot = ai_subject_slot(g.subject);
                    if (slot >= 0) {
                        uint32_t next = ev.value < 4u ? ev.value : ai_next_variant((uint32_t)slot, g.variants[(uint32_t)slot]);
                        start_action(1u, g.subject, (uint32_t)slot, next);
                        goto next;
                    }
                }
            }
        }

        AI_CALL(g.main_line,
                fx_sdk_z63_callback_poll(&g.client, api, g.callback_binding,
                                         FX_Z63_CB_AI_MODEL));
        if (g.reply.result != FX_OK && g.reply.result != FX_EMPTY) return 4;
        if (g.reply.result == FX_OK && g.reply.value[0]) {
            g.request_sequence = (uint32_t)g.reply.value[0];
            g.request_kind = (uint32_t)g.reply.value[1];
            start_action(0u, g.subject, FX_Z63_AI_SLOT_COUNT,
                         FX_Z63_AI_VARIANT_STOCK);
            goto next;
        }

        AI_CALL(g.main_line, fx_sdk_events(&g.client, api));
        if (g.reply.result == FX_OK && g.reply.bytes >= sizeof(FxUiEvent)) {
            FxUiEvent event;
            const uint8_t *src = g.reply.data;
            uint8_t *dst = (uint8_t *)&event;
            for (uint32_t i = 0u; i < sizeof(event); ++i) dst[i] = src[i];
            if (event.control == UI_CHOICE_ID &&
                (event.event == FX_INPUT_CHANGE || event.event == FX_INPUT_ACCEPT) &&
                event.value < FX_Z63_AI_SUBJECT_COUNT) {
                int slot = ai_subject_slot(event.value);
                start_action(1u, event.value,
                             slot >= 0 ? (uint32_t)slot : FX_Z63_AI_SLOT_COUNT,
                             slot >= 0 ? g.variants[(uint32_t)slot]
                                       : FX_Z63_AI_VARIANT_STOCK);
                goto next;
            }
            if (event.control == UI_ACTION_ID &&
                event.event == FX_INPUT_ACTIVATE) {
                int slot = ai_subject_slot(g.subject);
                if (slot >= 0) {
                    uint32_t next = ai_next_variant((uint32_t)slot,
                                                    g.variants[(uint32_t)slot]);
                    start_action(1u, g.subject, (uint32_t)slot, next);
                    goto next;
                }
                publish_status_text("请选择主体");
            }
        }
next:
        AI_YIELD(g.main_line);
    }
    AI_END()
    return 0;
}

int fenestra_module_entry(const FxModuleServices *base)
{
    if (!base || base->abi != FX_ABI || base->bytes != sizeof(FxServiceModule))
        return 1;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange) return 2;
    const uint32_t required = FX_SDK_MENU | FX_SDK_BINDING | FX_SDK_QUERY;
    if ((api->capabilities & required) != required) return 3;
    if (g.action_active) return action_step(api);
    return main_step(api);
}
