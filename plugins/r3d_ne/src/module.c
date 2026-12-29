/*
 * r3d_ne portable module adapter.
 *
 * No firmware addresses or native callbacks: all actions are copied SDK
 * service requests. Card I/O stays behind the APP_READY gate; disabling or a
 * STOP event restores the stock camera state with camera.video.r3d_ne CLEAR.
 */
#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "fenestra_z63_menu3.h"
#include "r3d_ne_policy.h"

enum {
    R3D_UI_PAGE_ID = 1u,
    R3D_UI_SWITCH_ID = 2u,
    R3D_UI_ACTION_ID = 3u,
};

enum {
    WAIT_NONE = 0u,
    WAIT_UI_PUT,
    WAIT_UI_POLL,
    WAIT_M3_SYNC_POLL,
    WAIT_R3D_OPEN,
    WAIT_R3D_STATUS,
    WAIT_R3D_ACTION,
    WAIT_CARD_OPEN,
    WAIT_CFG_LOAD,
    WAIT_CFG_SAVE,
    WAIT_STOP_CLEAR,
    WAIT_STOP_M3_UNREG,
    WAIT_STOP_CLOSE,
    WAIT_STOP_EVENT,
};

enum {
    STATUS_JOB_BOOT = 0u,
    STATUS_JOB_REFRESH,
    STATUS_JOB_VERIFY,
    STATUS_JOB_PICK,
};

enum {
    STOP_CLOSE_NONE = 0u,
    STOP_CLOSE_CARD,
    STOP_CLOSE_R3D,
};

static FxSdkClient client;
static uint32_t waiting;
static uint32_t ui_stage;
static uint32_t ui_dirty;
static char ui_text[FX_UI_TEXT] = "R3D NE 关";

static uint64_t r3d_binding;
static uint64_t card_binding;
static uint64_t menu_binding;
static uint32_t m3_mutex_handle;
static uint32_t m3_unsupported;
static uint32_t m3_badge_handle;
static uint32_t m3_badge_done;
static uint32_t m3_synced_val = 2u;
static uint32_t m2_ext_handle;
static uint32_t m2_ext_done;
static uint32_t m2_ext_poll_turn;
static uint32_t gate_enabled = 1u;
static uint64_t r3d_open_retry_at;
static uint64_t ready_retry_at;
static uint64_t clear_retry_at;

static uint32_t have_status;
static uint32_t status_revision;
static uint32_t status_mode;
static uint32_t current_enabled;
static uint32_t status_refresh;
static uint32_t status_job;
static uint32_t status_retries;

static uint32_t app_ready;

static uint32_t config_load_pending;
static uint32_t config_load_done;
static uint32_t config_save_pending;
static uint32_t config_save_value;
static uint64_t config_retry_at;

static uint32_t action_pending;
static uint32_t action_target;
static uint32_t action_restore;
static uint32_t action_subop;
static uint32_t busy_attempts;
static r3d_ne_set_t action_set;

static uint32_t stop_requested;
static uint32_t stop_clear_done;
static uint32_t stop_close_kind;
static uint32_t stop_drain_started;
static uint32_t stop_done;

static void copy_text(char *dst, size_t capacity, const char *src)
{
    size_t i = 0u;
    if (!dst || !capacity) return;
    if (src) {
        while (src[i] && i + 1u < capacity) {
            dst[i] = src[i];
            ++i;
        }
    }
    dst[i] = '\0';
}

static void set_text(const char *text)
{
    copy_text(ui_text, sizeof(ui_text), text);
    ui_dirty = 1u;
}

static uint32_t read_u32_le(const uint8_t *src)
{
    return (uint32_t)src[0] | ((uint32_t)src[1] << 8) |
           ((uint32_t)src[2] << 16) | ((uint32_t)src[3] << 24);
}

static void decode_status(const FxServiceReply *reply, r3d_ne_status_t *out)
{
    out->revision = read_u32_le(reply->data + 0u);
    out->state = read_u32_le(reply->data + 4u);
    out->enabled = read_u32_le(reply->data + 8u);
    out->mode_id = read_u32_le(reply->data + 12u);
    out->last_result = read_u32_le(reply->data + 16u);
    out->flags = read_u32_le(reply->data + 20u);
}

static int submit_result(FxResult result, uint32_t kind)
{
    if (result != FX_OK) {
        waiting = WAIT_NONE;
        return (int)result;
    }
    waiting = kind;
    return 0;
}

static int submit_binding_close(const FxServiceModule *api, uint64_t token,
                                uint32_t kind)
{
    return submit_result(
        fx_sdk_platform(&client, api, FX_BIND_CLOSE, token, 0u, 0u, 0, 0u),
        kind);
}

