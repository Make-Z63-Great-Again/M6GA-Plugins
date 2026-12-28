/* Portable Fn3 input policy. Only the checked, matching Port route may
 * deliver the chord. The plugin owns configuration and assignment policy. */
#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "fenestra_z63_menu3.h"
#include "fn3_policy.h"

enum { FN3_OFF = 0, FN3_ON = 1, FN3_ERR_WRITE = -3 };

enum { FN3_EXPIRED_LIST = 4u, FN3_LIST = 5u };

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
static const uint32_t k_keys[3] = {FN3_KEY_F2, FN3_KEY_F3, FN3_KEY_G2};

typedef struct {
    FxSdkClient client;
    FxServiceReply reply;
    uint32_t main_line, work_line;
    uint64_t callback_binding, fn3_binding, menu_binding, gate_binding;
    uint32_t route_verified, request_sequence, request_kind;
    uint32_t menu_open, gate_open, gate_handle, gate_code, gate_on, gate_refresh;
    uint32_t native_handle[3], native_blocked[3], native_status_seen[3];
    uint32_t m3_shortcut_h, m3_shortcut_done;
    uint32_t menu_idx, menu_want_status;
    uint64_t next_menu_ms, next_menu_retry_ms;
    uint32_t picker;
    union {
        FxZ63Menu2Row menu_row;
        FxZ63Menu2Update menu_upd;
        FxZ63Menu2ListChunk list;
    };
    Fn3PolicyCfg cfg;
    Fn3PolicyCfg saved_cfg;
    uint32_t cfg_valid, cfg_enabled, cfg_ready, cfg_restoring;
    uint32_t saved_cfg_valid, saved_cfg_enabled, save_count, save_rc;
    int32_t state;
    int32_t saved_state;
    uint32_t applied, action_enabled;
    uint32_t saved_applied;
    uint32_t i, result;
    int32_t first_error;
    uint32_t last_settings[3], pending_settings[3], settings_seen;
    uint64_t next_settings_ms;
    FxZ63Fn3Status status;
} Fn3State;

static Fn3State g;

static void schedule_publish(void)
{
    g.status.state = g.state;
    g.status.applied = g.applied;
    g.status.cfg_enabled = g.cfg_enabled;
    g.status.cfg_valid_mask = g.cfg_valid ? g.cfg.valid_mask : 0u;
    for (uint32_t i = 0u; i < 3u; ++i)
        g.status.cfg_values[i] = g.cfg_valid ? g.cfg.values[i] : 0u;
    g.status.cfg_save_rc = g.save_rc;
    g.status.cfg_save_count = g.save_count;
    g.status.cfg_ready = g.cfg_ready;
    g.status.cfg_restoring = g.cfg_restoring;
    g.status.diag_step = 0u;
    g.status.diag_rc = g.save_rc;
    g.status.diag_bytes = 0u;
    g.status.reserved = 0u;
}

#define CO_PRE(api) do { \
    if (g.client.pending) { \
        FxResult _taken = fx_sdk_take(&g.client, (api), &g.reply); \
        if (_taken == FX_BUSY) return 0; \
        if (_taken != FX_OK) return -(int)_taken; \
    } \
} while (0)
#define CO_START(line) switch (line) { case 0:
#define CO_CALL(line, expression) do { \
    FxResult _submitted = (expression); \
    if (_submitted == FX_OK) { (line) = __LINE__; return 0; } \
    g.reply.result = (uint32_t)_submitted; \
    g.reply.bytes = 0u; \
    case __LINE__: ; \
} while (0)
#define CO_YIELD(line) do { (line) = __LINE__; return 0; case __LINE__: ; } while (0)
#define CO_END() }

static void set_state(int32_t state)
{
    g.state = state;
    g.applied = state == FN3_ON ? 1u : 0u;
}

static void forget_config(void)
{
    g.cfg_valid = g.cfg_enabled = g.action_enabled = g.cfg_ready = g.settings_seen = 0u;
}

static FxResult read_config(const FxServiceReply *reply)
{
    forget_config();
    if (reply->result == FX_EMPTY) return FX_OK;
    if (reply->result != FX_OK) return reply->result;
    if (reply->bytes == 1u && reply->data[0] == '0') return FX_OK;
    if (!fn3_cfg_parse(&g.cfg, reply->data, reply->bytes)) return FX_INTEGRITY;
    g.cfg_valid = 1u;
    g.cfg_enabled = g.action_enabled = g.cfg.enabled;
    return FX_OK;
}

