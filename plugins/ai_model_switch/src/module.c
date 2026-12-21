/* AI model menu and policy state machine for the C2.01 IPU model switch. */
#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "ai_models_policy.h"

#define UI_PAGE_ID 1u
#define UI_CHOICE_ID 2u
#define UI_ACTION_ID 3u

typedef struct {
    FxSdkClient client;
    FxServiceReply reply;
    uint32_t main_line, ui_line, action_line;
    uint64_t callback_binding, ai_binding, menu_binding;
    uint32_t m2_handle, m2_shown_valid, m2_shown_val, m2_dirty;
    uint32_t ui_ready, ui_dirty;
    uint32_t subject, variants[FX_Z63_AI_SLOT_COUNT], active_mask, last_result;
    uint32_t request_sequence, request_kind;
    uint32_t action_active, action_mode, action_subject, action_slot;
    uint32_t action_variant, action_want_apply, action_legacy_try;
    int32_t action_ack_result;
    char status[FX_UI_TEXT];
    FxZ63AiSpec specs[FX_Z63_AI_SLOT_COUNT];
    FxZ63AiApply apply;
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

static const uint32_t k_ai_bird_variants[FX_Z63_MENU2_OPTIONS] = {
    FX_Z63_AI_VARIANT_STOCK, FX_Z63_AI_VARIANT_OPT,
    FX_Z63_AI_VARIANT_BIRD_V3, FX_Z63_AI_VARIANT_BIRD_V4,
};
static const uint16_t k_ai_title_zh[] = {'A','I',' ',0x9e1fu,0x7c7bu,0x6a21u,0x578bu,0u}; /* AI 鸟类模型 */
static const uint16_t k_ai_title_en[] = {'A','I',' ','B','i','r','d',' ','M','o','d','e','l',0u};
static const uint16_t k_ai_opt0[] = {0x539fu,0x5382u,0u}; /* 原厂 */
static const uint16_t k_ai_opt1[] = {0x4f18u,0x5316u,0u}; /* 优化 */
static const uint16_t k_ai_opt2[] = {'V','3',0u};
static const uint16_t k_ai_opt3[] = {'V','4',0u};

static void copy_u16_ai(uint16_t *dst, uint32_t cap, const uint16_t *src) {
    uint32_t i = 0u;
    while (i + 1u < cap && src && src[i]) { dst[i] = src[i]; ++i; }
    while (i < cap) dst[i++] = 0u;
}

static uint32_t ai_variant_to_idx(uint32_t variant) {
    for (uint32_t i = 0u; i < FX_Z63_MENU2_OPTIONS; ++i)
        if (k_ai_bird_variants[i] == variant) return i;
    return 0u;
}

static void ai_fill_opts(uint16_t opts[FX_Z63_MENU2_OPTIONS][FX_Z63_MENU2_OPTION_UTF16]) {
    copy_u16_ai(opts[0], FX_Z63_MENU2_OPTION_UTF16, k_ai_opt0);
    copy_u16_ai(opts[1], FX_Z63_MENU2_OPTION_UTF16, k_ai_opt1);
    copy_u16_ai(opts[2], FX_Z63_MENU2_OPTION_UTF16, k_ai_opt2);
    copy_u16_ai(opts[3], FX_Z63_MENU2_OPTION_UTF16, k_ai_opt3);
}

static int ui_step(const FxServiceModule *api)
{
    if (g.ui_ready && !g.ui_dirty && !g.m2_dirty) return 1;
    AI_TAKE();
    AI_START(g.ui_line)
    if (!g.menu_binding) {
        AI_CALL(g.ui_line,
                fx_sdk_open(&g.client, api, FX_Z63_MENU_BINDING, FX_Z63_MENU_VERSION));
        if (g.reply.result != FX_OK || !g.reply.value[0]) goto retry;
        g.menu_binding = g.reply.value[0];
    }
    if (!g.m2_handle) {
        FxZ63Menu2Row row;
        zero_bytes(&row, (uint32_t)sizeof(row));
        row.size = (uint32_t)sizeof(row);
        row.version = FX_Z63_MENU2_VERSION;
        copy_text(row.id, (uint32_t)sizeof(row.id), "aimodels.bird");
        row.place = FX_Z63_MENU_PLACE_CAT_FOCUS;
        row.control = FX_Z63_MENU2_CONTROL_CHOICE;
        row.order = 10;
        copy_u16_ai(row.title_zh, FX_Z63_MENU2_TEXT_UTF16, k_ai_title_zh);
        copy_u16_ai(row.title_en, FX_Z63_MENU2_TEXT_UTF16, k_ai_title_en);
        ai_fill_opts(row.options);
        row.option_count = FX_Z63_MENU2_OPTIONS;
        row.value = ai_variant_to_idx(g.variants[FX_Z63_AI_SLOT_BIRD]);
        row.visible = 1u;
        row.enabled = 1u;
        AI_CALL(g.ui_line,
                fx_sdk_z63_menu2_register(&g.client, api, g.menu_binding, &row));
        if (g.reply.result != FX_OK || !g.reply.value[0]) goto retry;
        g.m2_handle = (uint32_t)g.reply.value[0];
        g.ui_ready = 1u;
        g.m2_shown_valid = 0u;
        g.m2_dirty = 1u;
    }
    {
        FxZ63Menu2Update upd;
        zero_bytes(&upd, (uint32_t)sizeof(upd));
        upd.handle = g.m2_handle;
        upd.value = ai_variant_to_idx(g.variants[FX_Z63_AI_SLOT_BIRD]);
        upd.visible = 1u;
        upd.enabled = 1u;
        ai_fill_opts(upd.options);
        AI_CALL(g.ui_line,
                fx_sdk_z63_menu2_update(&g.client, api, g.menu_binding, &upd));
        if (g.reply.result != FX_OK) goto retry;
        g.m2_shown_val = upd.value;
        g.m2_shown_valid = 1u;
    }
    g.ui_dirty = 0u;
    g.m2_dirty = 0u;
    g.ui_line = 0u;
    return 1;
retry:
    g.ui_dirty = 1u;
    g.m2_dirty = 1u;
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
    g.action_legacy_try = 0u;
    g.action_ack_result = 0;
    g.action_line = 0u;
    g.action_active = 1u;
    if (mode == 1u) {
        g.subject = subject;
        publish_status_text(ai_subject_label(subject));
    }
}

static int action_step(const FxServiceModule *api)
{
    if (!g.action_active) return 1;
    AI_TAKE();
    AI_START(g.action_line)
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
    for (uint32_t i = 0u; i < FX_Z63_AI_SLOT_COUNT; ++i)
        g.variants[i] = FX_Z63_AI_VARIANT_STOCK;
    if (g.action_want_apply) {
        for (;;) {
            if (!ai_build_apply(&g.apply, g.action_slot, g.action_variant,
                                g.action_legacy_try ? 1 : 0)) {
                g.action_ack_result = (int32_t)FX_ARGUMENT;
                publish_status_text("模型不可用");
                goto done;
            }
            AI_CALL(g.action_line,
                    fx_sdk_z63_ai_apply(&g.client, api, g.ai_binding, &g.apply));
            if (g.reply.result == FX_IO && !g.action_legacy_try) {
                g.action_legacy_try = 1u;
                continue;
            }
            break;
        }
        if (g.reply.result != FX_OK) {
            g.action_ack_result = (int32_t)g.reply.result;
            g.last_result = (uint32_t)g.reply.result;
            publish_status_text("模型不可用，保留原厂");
            goto done;
        }
        g.variants[g.action_slot] = g.action_variant;
        g.active_mask |= UINT32_C(1) << g.action_slot;
        g.last_result = FX_OK;
        if (g.action_mode == 1u) {
            copy_text(g.status, (uint32_t)sizeof(g.status),
                      ai_subject_label(g.action_subject));
            describe_model();
            g.ui_dirty = 1u;
        }
    } else if (g.action_mode == 1u) {
        publish_status_text("原厂模型");
    }
done:
    if (g.action_mode == 0u) {
        AI_CALL(g.action_line,
                fx_sdk_z63_callback_ack(&g.client, api, g.callback_binding,
                                        FX_Z63_CB_AI_MODEL, g.request_sequence,
                                        g.action_ack_result));
        g.request_sequence = 0u;
        publish_status_text("已恢复原厂模型");
    }
    g.action_active = 0u;
    g.action_line = 0u;
    g.ui_dirty = 1u;
    return 1;
    AI_END()
    return 1;
}

static int main_step(const FxServiceModule *api)
{
    AI_TAKE();
    AI_START(g.main_line)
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

    for (;;) {
        MAIN_WAIT_UI();

        AI_CALL(g.main_line,
                fx_sdk_z63_callback_poll(&g.client, api, g.callback_binding,
                                         FX_Z63_CB_AI_MODEL));
        if (g.reply.result != FX_OK) return 4;
        if (g.reply.value[0]) {
            g.request_sequence = (uint32_t)g.reply.value[0];
            g.request_kind = (uint32_t)g.reply.value[1];
            start_action(0u, g.subject, FX_Z63_AI_SLOT_COUNT,
                         FX_Z63_AI_VARIANT_STOCK);
            return 0;
        }

        AI_CALL(g.main_line,
                fx_sdk_z63_menu2_event(&g.client, api, g.menu_binding, g.m2_handle));
        if (g.reply.result == FX_OK && g.reply.bytes >= 8u) {
            const uint8_t *p = g.reply.data;
            uint32_t ev = (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
                          ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
            uint32_t val = (uint32_t)p[4] | ((uint32_t)p[5] << 8) |
                           ((uint32_t)p[6] << 16) | ((uint32_t)p[7] << 24);
            if (ev == FX_Z63_MENU2_CONTROL_CHOICE && val < FX_Z63_MENU2_OPTIONS) {
                g.m2_shown_valid = 0u;
                g.m2_dirty = 1u;
                start_action(1u, FX_Z63_AI_BIRD, FX_Z63_AI_SLOT_BIRD,
                             k_ai_bird_variants[val]);
                return 0;
            }
        }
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