static const uint16_t k_r3d_title_zh[] = {'R','3','D',' ','N','E',0u};
static const uint16_t k_r3d_title_en[] = {'R','3','D',' ','N','E',0u};

static void copy_u16_r3d(uint16_t *dst, uint32_t cap, const uint16_t *src) {
    uint32_t i = 0u;
    while (i + 1u < cap && src && src[i]) { dst[i] = src[i]; ++i; }
    while (i < cap) dst[i++] = 0u;
}

static int submit_m3_poll(const FxServiceModule *api, uint32_t kind)
{
    return submit_result(
        fx_sdk_platform(&client, api, FX_BIND_CALL, menu_binding,
                        FX_Z63_M3_CMD(FX_Z63_MENU3_POLL_EVENT), 0u, 0, 0u), kind);
}

static int submit_m3_unregister(const FxServiceModule *api, uint32_t kind)
{
    uint32_t handle = m3_badge_handle ? m3_badge_handle : m3_mutex_handle;
    return submit_result(
        fx_sdk_platform(&client, api, FX_BIND_CALL, menu_binding,
                        FX_Z63_M3_CMD(FX_Z63_MENU3_UNREGISTER), 0u,
                        &handle, (uint32_t)sizeof(handle)), kind);
}

static void finish_m3_unregister(const FxServiceReply *reply)
{
    if (reply->result != FX_OK && reply->result != FX_EMPTY && reply->result != FX_STALE &&
        reply->result != FX_ARGUMENT && reply->result != FX_CAPABILITY)
        return;
    if (m3_badge_handle) {
        m3_badge_handle = 0u;
    } else {
        m3_mutex_handle = 0u;
        m3_badge_done = 0u;
        m3_synced_val = 2u;
    }
}

static int submit_ui_put(const FxServiceModule *api)
{
    if (!menu_binding) {
        ui_stage = 0u;
        return submit_result(
            fx_sdk_open(&client, api, FX_Z63_MENU_BINDING, FX_Z63_MENU_VERSION),
            WAIT_UI_PUT);
    }
    if (!gate_enabled && (m3_badge_handle || m3_mutex_handle)) {
        ui_stage = 5u;
        return submit_m3_unregister(api, WAIT_UI_PUT);
    }
    if (gate_enabled && !m3_mutex_handle && !m3_unsupported) {
        ui_stage = 1u;
        FxZ63Menu3Mutex mx = {0};
        mx.size = (uint32_t)sizeof(mx);
        mx.version = FX_Z63_MENU3_VERSION;
        mx.group = 2u;
        mx.page_id = FX_Z63_M3_PAGE_VIDEO_FILE;
        mx.group_key = 2u;
        mx.option_id = FX_Z63_M3_FILE_SINGLE_ID;
        mx.flags = FX_Z63_M3_FLAG_KEEP_GATE;
        mx.order = 50;
        copy_text(mx.id, sizeof(mx.id), "r3d_ne.mode");
        copy_text(mx.badge, sizeof(mx.badge), "R3D NE");
        copy_u16_r3d(mx.title_zh, FX_Z63_MENU3_TITLE_UTF16, k_r3d_title_zh);
        copy_u16_r3d(mx.title_en, FX_Z63_MENU3_TITLE_UTF16, k_r3d_title_en);
        copy_u16_r3d(mx.help_zh, FX_Z63_MENU3_HELP_UTF16, u"R3D NE 在视频品质(N-RAW)选高品质或标准。");
        copy_u16_r3d(mx.help_en, FX_Z63_MENU3_HELP_UTF16, u"R3D NE: N-RAW High or Normal");
        return submit_result(
            fx_sdk_platform(&client, api, FX_BIND_CALL, menu_binding,
                            FX_Z63_M3_CMD(FX_Z63_MENU3_MUTEX_OPTION), 0u,
                            &mx, (uint32_t)sizeof(mx)),
            WAIT_UI_PUT);
    }
    if (gate_enabled && m3_mutex_handle && !m3_badge_done) {
        ui_stage = 6u;
        FxZ63Menu3Badge badge = {0};
        badge.size = (uint32_t)sizeof(badge);
        badge.version = FX_Z63_MENU3_VERSION;
        badge.group = 2u;
        badge.page_id = FX_Z63_M3_PAGE_VIDEO_ROOT;
        badge.row_id = 0x31b8u;
        badge.handle = m3_mutex_handle;
        return submit_result(
            fx_sdk_platform(&client, api, FX_BIND_CALL, menu_binding,
                            FX_Z63_M3_CMD(FX_Z63_MENU3_BADGE_BIND), 0u,
                            &badge, (uint32_t)sizeof(badge)),
            WAIT_UI_PUT);
    }
    if (!m2_ext_handle && !m2_ext_done) {
        ui_stage = 2u;
        FxZ63Menu2Row row = {0};
        row.size = (uint32_t)sizeof(row);
        row.version = FX_Z63_MENU2_VERSION;
        copy_text(row.id, sizeof(row.id), "r3d_ne.gate");
        row.place = FX_Z63_MENU_PLACE_CAT_VIDEO;
        row.control = FX_Z63_MENU2_CONTROL_TOGGLE;
        row.order = 50;
        copy_u16_r3d(row.title_zh, FX_Z63_MENU2_TEXT_UTF16, k_r3d_title_zh);
        copy_u16_r3d(row.title_en, FX_Z63_MENU2_TEXT_UTF16, k_r3d_title_en);
        copy_u16_r3d(row.help_zh, FX_Z63_MENU2_HELP_UTF16, u"开关 R3D NE 视频格式功能。");
        copy_u16_r3d(row.help_en, FX_Z63_MENU2_HELP_UTF16, u"Toggle R3D NE recording.");
        row.value = gate_enabled ? 1u : 0u;
        row.visible = 1u;
        row.enabled = 1u;
        return submit_result(
            fx_sdk_z63_menu2_register(&client, api, menu_binding, &row),
            WAIT_UI_PUT);
    }
    /* A queued native pick has already changed the mark and its linked badge. */
    if (m3_mutex_handle && have_status && m3_synced_val != current_enabled)
        return submit_m3_poll(api, WAIT_M3_SYNC_POLL);
    ui_stage = 4u;
    if (m2_ext_handle) {
        FxZ63Menu2Update upd = {0};
        upd.handle = m2_ext_handle;
        upd.value = gate_enabled ? 1u : 0u;
        upd.visible = 1u;
        upd.enabled = 1u;
        return submit_result(
            fx_sdk_z63_menu2_update(&client, api, menu_binding, &upd),
            WAIT_UI_PUT);
    }
    ui_dirty = 0u;
    return 0;
}