static int work_step(const FxServiceModule *api)
{
    CO_PRE(api);
    CO_START(g.work_line)
    if (g.request_kind < FX_Z63_CB_FN3_BOOT || g.request_kind > FX_Z63_CB_FN3_RESET) {
        g.result = FX_ARGUMENT;
        goto finish_without_publish;
    }
    /* RESTORE and ARM can arrive without an intervening menu tick.
     * Never consume pending list events from the previous activation. */
    for (g.i = 0u; g.i < 3u; ++g.i)
        if (g.native_status_seen[g.i] >= FN3_LIST)
            g.native_status_seen[g.i] = FN3_EXPIRED_LIST;
    /* Opening a service is not proof of input support. Only a verified
     * binding may be used for cleanup when the gate has since closed. */
    if (g.request_kind != FX_Z63_CB_FN3_BOOT && g.request_kind != FX_Z63_CB_FN3_ARM &&
        !g.route_verified) {
        g.result = FX_CAPABILITY;
        goto finish_without_publish;
    }
    if (!g.fn3_binding) {
        CO_CALL(g.work_line,
                fx_sdk_open(&g.client, api, FX_Z63_FN3_BINDING, FX_Z63_FN3_VERSION));
        if (g.reply.result != FX_OK || !g.reply.value[0]) {
            g.result = (uint32_t)FX_CAPABILITY;
            goto finish_without_publish;
        }
        g.fn3_binding = g.reply.value[0];
    }
    if (g.request_kind == FX_Z63_CB_FN3_BOOT || g.request_kind == FX_Z63_CB_FN3_ARM) {
        CO_CALL(g.work_line,
                fx_sdk_z63_fn3_report_size(&g.client, api, g.fn3_binding));
        if (!fx_sdk_z63_fn3_input_supported(&g.reply)) {
            g.result = FX_CAPABILITY;
            g.cfg_ready = g.settings_seen = 0u;
            if (g.route_verified && g.applied) {
                /* A failed recheck can only release the existing lease. */
                set_state(FN3_OFF);
                CO_CALL(g.work_line,
                        fx_sdk_z63_fn3_set_report(&g.client, api, g.fn3_binding, 0u, 0u));
                if (g.reply.result != FX_OK) g.result = g.reply.result;
            }
            g.route_verified = 0u;
            goto finish_without_publish;
        }
        g.route_verified = 1u;
        g.picker = g.reply.value[2] == FX_Z63_FN3_PICKER_V1;
    }
    g.first_error = 0;
    g.cfg_ready = g.settings_seen = g.cfg_restoring = 0u;
    set_state(FN3_OFF);
    /* Disarm first, including reload after a stale/missing record. On the
     * input route this also releases the Port's managed settings snapshot. */
    CO_CALL(g.work_line,
            fx_sdk_z63_fn3_set_report(&g.client, api, g.fn3_binding, 0u, 0u));
    if (g.reply.result != FX_OK) {
        g.first_error = FN3_ERR_WRITE;
        goto publish;
    }
    if (g.request_kind != FX_Z63_CB_FN3_BOOT && g.request_kind != FX_Z63_CB_FN3_ARM) {
        g.route_verified = 0u;
        if (g.request_kind == FX_Z63_CB_FN3_RESET)
            g.cfg_valid = g.cfg_enabled = g.action_enabled = 0u;
        goto publish;
    }
    CO_CALL(g.work_line, fx_sdk_z63_fn3_cfg_load(&g.client, api, g.fn3_binding));
    g.first_error = (int32_t)read_config(&g.reply);
    if (g.first_error) goto publish;
    if (!g.cfg_enabled) {
        /* Only the packaged legacy '0' may wait for a first assignment.
         * A missing, corrupt or explicitly disabled record stays dormant. */
        if (g.reply.result != FX_OK || g.reply.bytes != 1u || g.reply.data[0] != '0')
            goto publish;
        CO_CALL(g.work_line,
                fx_sdk_z63_fn3_settings_get(&g.client, api, g.fn3_binding, k_keys));
        if (g.reply.result != FX_OK) {
            g.first_error = (int32_t)g.reply.result;
            goto publish;
        }
        for (g.i = 0u; g.i < 3u; ++g.i) g.last_settings[g.i] = (uint32_t)g.reply.value[g.i];
        g.cfg_ready = g.settings_seen = 1u;
        g.next_settings_ms = api->time_ms + 250u;
        goto publish;
    }

    /* Take the observation baseline before enabling input. Unassigned slots
     * keep their live values, even when a valid assignment is zero. */
    CO_CALL(g.work_line,
            fx_sdk_z63_fn3_settings_get(&g.client, api, g.fn3_binding, k_keys));
    if (g.reply.result != FX_OK) {
        g.first_error = (int32_t)g.reply.result;
        goto rollback;
    }
    for (g.i = 0u; g.i < 3u; ++g.i)
        g.last_settings[g.i] = (g.cfg.valid_mask & (1u << g.i)) ?
            g.cfg.values[g.i] : (uint32_t)g.reply.value[g.i];
    if (g.cfg.valid_mask) {
        g.cfg_restoring = 1u;
        CO_CALL(g.work_line,
                fx_sdk_z63_fn3_settings_set(&g.client, api, g.fn3_binding,
                                            k_keys, g.last_settings));
        g.cfg_restoring = 0u;
        if (g.reply.result != FX_OK) {
            g.first_error = (int32_t)g.reply.result;
            goto rollback;
        }
    }
    CO_CALL(g.work_line,
            fx_sdk_z63_fn3_set_report(&g.client, api, g.fn3_binding, 1u, 0u));
    if (g.reply.result != FX_OK) {
        g.first_error = FN3_ERR_WRITE;
        goto rollback;
    }
    g.cfg_ready = g.settings_seen = 1u;
    g.next_settings_ms = api->time_ms + 250u;
    set_state(FN3_ON);
    goto publish;

rollback:
    forget_config();
    set_state(FN3_OFF);
    CO_CALL(g.work_line,
            fx_sdk_z63_fn3_set_report(&g.client, api, g.fn3_binding, 0u, 0u));
    if (g.reply.result != FX_OK) g.first_error = FN3_ERR_WRITE;
publish:
    if (g.first_error) set_state(g.first_error < 0 ? g.first_error : FN3_ERR_WRITE);
    g.result = (uint32_t)g.first_error;
    schedule_publish();
    CO_CALL(g.work_line,
            fx_sdk_z63_fn3_publish_status(&g.client, api, g.fn3_binding, &g.status));
    if (!g.result && g.reply.result != FX_OK) {
        g.result = g.reply.result;
        if (g.applied || g.cfg_ready) {
            g.first_error = (int32_t)g.result;
            goto rollback;
        }
    }
finish_without_publish:
    /* The input probe requires an open gate. If activation was refused,
     * retract our request and keep the original failure for the ACK. */
    if ((g.result || !g.cfg_ready) && g.gate_on && g.gate_code &&
        (g.request_kind == FX_Z63_CB_FN3_BOOT || g.request_kind == FX_Z63_CB_FN3_ARM)) {
        CO_CALL(g.work_line,
                fx_sdk_z63_gate_set(&g.client, api, g.gate_binding, g.gate_code, 0u));
        if (g.reply.result == FX_OK) {
            g.gate_on = 0u;
            g.gate_refresh = 1u;
        }
    }
    /* An external gate reset can request RESTORE without a menu click.
     * A master-off GET masks the dynamic bit, so leave it alone then. */
    if (g.request_kind == FX_Z63_CB_FN3_RESTORE && g.gate_on && g.gate_code) {
        CO_CALL(g.work_line,
                fx_sdk_z63_gate_get(&g.client, api, g.gate_binding, g.gate_code));
        if (g.reply.result == FX_OK && g.reply.value[1] == 1u && !g.reply.value[0]) {
            g.gate_on = 0u;
            g.gate_refresh = 1u;
        }
    }
    CO_CALL(g.work_line,
            fx_sdk_z63_callback_ack(&g.client, api, g.callback_binding,
                                    FX_Z63_CB_FN3, g.request_sequence,
                                    (int32_t)g.result));
    if (g.reply.result != FX_OK) {
        /* A stale owner must relinquish its lease before exiting. */
        if (g.route_verified && (g.applied || g.cfg_ready)) {
            g.cfg_ready = g.settings_seen = 0u;
            set_state(FN3_ERR_WRITE);
            CO_CALL(g.work_line,
                    fx_sdk_z63_fn3_set_report(&g.client, api, g.fn3_binding, 0u, 0u));
        }
        return 4;
    }
    g.request_sequence = 0u;
    g.work_line = 0u;
    return 0;
    CO_END()
    return 0;
}