static int submit_status(const FxServiceModule *api, uint32_t job)
{
    status_job = job;
    if (job != STATUS_JOB_VERIFY) status_refresh = 0u;
    return submit_result(
        fx_sdk_platform(&client, api, FX_BIND_CALL, r3d_binding,
                        R3D_NE_SERVICE_STATUS, 0u, 0, 0u),
        WAIT_R3D_STATUS);
}

static int submit_action_request(const FxServiceModule *api, uint32_t operation)
{
    action_subop = operation;
    if (operation == R3D_NE_SERVICE_SET) {
        return submit_result(
            fx_sdk_platform(&client, api, FX_BIND_CALL, r3d_binding,
                            operation, 0u, &action_set,
                            (uint32_t)sizeof(action_set)),
            WAIT_R3D_ACTION);
    }
    return submit_result(
        fx_sdk_platform(&client, api, FX_BIND_CALL, r3d_binding,
                        R3D_NE_SERVICE_CLEAR, 0u, 0, 0u),
        WAIT_R3D_ACTION);
}

static int submit_action(const FxServiceModule *api)
{
    r3d_ne_action_t action;
    if (!have_status) {
        action_pending = 0u;
        status_refresh = 1u;
        return 0;
    }
    action = r3d_ne_plan_action(action_target != 0u, status_revision,
                                status_mode, &action_set);
    if (action == R3D_NE_ACTION_CLEAR) {
        action_pending = 0u;
        busy_attempts = 0u;
        set_text("正在恢复默认");
        return submit_action_request(api, R3D_NE_SERVICE_CLEAR);
    }
    if (action == R3D_NE_ACTION_SET) {
        r3d_ne_result_t checked = r3d_ne_set_check(
            &action_set, (uint32_t)sizeof(action_set), status_revision, 0, 1);
        if (checked != R3D_NE_RESULT_OK) {
            action_pending = 0u;
            set_text("模式或状态不可用");
            status_refresh = 1u;
            return 0;
        }
        action_pending = 0u;
        busy_attempts = 0u;
        set_text("正在启用 R3D NE");
        return submit_action_request(api, R3D_NE_SERVICE_SET);
    }
    action_pending = 0u;
    set_text(action == R3D_NE_ACTION_INVALID_MODE ? "模式不可用" : "无法执行");
    status_refresh = 1u;
    return 0;
}

static int submit_card_open(const FxServiceModule *api)
{
    return submit_result(
        fx_sdk_open(&client, api, FX_Z63_CARD_CONFIG_BINDING,
                    FX_Z63_CARD_CONFIG_VERSION),
        WAIT_CARD_OPEN);
}

/* The settings are this module's own record; the Port names the file. */
static int submit_cfg_load(const FxServiceModule *api)
{
    FxZ63CardConfigRecord record;
    return submit_result(
        fx_sdk_z63_plugin_config_read(&client, api, card_binding, &record),
        WAIT_CFG_LOAD);
}

static int submit_cfg_save(const FxServiceModule *api)
{
    FxZ63CardConfigRecord record = {0};
    record.path = FX_Z63_CARD_CONFIG_PATH_PLUGIN;
    record.bytes = FX_Z63_CARD_CONFIG_RECORD_BYTES;
    r3d_ne_config_encode(config_save_value, 0u, record.record);
    return submit_result(
        fx_sdk_z63_plugin_config_write(&client, api, card_binding, &record),
        WAIT_CFG_SAVE);
}

/* No card yet, or a recording is running: the same request works later. */
static int config_try_later(const FxServiceModule *api, uint32_t result)
{
    if (result != FX_BUSY && result != FX_TIMEOUT && result != FX_INTERRUPTED)
        return 0;
    config_retry_at = api->time_ms + 1000u;
    return 1;
}

static int submit_stop_clear(const FxServiceModule *api)
{
    return submit_result(
        fx_sdk_platform(&client, api, FX_BIND_CALL, r3d_binding,
                        R3D_NE_SERVICE_CLEAR, 0u, 0, 0u),
        WAIT_STOP_CLEAR);
}

static int submit_stop_binding_close(const FxServiceModule *api,
                                     uint64_t token, uint32_t kind)
{
    stop_close_kind = kind;
    return submit_binding_close(api, token, WAIT_STOP_CLOSE);
}

static int submit_stop_event(const FxServiceModule *api)
{
    stop_drain_started = 1u;
    return submit_result(
        fx_sdk_submit(&client, api, FX_S_EVENT, 0, 0, 0u),
        WAIT_STOP_EVENT);
}

static void mark_app_ready_from_status(void)
{
    app_ready = 1u;
    config_load_pending = !config_load_done;
}

static void skip_saved_config(void)
{
    if (app_ready) return;
    /* An early choice supersedes saved settings but cannot authorize card I/O. */
    config_load_pending = 0u;
    config_load_done = 1u;
}

static FxResult handle_ui_event(const FxUiEvent *event)
{
    if (!event) return FX_OK;
    if (event->control == R3D_UI_SWITCH_ID &&
        (event->event == FX_INPUT_CHANGE ||
         event->event == FX_INPUT_ACCEPT ||
         event->event == FX_INPUT_ACTIVATE)) {
        skip_saved_config();
        if (!r3d_binding || !have_status) {
            set_text("服务尚未就绪");
            return FX_OK;
        }
        switch (r3d_ne_option_action(event->value, current_enabled,
                                     status_mode)) {
        case R3D_NE_OPTION_APPLY:
            /* The saved choice must not come after this one. */
            config_load_pending = 0u;
            config_load_done = 1u;
            action_pending = 1u;
            action_target = event->value ? 1u : 0u;
            action_restore = 0u;
            busy_attempts = 0u;
            break;
        case R3D_NE_OPTION_MODE_UNAVAILABLE:
            set_text("模式不可用");
            status_refresh = 1u;
            break;
        case R3D_NE_OPTION_REFRESH:
        default:
            status_refresh = 1u;
            break;
        }
        return FX_OK;
    }
    if (event->control == R3D_UI_ACTION_ID &&
        event->event == FX_INPUT_ACTIVATE) {
        skip_saved_config();
        status_refresh = 1u;
    }
    return FX_OK;
}

static int submit_ui_poll(const FxServiceModule *api)
{
    if (menu_binding && (m3_mutex_handle || m2_ext_handle)) {
        if (m3_mutex_handle && (!m2_ext_handle || !(++m2_ext_poll_turn & 1u)))
            return submit_m3_poll(api, WAIT_UI_POLL);
        return submit_result(
            fx_sdk_z63_menu2_event(&client, api, menu_binding, m2_ext_handle),
            WAIT_UI_POLL);
    }
    return submit_result(fx_sdk_events(&client, api), WAIT_UI_POLL);
}