static void fn3_menu_zero(void *p, uint32_t n)
{
    uint8_t *b = (uint8_t *)p;
    for (uint32_t i = 0u; i < n; ++i) b[i] = 0u;
}

static void fn3_menu_copy_id(char *dst, const char *src)
{
    uint32_t i = 0u;
    while (i + 1u < FX_Z63_MENU2_ID_BYTES && src && src[i]) { dst[i] = src[i]; ++i; }
    while (i < FX_Z63_MENU2_ID_BYTES) dst[i++] = '\0';
}

static void fn3_menu_copy_u16(uint16_t *dst, uint32_t cap, const uint16_t *src)
{
    uint32_t i = 0u;
    while (i + 1u < cap && src && src[i]) { dst[i] = src[i]; ++i; }
    while (i < cap) dst[i++] = 0u;
}

/* Picker v1 uses each mode's C2.01 role order, not a shared function ID. */
typedef struct { uint32_t value; const uint16_t *label; } Fn3Option;
static const Fn3Option options[][6] = {
    {{0, u"无"}, {4, u"AE/AF锁定"}, {9, u"AF-ON"}, {18, u"虚拟水平"}, {34, u"白平衡"}, {39, u"设定优化校准"}},
    {{0, u"无"}, {24, u"保护"}},
    {{0, u"无"}, {18, u"虚拟水平"}, {34, u"白平衡"}},
};