static FxResult handle_status_reply(const FxServiceReply *reply)
{
    uint32_t job = status_job;
    r3d_ne_status_t status;
    if (reply->result == FX_OK &&
        reply->bytes == (uint32_t)sizeof(r3d_ne_status_t)) {
        decode_status(reply, &status);
        if (!app_ready && (status.flags & R3D_NE_FLAG_READY)) mark_app_ready_from_status();
        status_revision = status.revision;
        status_mode = status.mode_id;
        current_enabled = r3d_ne_status_enabled(&status) ? 1u : 0u;
        have_status = 1u;
        if (job == STATUS_JOB_PICK) {
            if (current_enabled && (status.flags & R3D_NE_FLAG_READY)) {
                /* The stock UI can apply the choice before delivering the event. */
                config_load_pending = 0u;
                config_load_done = 1u;
                config_save_value = 1u;
                config_save_pending = 1u;
                return FX_OK;
            }
            FxUiEvent event = {.control = R3D_UI_SWITCH_ID, .event = FX_INPUT_CHANGE, .value = 1u};
            return handle_ui_event(&event);
        }
        if (job == STATUS_JOB_VERIFY) {
            busy_attempts = 0u;
            if (action_target ? current_enabled : status.enabled == 0u) {
                if (action_restore) {
                    set_text(action_target ? "已恢复 R3D NE" : "已恢复默认");
                    action_restore = 0u;
                } else {
                    set_text(action_target ? "R3D NE 已启用" : "R3D NE 已关闭");
                    config_save_pending = 1u;
                    config_save_value = action_target;
                    action_restore = 0u;
                }
            } else {
                set_text("操作未生效");
                action_restore = 0u;
            }
        } else {
            set_text(current_enabled ? "R3D NE 开" : "R3D NE 关");
        }
        ui_dirty = 1u;
        return FX_OK;
    }
    if (job == STATUS_JOB_VERIFY) {
        busy_attempts = 0u;
        action_restore = 0u;
    }
    have_status = 0u;
    set_text("状态不可用");
    return FX_OK;
}

static FxResult handle_reply(const FxServiceModule *api, uint32_t kind,
                             const FxServiceReply *reply)
{
    switch (kind) {
    case WAIT_UI_PUT:
        if (reply->result == FX_BUSY) return FX_OK;
        if (ui_stage == 1u && (reply->result == FX_CAPABILITY || reply->result == FX_ARGUMENT)) {
            m3_unsupported = 1u;
            ui_stage = 2u;
            ui_dirty = 1u;
            return FX_OK;
        }
        if (ui_stage == 3u && (reply->result == FX_CAPABILITY || reply->result == FX_ARGUMENT)) {
            m3_synced_val = current_enabled ? 1u : 0u;
            ui_stage = 4u;
            ui_dirty = 1u;
            return FX_OK;
        }
        if (ui_stage == 5u) {
            finish_m3_unregister(reply);
            ui_dirty = 1u;
            return FX_OK;
        }
        if (ui_stage == 6u) {
            if (reply->result == FX_OK) m3_badge_handle = (uint32_t)reply->value[0];
            m3_badge_done = 1u;
            ui_dirty = 1u;
            return FX_OK;
        }
        if (reply->result != FX_OK) {
            ui_stage = 3u; /* do not wedge the worker on menu failure */
            ui_dirty = 0u;
            return FX_OK;
        }
        if (ui_stage == 0u && reply->value[0]) {
            menu_binding = reply->value[0];
            ui_stage = 1u;
            ui_dirty = 1u;
        } else if (ui_stage == 1u && reply->value[0]) {
            m3_mutex_handle = (uint32_t)reply->value[0];
            ui_stage = 2u;
            ui_dirty = 1u;
        } else if (ui_stage == 2u) {
            if (reply->value[0]) m2_ext_handle = (uint32_t)reply->value[0];
            m2_ext_done = 1u;
            ui_stage = 3u;
            ui_dirty = 1u;
        } else if (ui_stage == 3u) {
            m3_synced_val = current_enabled ? 1u : 0u;
            ui_stage = 4u;
            ui_dirty = 1u;
        } else {
            ui_stage = 3u;
            ui_dirty = 0u;
        }
        return FX_OK;

    case WAIT_M3_SYNC_POLL:
    case WAIT_UI_POLL: {
        if (kind == WAIT_M3_SYNC_POLL && reply->result == FX_EMPTY) {
            ui_stage = 3u;
            FxZ63Menu3SetValue sv = {m3_mutex_handle, current_enabled ? 1 : 0};
            return (FxResult)submit_result(
                fx_sdk_platform(&client, api, FX_BIND_CALL, menu_binding,
                                FX_Z63_M3_CMD(FX_Z63_MENU3_SET_VALUE), 0u,
                                &sv, (uint32_t)sizeof(sv)), WAIT_UI_PUT);
        }
        if (reply->result == FX_STALE) {
            m2_ext_handle = 0u;
            m2_ext_done = 0u;
            ui_stage = 2u;
            ui_dirty = 1u;
        } else if (reply->result == FX_OK && reply->bytes == sizeof(FxZ63Menu3Event)) {
            const uint8_t *d = reply->data;
            uint32_t eh = read_u32_le(d), ek = read_u32_le(d + 4u);
            uint32_t ro = read_u32_le(d + 16u);
            if (eh == m3_mutex_handle && ek == FX_Z63_M3_EV_MUTEX_SELECT &&
                ro == FX_Z63_M3_FILE_SINGLE_ID && gate_enabled) {
                /* A pick can also race a SET_VALUE already in flight. */
                m3_synced_val = 2u;
                ui_dirty = 1u;
                if (r3d_binding)
                    return (FxResult)submit_status(api, STATUS_JOB_PICK);
                FxUiEvent event = {.control = R3D_UI_SWITCH_ID, .event = FX_INPUT_CHANGE, .value = 1u};
                return handle_ui_event(&event);
            }
            if (eh == m3_mutex_handle && ek == FX_Z63_M3_EV_STOCK_SELECT) {
                m3_synced_val = 2u;
                ui_dirty = 1u;
                /* The Port may already have cleared R3D, including on a 6-to-6 pick. */
                config_load_pending = 0u;
                config_load_done = 1u;
                config_save_pending = 0u;
                action_target = 0u;
                action_pending = 1u;
                action_restore = 0u;
                busy_attempts = 0u;
                return FX_OK;
            }
        } else if (m2_ext_handle && reply->result == FX_OK && reply->bytes == sizeof(FxZ63Menu2Event)) {
            const uint8_t *data = reply->data;
            FxZ63Menu2Event ev = {read_u32_le(data), read_u32_le(data + 4u),
                                  read_u32_le(data + 8u), read_u32_le(data + 12u)};
            if (ev.handle == m2_ext_handle && ev.event == FX_Z63_MENU2_CONTROL_TOGGLE &&
                ev.value <= 1u && !ev.reserved) {
                gate_enabled = ev.value;
                ui_dirty = 1u;
                if (ev.value == 0u) {
                    if (current_enabled || action_pending) {
                        FxUiEvent event = {.control = R3D_UI_SWITCH_ID, .event = FX_INPUT_CHANGE, .value = 0u};
                        return handle_ui_event(&event);
                    }
                    return FX_OK;
                }
                if (m3_unsupported) {
                    FxUiEvent event = {.control = R3D_UI_SWITCH_ID, .event = FX_INPUT_CHANGE, .value = 1u};
                    return handle_ui_event(&event);
                }
                return FX_OK;
            }
        }
        return FX_OK;
    }

    case WAIT_R3D_OPEN: {
        if (reply->result == FX_OK && reply->value[0]) {
            r3d_binding = reply->value[0];
            r3d_open_retry_at = 0u;
            have_status = 0u;
            status_refresh = 1u;
            set_text("正在读取状态");
            return FX_OK;
        }
        {
            r3d_ne_result_t mapped = reply->result == FX_CAPABILITY
                ? R3D_NE_RESULT_CAPABILITY : R3D_NE_RESULT_OK;
            int long_retry = r3d_ne_open_should_retry(
                mapped, (uint32_t)reply->value[0]);
            uint64_t delay = long_retry ? R3D_NE_OPEN_RETRY_MS
                                        : (reply->result == FX_INTERRUPTED
                                               ? 250u : 1000u);
            r3d_open_retry_at = api->time_ms + delay;
            set_text("R3D 服务不可用");
        }
        return FX_OK;
    }

    case WAIT_R3D_STATUS:
        /* A contended read must not turn PICK or VERIFY into a fresh boot poll. */
        if (reply->result == FX_BUSY && (status_job == STATUS_JOB_PICK || status_job == STATUS_JOB_VERIFY) &&
            r3d_ne_retry_busy(&status_retries))
            return (FxResult)submit_status(api, status_job);
        status_retries = 0u;
        return handle_status_reply(reply);

    case WAIT_R3D_ACTION:
        if (reply->result == FX_BUSY) {
            if (action_subop == R3D_NE_SERVICE_CLEAR) {
                clear_retry_at = api->time_ms + 500u;
                action_pending = 1u;
                return FX_OK;
            }
            if (r3d_ne_retry_busy(&busy_attempts)) {
                return (FxResult)submit_action_request(api, action_subop);
            }
            busy_attempts = 0u;
            action_restore = 0u;
            set_text("设备忙，稍后重试");
            status_refresh = 1u;
            return FX_OK;
        }
        if (reply->result == FX_OK) {
            return (FxResult)submit_status(api, STATUS_JOB_VERIFY);
        }
        if (action_subop == R3D_NE_SERVICE_CLEAR) {
            r3d_ne_result_t mapped = r3d_ne_clear_result(0, 1);
            set_text(mapped == R3D_NE_RESULT_IO ? "恢复失败" : "无法恢复");
        } else {
            set_text(reply->result == FX_STALE
                         ? "状态已过期" : "请求被拒绝");
        }
        busy_attempts = 0u;
        action_restore = 0u;
        status_refresh = 1u;
        return FX_OK;

    case WAIT_CARD_OPEN: {
        int was_save = config_save_pending != 0u;
        int was_load = config_load_pending != 0u && !config_load_done;
        if (reply->result == FX_OK && reply->value[0]) {
            card_binding = reply->value[0];
            return FX_OK;
        }
        if (config_try_later(api, reply->result)) return FX_OK;
        config_load_pending = 0u;
        config_load_done = 1u;
        config_save_pending = 0u;
        set_text(was_save && !was_load
                     ? "已应用，配置未保存" : "卡配置服务不可用");
        return FX_OK;
    }

    case WAIT_CFG_LOAD: {
        const uint8_t *record = reply->data + offsetof(FxZ63CardConfigRecord, record);
        uint32_t value0 = 0u;
        uint32_t value1 = 0u;
        if (config_try_later(api, reply->result)) return FX_OK;
        /* A choice made while this was on its way wins. */
        if (config_load_done) return FX_OK;
        config_load_pending = 0u;
        config_load_done = 1u;
        if (reply->result == FX_EMPTY) return FX_OK;
        if (reply->result != FX_OK ||
            reply->bytes != (uint32_t)sizeof(FxZ63CardConfigRecord) ||
            read_u32_le(reply->data) != FX_Z63_CARD_CONFIG_PATH_PLUGIN ||
            read_u32_le(reply->data + 4u) != FX_Z63_CARD_CONFIG_RECORD_BYTES ||
            read_u32_le(reply->data + 8u) || read_u32_le(reply->data + 12u) ||
            !r3d_ne_config_decode(record, &value0, &value1)) {
            set_text("配置无效");
            return FX_OK;
        }
        if (action_pending || !gate_enabled) return FX_OK;
        switch (r3d_ne_restore_action(1, value0, current_enabled,
                                      status_mode)) {
        case R3D_NE_RESTORE_APPLY:
            action_pending = 1u;
            action_target = value0 ? 1u : 0u;
            action_restore = 1u;
            busy_attempts = 0u;
            break;
        case R3D_NE_RESTORE_MODE_UNAVAILABLE:
            set_text("保存的 R3D 模式不可用");
            break;
        case R3D_NE_RESTORE_IGNORE:
        default:
            break;
        }
        return FX_OK;
    }

    case WAIT_CFG_SAVE:
        if (config_try_later(api, reply->result)) return FX_OK;
        config_save_pending = 0u;
        set_text(reply->result == FX_OK ? "已应用并保存" : "已应用，保存失败");
        return FX_OK;

    default:
        return FX_INTEGRITY;
    }
}