static uint32_t fn3_menu_status_code(uint32_t idx)
{
    if (!g.gate_on) return 1u;
    if (!g.route_verified) return 0u;
    if (g.picker && g.cfg_ready) {
        if (g.cfg_valid && (g.cfg.valid_mask & (1u << idx)))
            return FN3_LIST + 1u + g.cfg.values[idx];
        return FN3_LIST;
    }
    if (g.applied) return 2u;
    if (g.cfg_ready) return 3u;
    return 0u;
}

static const uint16_t *fn3_menu_status_text(uint32_t code)
{
    switch (code) {
    case 1u: return u"未开启";
    case 2u: return u"已启用";
    case 3u: return u"未分配";
    default: return u"不可用";
    }
}

static void fn3_menu_build_gate(FxZ63Menu2Row *row)
{
    fn3_menu_zero(row, (uint32_t)sizeof(*row));
    row->size = (uint32_t)sizeof(*row);
    row->version = FX_Z63_MENU2_VERSION;
    fn3_menu_copy_id(row->id, "fn3.gate");
    row->place = FX_Z63_MENU_PLACE_CAT_ASSIST;
    row->control = FX_Z63_MENU2_CONTROL_TOGGLE;
    row->order = 50;
    fn3_menu_copy_u16(row->title_zh, FX_Z63_MENU2_TEXT_UTF16, u"Fn3 自定义控制");
    fn3_menu_copy_u16(row->title_en, FX_Z63_MENU2_TEXT_UTF16, u"Fn3 combo key");
    fn3_menu_copy_u16(row->help_zh, FX_Z63_MENU2_HELP_UTF16, u"开启后在自定义设定 f2/f3/g2 分配");
    fn3_menu_copy_u16(row->help_en, FX_Z63_MENU2_HELP_UTF16, u"Assign in f2/f3/g2 once on");
    row->value = g.gate_on ? 1u : 0u;
    row->visible = 1u;
    row->enabled = 1u;
}

static void fn3_menu_build_native(FxZ63Menu2Row *row, uint32_t idx, uint32_t status_code)
{
    static const char *const k_ids[3] = {"fn3.f2", "fn3.f3", "fn3.g2"};
    static const uint32_t k_pages[3] = {
        FX_Z63_MENU_PLACE_NATIVE_PAGE(2u, 0x1E5u),
        FX_Z63_MENU_PLACE_NATIVE_PAGE(2u, 0x1EEu),
        FX_Z63_MENU_PLACE_NATIVE_PAGE(2u, 0x211u),
    };
    fn3_menu_zero(row, (uint32_t)sizeof(*row));
    row->size = (uint32_t)sizeof(*row);
    row->version = FX_Z63_MENU2_VERSION;
    fn3_menu_copy_id(row->id, k_ids[idx]);
    row->place = k_pages[idx];
    const int list = status_code >= FN3_LIST;
    row->control = list ? FX_Z63_MENU2_CONTROL_LIST : FX_Z63_MENU2_CONTROL_STATUS;
    row->order = 90;
    fn3_menu_copy_u16(row->title_zh, FX_Z63_MENU2_TEXT_UTF16, u"Fn3 自定义控制");
    fn3_menu_copy_u16(row->title_en, FX_Z63_MENU2_TEXT_UTF16, u"Fn3 combo key");
    row->visible = 1u;
    if (list) {
        if (status_code == FN3_LIST)
            fn3_menu_copy_u16(row->help_zh, FX_Z63_MENU2_HELP_UTF16, u"未分配：选功能并确认保存后生效");
        else
            fn3_menu_copy_u16(row->help_zh, FX_Z63_MENU2_HELP_UTF16, u"选 Fn1+Fn2 功能并确认保存后生效");
        fn3_menu_copy_u16(row->help_en, FX_Z63_MENU2_HELP_UTF16, u"Confirm to save Fn1+Fn2 action");
        return; /* Enable only after the list has been accepted. */
    }
    fn3_menu_copy_u16(row->help_zh, FX_Z63_MENU2_HELP_UTF16,
                      status_code == 3u ? u"请到自定义设定 f2/f3/g2 分配" : u"仅显示 Fn3 状态。");
    fn3_menu_copy_u16(row->help_en, FX_Z63_MENU2_HELP_UTF16, u"Show Fn3 combo key status.");
    row->option_count = 1u;
    fn3_menu_copy_u16(row->options[0], FX_Z63_MENU2_OPTION_UTF16, fn3_menu_status_text(status_code));
}

static void build_list(uint32_t idx)
{
    FxZ63Menu2ListChunk *list = &g.list;
    fn3_menu_zero(list, sizeof(*list));
    list->handle = g.native_handle[idx];
    list->selected = UINT32_MAX;
    for (uint32_t i = 0u; i < COUNT(options[idx]) && options[idx][i].label; ++i) {
        uint32_t pos = 0u;
        if (g.menu_want_status == FN3_LIST + 1u + options[idx][i].value) {
            list->selected = i;
            list->labels[i][pos++] = '*';
            list->labels[i][pos++] = ' ';
        }
        fn3_menu_copy_u16(&list->labels[i][pos], FX_Z63_MENU2_LIST_LABEL_UTF16 - pos,
                          options[idx][i].label);
        ++list->count;
    }
    list->total = list->count;
}

static int main_step(const FxServiceModule *api)
{
    CO_PRE(api);
    CO_START(g.main_line)
    CO_CALL(g.main_line,
            fx_sdk_open(&g.client, api, FX_Z63_CALLBACK_BINDING,
                        FX_Z63_CALLBACK_VERSION));
    if (g.reply.result != FX_OK || !g.reply.value[0]) return 1;
    g.callback_binding = g.reply.value[0];
    CO_CALL(g.main_line,
            fx_sdk_z63_callback_attach(&g.client, api, g.callback_binding,
                                       FX_Z63_CB_FN3));
    if (g.reply.result != FX_OK) return 2;

    for (;;) {
        CO_CALL(g.main_line,
                fx_sdk_z63_callback_poll(&g.client, api, g.callback_binding,
                                         FX_Z63_CB_FN3));
        if (g.reply.result != FX_OK && g.reply.result != FX_EMPTY) return 3;
        if (g.reply.result == FX_OK && g.reply.value[0]) {
            g.request_sequence = (uint32_t)g.reply.value[0];
            g.request_kind = (uint32_t)g.reply.value[1];
            g.work_line = 0u;
            CO_YIELD(g.main_line);
            continue;
        }
        if (api->time_ms >= g.next_menu_retry_ms) {
            if (!g.menu_open) {
                CO_CALL(g.main_line,
                        fx_sdk_open(&g.client, api, FX_Z63_MENU_BINDING, FX_Z63_MENU_VERSION));
                if (g.reply.result == FX_OK && g.reply.value[0]) {
                    g.menu_binding = g.reply.value[0];
                    g.menu_open = 1u;
                } else {
                    g.next_menu_retry_ms = api->time_ms + 5000u;
                }
            } else if (!g.gate_open) {
                CO_CALL(g.main_line,
                        fx_sdk_open(&g.client, api, FX_Z63_GATE_BINDING, FX_Z63_GATE_VERSION));
                if (g.reply.result == FX_OK && g.reply.value[0]) {
                    g.gate_binding = g.reply.value[0];
                    g.gate_open = 1u;
                } else {
                    g.next_menu_retry_ms = api->time_ms + 5000u;
                }
            } else if (!g.gate_handle) {
                fn3_menu_build_gate(&g.menu_row);
                CO_CALL(g.main_line,
                        fx_sdk_z63_menu2_register(&g.client, api, g.menu_binding, &g.menu_row));
                if (g.reply.result == FX_OK && g.reply.value[0]) {
                    g.gate_handle = (uint32_t)g.reply.value[0];
                } else {
                    g.next_menu_retry_ms = api->time_ms + 5000u;
                }
            } else if (!g.gate_code) {
                CO_CALL(g.main_line,
                        fx_sdk_z63_gate_lookup(&g.client, api, g.gate_binding, "fn3.gate"));
                if (g.reply.result == FX_OK && g.reply.value[0]) {
                    g.gate_code = (uint32_t)g.reply.value[0];
                } else {
                    g.next_menu_retry_ms = api->time_ms + 5000u;
                }
            } else if (!g.m3_shortcut_done) {
                static FxZ63Menu3Shortcut sc;
                fn3_menu_zero(&sc, (uint32_t)sizeof(sc));
                sc.size = (uint32_t)sizeof(sc);
                sc.version = FX_Z63_MENU3_VERSION;
                sc.context = FX_Z63_M3_CTX_ANY;
                sc.key_role = FX_Z63_M3_KEY_FN3;
                sc.target_kind = FX_Z63_M3_TARGET_EVENT_ONLY;
                sc.cond[0].kind = FX_Z63_M3_COND_FEATURE_GATE_ON;
                sc.cond[0].target = g.gate_code;
                CO_CALL(g.main_line,
                        fx_sdk_platform(&g.client, api, FX_BIND_CALL, g.menu_binding,
                                        FX_Z63_M3_CMD(FX_Z63_MENU3_KEY_SHORTCUT), 0u,
                                        &sc, (uint32_t)sizeof(sc)));
                if (g.reply.result == FX_OK && g.reply.value[0])
                    g.m3_shortcut_h = (uint32_t)g.reply.value[0];
                g.m3_shortcut_done = 1u;
            } else {
                for (g.menu_idx = 0u; g.menu_idx < 3u; ++g.menu_idx) {
                    if (g.native_blocked[g.menu_idx]) continue;
                    g.menu_want_status = fn3_menu_status_code(g.menu_idx);
                    if (g.native_handle[g.menu_idx] &&
                        (g.native_status_seen[g.menu_idx] == FN3_EXPIRED_LIST ||
                         (g.native_status_seen[g.menu_idx] >= FN3_LIST) != (g.menu_want_status >= FN3_LIST))) {
                        /* Drop both the labels and any queued picks from the previous lease. */
                        const uint32_t req[2] = {g.native_handle[g.menu_idx], 0u};
                        CO_CALL(g.main_line, fx_sdk_z63_menu2(&g.client, api, g.menu_binding,
                                FX_Z63_MENU2_UNREGISTER, req, sizeof(req)));
                        if (g.reply.result != FX_OK && g.reply.result != FX_STALE) continue;
                        g.native_handle[g.menu_idx] = 0u;
                    }
                    if (!g.native_handle[g.menu_idx]) {
                        fn3_menu_build_native(&g.menu_row, g.menu_idx, g.menu_want_status);
                        CO_CALL(g.main_line,
                                fx_sdk_z63_menu2_register(&g.client, api, g.menu_binding, &g.menu_row));
                        if (g.reply.result != FX_OK || !g.reply.value[0]) {
                            if (g.reply.result == FX_ARGUMENT || g.reply.result == FX_CAPABILITY)
                                g.native_blocked[g.menu_idx] = 1u;
                            else g.next_menu_retry_ms = api->time_ms + 1000u;
                            continue;
                        }
                        g.native_handle[g.menu_idx] = (uint32_t)g.reply.value[0];
                        g.native_status_seen[g.menu_idx] = g.menu_want_status < FN3_LIST ?
                                                          g.menu_want_status : UINT32_MAX;
                    }
                    if (g.native_status_seen[g.menu_idx] == g.menu_want_status) continue;
                    if (g.menu_want_status >= FN3_LIST) {
                        build_list(g.menu_idx);
                        CO_CALL(g.main_line, fx_sdk_z63_menu2(&g.client, api, g.menu_binding,
                                FX_Z63_MENU2_LIST_SET, &g.list, sizeof(g.list)));
                        if (g.reply.result != FX_OK) {
                            if (g.reply.result == FX_STALE) g.native_handle[g.menu_idx] = 0u;
                            else g.next_menu_retry_ms = api->time_ms + 1000u;
                            continue;
                        }
                    }
                    fn3_menu_zero(&g.menu_upd, sizeof(g.menu_upd));
                    g.menu_upd.handle = g.native_handle[g.menu_idx];
                    g.menu_upd.visible = g.menu_upd.enabled = 1u;
                    if (g.menu_want_status < FN3_LIST)
                        fn3_menu_copy_u16(g.menu_upd.options[0], FX_Z63_MENU2_OPTION_UTF16,
                                          fn3_menu_status_text(g.menu_want_status));
                    CO_CALL(g.main_line,
                            fx_sdk_z63_menu2_update(&g.client, api, g.menu_binding, &g.menu_upd));
                    if (g.reply.result == FX_OK)
                        g.native_status_seen[g.menu_idx] = g.menu_want_status;
                    else if (g.reply.result == FX_STALE) g.native_handle[g.menu_idx] = 0u;
                }
                if (api->time_ms >= g.next_menu_ms) {
                    g.next_menu_ms = api->time_ms + 250u;
                    CO_CALL(g.main_line,
                            fx_sdk_z63_menu2_event(&g.client, api, g.menu_binding, g.gate_handle));
                    if (g.reply.result == FX_OK && g.reply.bytes == sizeof(FxZ63Menu2Event)) {
                        FxZ63Menu2Event ev;
                        for (g.i = 0u; g.i < sizeof(ev); ++g.i)
                            ((uint8_t *)&ev)[g.i] = g.reply.data[g.i];
                        if (ev.handle == g.gate_handle && ev.event == FX_Z63_MENU2_CONTROL_TOGGLE &&
                            !ev.reserved && ev.value <= 1u) {
                            g.menu_want_status = ev.value;
                            CO_CALL(g.main_line,
                                    fx_sdk_z63_gate_set(&g.client, api, g.gate_binding,
                                                        g.gate_code, g.menu_want_status));
                            if (g.reply.result == FX_OK) {
                                g.gate_on = g.menu_want_status;
                                if (!g.gate_on) g.cfg_ready = g.settings_seen = 0u;
                            } else {
                                g.gate_refresh = 1u;
                            }
                        }
                    } else if (g.reply.result == FX_STALE) {
                        g.gate_handle = g.gate_code = g.gate_on = g.gate_refresh = 0u;
                    }
                    if (g.m3_shortcut_h) {
                        CO_CALL(g.main_line,
                                fx_sdk_platform(&g.client, api, FX_BIND_CALL, g.menu_binding,
                                                FX_Z63_M3_CMD(FX_Z63_MENU3_POLL_EVENT), 0u,
                                                0, 0u));
                        if (g.reply.result == FX_OK && g.reply.bytes == sizeof(FxZ63Menu3Event)) {
                            FxZ63Menu3Event ev3;
                            for (g.i = 0u; g.i < sizeof(ev3); ++g.i)
                                ((uint8_t *)&ev3)[g.i] = g.reply.data[g.i];
                            if (ev3.kind == FX_Z63_M3_EV_KEY_SHORTCUT &&
                                ev3.page_id == FX_Z63_M3_KEY_FN3 && g.gate_on)
                                g.next_settings_ms = api->time_ms;
                        }
                    }
                }
                /* The UI toggles before SET. Repair its value on rejection. */
                if (g.gate_refresh) {
                    fn3_menu_zero(&g.menu_upd, (uint32_t)sizeof(g.menu_upd));
                    g.menu_upd.handle = g.gate_handle;
                    g.menu_upd.value = g.gate_on;
                    g.menu_upd.visible = g.menu_upd.enabled = 1u;
                    CO_CALL(g.main_line,
                            fx_sdk_z63_menu2_update(&g.client, api, g.menu_binding, &g.menu_upd));
                    if (g.reply.result == FX_OK) g.gate_refresh = 0u;
                    else if (g.reply.result == FX_STALE)
                        g.gate_handle = g.gate_code = g.gate_on = g.gate_refresh = 0u;
                }
            }
        }
        if (g.route_verified && g.cfg_ready &&
            api->time_ms >= g.next_settings_ms) {
            g.next_settings_ms = api->time_ms + 250u;
            CO_CALL(g.main_line,
                    fx_sdk_z63_fn3_settings_get(&g.client, api, g.fn3_binding, k_keys));
            if (g.reply.result == FX_OK) {
                uint32_t changed = 0u;
                if (!g.settings_seen) {
                    for (g.i = 0u; g.i < 3u; ++g.i)
                        g.last_settings[g.i] = (uint32_t)g.reply.value[g.i];
                    g.settings_seen = 1u;
                } else {
                    for (g.i = 0u; g.i < 3u; ++g.i)
                        if (g.last_settings[g.i] != (uint32_t)g.reply.value[g.i])
                            changed |= UINT32_C(1) << g.i;
                }
                if (!changed && g.picker && g.gate_on) {
                    /* Only the Port may consume a real native list confirmation.
                     * There is no setting key or value in this request. */
                    uint32_t rows[3];
                    for (g.i = 0u; g.i < 3u; ++g.i)
                        rows[g.i] = g.native_status_seen[g.i] >= FN3_LIST ? g.native_handle[g.i] : 0u;
                    CO_CALL(g.main_line, fx_sdk_platform(&g.client, api, FX_BIND_CALL, g.fn3_binding,
                            FX_Z63_FN3_ASSIGN, 0u, rows, sizeof(rows)));
                    if (g.reply.result == FX_EMPTY || g.reply.result == FX_BUSY) continue;
                    if (g.reply.result != FX_OK || g.reply.bytes != sizeof(g.cfg) || g.reply.value[0] > 1u ||
                        !fn3_cfg_parse(&g.cfg, g.reply.data, g.reply.bytes) || !g.cfg.enabled) {
                        g.save_rc = g.reply.result ? g.reply.result : FX_INTEGRITY;
                        goto pick_failed;
                    }
                    g.cfg_valid = g.cfg_enabled = 1u;
                    g.save_count += (uint32_t)g.reply.value[0];
                    for (g.i = 0u; g.i < 3u; ++g.i)
                        if (g.cfg.valid_mask & (1u << g.i)) g.last_settings[g.i] = g.cfg.values[g.i];
                    CO_CALL(g.main_line, fx_sdk_z63_fn3_set_report(&g.client, api, g.fn3_binding, 1u, 0u));
                    if (g.reply.result != FX_OK) goto pick_failed;
                    g.save_rc = 0u;
                    g.action_enabled = 1u;
                    set_state(FN3_ON);
                    schedule_publish();
                    CO_CALL(g.main_line, fx_sdk_z63_fn3_publish_status(&g.client, api, g.fn3_binding, &g.status));
                    if (g.reply.result != FX_OK) goto pick_failed;
                    continue;
pick_failed:
                    if (g.reply.result != FX_OK) g.save_rc = g.reply.result;
                    CO_CALL(g.main_line, fx_sdk_z63_gate_set(&g.client, api, g.gate_binding, g.gate_code, 0u));
                    if (g.reply.result == FX_OK) {
                        g.gate_on = 0u;
                        g.gate_refresh = 1u;
                    }
                    goto stop_observing;
                }
                if (changed) {
                    g.saved_cfg = g.cfg;
                    g.saved_cfg_valid = g.cfg_valid;
                    g.saved_cfg_enabled = g.cfg_enabled;
                    g.saved_state = g.state;
                    g.saved_applied = g.applied;
                    uint32_t values[3];
                    for (g.i = 0u; g.i < 3u; ++g.i)
                        values[g.i] = (changed & (UINT32_C(1) << g.i))
                            ? (uint32_t)g.reply.value[g.i]
                            : (g.cfg_valid ? g.cfg.values[g.i] : 0u);
                    for (g.i = 0u; g.i < 3u; ++g.i)
                        g.pending_settings[g.i] = (uint32_t)g.reply.value[g.i];
                    uint32_t mask = g.cfg_valid ? g.cfg.valid_mask : 0u;
                    mask |= changed;
                    fn3_cfg_build(&g.cfg, 1u, mask, values);
                    g.cfg_valid = 1u;
                    g.cfg_enabled = 1u;
                    CO_CALL(g.main_line,
                            fx_sdk_z63_fn3_cfg_store(&g.client, api, g.fn3_binding,
                                                     &g.cfg, sizeof(g.cfg)));
                    if (g.reply.result == FX_OK) {
                        ++g.save_count;
                        g.save_rc = 0u;
                        /* Only the first committed assignment can arm from '0'.
                         * Re-arming a live report would clear its release latch. */
                        if (!g.applied) {
                            CO_CALL(g.main_line,
                                    fx_sdk_z63_fn3_set_report(&g.client, api,
                                                              g.fn3_binding, 1u, 0u));
                            if (g.reply.result != FX_OK) goto stop_observing;
                            g.action_enabled = 1u;
                            set_state(FN3_ON);
                        }
                        for (g.i = 0u; g.i < 3u; ++g.i)
                            g.last_settings[g.i] = g.pending_settings[g.i];
                    } else {
                        g.cfg = g.saved_cfg;
                        g.cfg_valid = g.saved_cfg_valid;
                        g.cfg_enabled = g.saved_cfg_enabled;
                        g.state = g.saved_state;
                        g.applied = g.saved_applied;
                        g.save_rc = g.reply.result;
                        /* A missing/replaced primary or failed recovery needs
                         * a fresh opt-in. Do not overwrite it on the next tick. */
                        if (g.save_rc == FX_STALE || g.save_rc == FX_EMPTY ||
                            g.save_rc == FX_STATE || g.save_rc == FX_ARGUMENT)
                            goto stop_observing;
                    }
                    schedule_publish();
                    CO_CALL(g.main_line,
                            fx_sdk_z63_fn3_publish_status(&g.client, api,
                                                          g.fn3_binding, &g.status));
                    if (g.reply.result != FX_OK) goto stop_observing;
                }
            } else {
stop_observing:
                forget_config();
                set_state(FN3_ERR_WRITE);
                CO_CALL(g.main_line,
                        fx_sdk_z63_fn3_set_report(&g.client, api, g.fn3_binding, 0u, 0u));
                if (g.reply.result != FX_OK) return 5;
                schedule_publish();
                CO_CALL(g.main_line,
                        fx_sdk_z63_fn3_publish_status(&g.client, api, g.fn3_binding, &g.status));
            }
        }
        CO_YIELD(g.main_line);
    }
    CO_END()
    return 0;
}

int fenestra_module_entry(const FxModuleServices *base)
{
    if (!base || base->abi != FX_ABI || base->bytes != sizeof(FxServiceModule))
        return 1;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange) return 2;
    if ((api->capabilities & FX_SDK_BINDING) != FX_SDK_BINDING)
        return 3;
    if (g.request_sequence) return work_step(api);
    return main_step(api);
}