static FxResult handle_stop_reply(const FxServiceModule *api, uint32_t kind,
                                  const FxServiceReply *reply)
{
    if (kind == WAIT_STOP_CLEAR) {
        if (reply->result == FX_BUSY &&
            r3d_ne_retry_busy(&busy_attempts)) {
            return (FxResult)submit_stop_clear(api);
        }
        (void)r3d_ne_clear_result(
            reply->result == FX_BUSY ? 1 : 0,
            reply->result != FX_OK && reply->result != FX_BUSY);
        busy_attempts = 0u;
        stop_clear_done = 1u;
        return FX_OK;
    }
    if (kind == WAIT_STOP_M3_UNREG) {
        finish_m3_unregister(reply);
        return FX_OK;
    }
    if (kind == WAIT_STOP_CLOSE) {
        switch (stop_close_kind) {
        case STOP_CLOSE_CARD:
            card_binding = 0u;
            break;
        case STOP_CLOSE_R3D:
            r3d_binding = 0u;
            break;
        case STOP_CLOSE_NONE:
        default:
            break;
        }
        stop_close_kind = STOP_CLOSE_NONE;
        return FX_OK;
    }
    if (kind == WAIT_STOP_EVENT) {
        if (reply->result == FX_OK) {
            return (FxResult)submit_stop_event(api);
        }
        stop_done = 1u;
        return FX_OK;
    }
    return FX_OK;
}

static void capture_pending_for_stop(uint32_t kind,
                                     const FxServiceReply *reply)
{
    if (reply->result != FX_OK) return;
    switch (kind) {
    case WAIT_UI_PUT:
        if (ui_stage == 0u) menu_binding = reply->value[0];
        if (ui_stage == 1u) m3_mutex_handle = (uint32_t)reply->value[0];
        if (ui_stage == 5u) finish_m3_unregister(reply);
        if (ui_stage == 6u) m3_badge_handle = (uint32_t)reply->value[0];
        break;
    case WAIT_R3D_OPEN:
        if (reply->value[0]) r3d_binding = reply->value[0];
        break;
    case WAIT_CARD_OPEN:
        if (reply->value[0]) card_binding = reply->value[0];
        break;
    default:
        break;
    }
}

static FxResult drive_stop(const FxServiceModule *api)
{
    if (stop_done) return FX_OK;
    if (!stop_clear_done) {
        if (!r3d_binding) {
            stop_clear_done = 1u;
        } else {
            busy_attempts = 0u;
            return (FxResult)submit_stop_clear(api);
        }
    }
    if (menu_binding && (m3_badge_handle || m3_mutex_handle)) {
        return (FxResult)submit_m3_unregister(api, WAIT_STOP_M3_UNREG);
    }
    if (card_binding) {
        return (FxResult)submit_stop_binding_close(
            api, card_binding, STOP_CLOSE_CARD);
    }
    if (r3d_binding) {
        return (FxResult)submit_stop_binding_close(
            api, r3d_binding, STOP_CLOSE_R3D);
    }
    if (!stop_drain_started) {
        return (FxResult)submit_stop_event(api);
    }
    return FX_OK;
}

static FxResult drive_normal(const FxServiceModule *api)
{
    if (ui_stage < 3u) return (FxResult)submit_ui_put(api);

    if (!r3d_binding) {
        if (api->time_ms < r3d_open_retry_at)
            return (FxResult)submit_ui_poll(api);
        return (FxResult)submit_result(
            fx_sdk_open(&client, api, R3D_NE_BINDING,
                        R3D_NE_BINDING_VERSION),
            WAIT_R3D_OPEN);
    }
    if (!have_status || status_refresh) {
        uint32_t job = have_status ? STATUS_JOB_REFRESH : STATUS_JOB_BOOT;
        return (FxResult)submit_status(api, job);
    }
    if (!app_ready) {
        if (api->time_ms < ready_retry_at) return (FxResult)submit_ui_poll(api);
        ready_retry_at = api->time_ms + 500u;
        return (FxResult)submit_status(api, STATUS_JOB_REFRESH);
    }
    if (action_pending && (action_target || api->time_ms >= clear_retry_at))
        return (FxResult)submit_action(api);
    if (!action_pending && api->time_ms >= config_retry_at &&
        ((config_load_pending && !config_load_done) || config_save_pending)) {
        if (!card_binding) return (FxResult)submit_card_open(api);
        if (config_load_pending && !config_load_done)
            return (FxResult)submit_cfg_load(api);
        return (FxResult)submit_cfg_save(api);
    }
    if (ui_dirty) return (FxResult)submit_ui_put(api);
    return (FxResult)submit_ui_poll(api);
}

int fenestra_module_entry(const FxModuleServices *base)
{
    const uint32_t required = FX_SDK_QUERY | FX_SDK_FILES |
                              FX_SDK_MENU | FX_SDK_BINDING;
    const FxServiceModule *api;
    if (!base || base->abi != FX_ABI ||
        base->bytes < (uint32_t)sizeof(FxServiceModule)) {
        return FX_ARGUMENT;
    }
    api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange)
        return FX_CAPABILITY;
    if ((api->capabilities & required) != required)
        return FX_CAPABILITY;
    if (api->event == FX_EVENT_STOP) stop_requested = 1u;

    if (client.pending) {
        FxServiceReply reply;
        uint32_t kind;
        FxResult taken = fx_sdk_take(&client, api, &reply);
        if (taken == FX_BUSY) return 0;
        if (taken != FX_OK) return (int)taken;
        kind = waiting;
        waiting = WAIT_NONE;
        if (kind == WAIT_STOP_CLEAR || kind == WAIT_STOP_M3_UNREG ||
            kind == WAIT_STOP_CLOSE || kind == WAIT_STOP_EVENT) {
            FxResult handled = handle_stop_reply(api, kind, &reply);
            if (handled != FX_OK) return (int)handled;
        } else if (stop_requested) {
            capture_pending_for_stop(kind, &reply);
        } else {
            FxResult handled = handle_reply(api, kind, &reply);
            if (handled != FX_OK) return (int)handled;
        }
    }
    if (client.pending) return 0;
    if (stop_requested) return (int)drive_stop(api);
    return (int)drive_normal(api);
}
