/*
 * r3d_ne portable module adapter.
 *
 * No firmware addresses or native callbacks: all actions are copied SDK
 * service requests. Card I/O stays behind the APP_READY gate; disabling or a
 * STOP event restores the stock camera state with camera.video.r3d_ne CLEAR.
 */
#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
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
    WAIT_R3D_OPEN,
    WAIT_R3D_STATUS,
    WAIT_R3D_ACTION,
    WAIT_READY_PROBE_OPEN,
    WAIT_READY_PROBE_CLOSE,
    WAIT_CARD_OPEN,
    WAIT_CFG_LOAD_OPEN,
    WAIT_CFG_LOAD_READ,
    WAIT_CFG_LOAD_CLOSE,
    WAIT_CFG_SAVE_OPEN,
    WAIT_CFG_SAVE_WRITE,
    WAIT_CFG_SAVE_CLOSE,
    WAIT_STOP_CLEAR,
    WAIT_STOP_CLOSE,
    WAIT_STOP_EVENT,
};

enum {
    STATUS_JOB_BOOT = 0u,
    STATUS_JOB_REFRESH,
    STATUS_JOB_VERIFY,
};

enum {
    READY_PROBE_INIT = 0u,
    READY_PROBE_WAIT,
    READY_PROBE_READY,
    READY_PROBE_UNAVAILABLE,
};

enum {
    STOP_CLOSE_NONE = 0u,
    STOP_CLOSE_FILE,
    STOP_CLOSE_READY_PROBE,
    STOP_CLOSE_CARD,
    STOP_CLOSE_R3D,
};

static FxSdkClient client;
static uint32_t waiting;
static uint32_t ui_stage;
static uint32_t ui_dirty;
static uint32_t ui_event_seen;
static char ui_text[FX_UI_TEXT] = "R3D NE 关";

static uint64_t r3d_binding;
static uint64_t card_binding;
static uint64_t ready_probe_binding;
static uint64_t menu_binding;
static uint32_t m2_handle;
static uint32_t m2_shown_valid;
static uint64_t file_handle;
static uint64_t r3d_open_retry_at;
static uint64_t ready_probe_retry_at;

static uint32_t have_status;
static uint32_t status_revision;
static uint32_t status_mode;
static uint32_t current_enabled;
static uint32_t status_refresh;
static uint32_t status_job;

static uint32_t app_ready;
static uint32_t ready_probe_state;

static uint32_t config_load_pending;
static uint32_t config_load_done;
static uint32_t config_save_pending;
static uint32_t config_save_value;
static uint32_t config_write_ok;
static uint32_t config_read_used;
static uint32_t config_read_ok;
static uint32_t card_blocked;
static uint8_t config_record[R3D_NE_CONFIG_BYTES];
static uint8_t config_read[R3D_NE_CONFIG_BYTES];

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

static int submit_ui_put(const FxServiceModule *api)
{
    if (!menu_binding) {
        ui_stage = 0u;
        return submit_result(
            fx_sdk_open(&client, api, FX_Z63_MENU_BINDING, FX_Z63_MENU_VERSION),
            WAIT_UI_PUT);
    }
    if (!m2_handle) {
        ui_stage = 1u;
        FxZ63Menu2Row row = {0};
        row.size = (uint32_t)sizeof(row);
        row.version = FX_Z63_MENU2_VERSION;
        copy_text(row.id, sizeof(row.id), "r3d_ne.mode");
        row.place = FX_Z63_MENU_PLACE_CAT_VIDEO;
        row.control = FX_Z63_MENU2_CONTROL_TOGGLE;
        row.order = 50;
        copy_u16_r3d(row.title_zh, FX_Z63_MENU2_TEXT_UTF16, k_r3d_title_zh);
        copy_u16_r3d(row.title_en, FX_Z63_MENU2_TEXT_UTF16, k_r3d_title_en);
        row.value = current_enabled ? 1u : 0u;
        row.visible = 1u;
        row.enabled = 1u;
        return submit_result(
            fx_sdk_z63_menu2_register(&client, api, menu_binding, &row),
            WAIT_UI_PUT);
    }
    ui_stage = 3u;
    FxZ63Menu2Update upd = {0};
    upd.handle = m2_handle;
    upd.value = current_enabled ? 1u : 0u;
    upd.visible = 1u;
    upd.enabled = 1u;
    return submit_result(
        fx_sdk_z63_menu2_update(&client, api, menu_binding, &upd),
        WAIT_UI_PUT);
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
        set_text("正在恢复原厂");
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

static int submit_ready_probe(const FxServiceModule *api)
{
    /* Side-effect-free APP_READY probe on Z6III C2.01. The attach path rejects
     * with FX_INTERRUPTED until APP_READY; targets without it fall back to the
     * first UI event, which can only occur after the native menu is live. */
    const char probe[] = "z63.file";
    ready_probe_state = READY_PROBE_WAIT;
    return submit_result(
        fx_sdk_open(&client, api, probe, R3D_NE_BINDING_VERSION),
        WAIT_READY_PROBE_OPEN);
}

static FxFileRequest file_request(uint64_t handle, uint32_t bytes,
                                  uint32_t mode, int with_path)
{
    FxFileRequest request = {0};
    request.handle = handle;
    request.bytes = bytes;
    request.mode = mode;
    if (with_path) {
        copy_text(request.name, sizeof(request.name), R3D_NE_CONFIG_PATH);
    }
    return request;
}

static int submit_card_open(const FxServiceModule *api)
{
    return submit_result(
        fx_sdk_open(&client, api, "card.files", R3D_NE_BINDING_VERSION),
        WAIT_CARD_OPEN);
}

static int submit_cfg_load_open(const FxServiceModule *api)
{
    FxFileRequest request = file_request(
        0u, 0u, FX_FILE_READ_ONLY, 1);
    config_read_used = 0u;
    config_read_ok = 1u;
    return submit_result(
        fx_sdk_platform(&client, api, FX_BIND_CALL, card_binding,
                        FX_FILE_OPEN, 0u, &request,
                        (uint32_t)sizeof(request)),
        WAIT_CFG_LOAD_OPEN);
}

static int submit_cfg_load_read(const FxServiceModule *api)
{
    FxFileRequest request = file_request(
        file_handle, R3D_NE_CONFIG_BYTES - config_read_used, 0u, 0);
    return submit_result(
        fx_sdk_platform(&client, api, FX_BIND_CALL, card_binding,
                        FX_FILE_READ, 0u, &request,
                        (uint32_t)sizeof(request)),
        WAIT_CFG_LOAD_READ);
}

static int submit_cfg_load_close(const FxServiceModule *api)
{
    FxFileRequest request = file_request(file_handle, 0u, 0u, 0);
    return submit_result(
        fx_sdk_platform(&client, api, FX_BIND_CALL, card_binding,
                        FX_FILE_CLOSE, 0u, &request,
                        (uint32_t)sizeof(request)),
        WAIT_CFG_LOAD_CLOSE);
}

static int submit_cfg_save_open(const FxServiceModule *api)
{
    FxFileRequest request = file_request(
        0u, 0u, FX_FILE_WRITE_TRUNCATE, 1);
    r3d_ne_config_encode(config_save_value, 0u, config_record);
    config_write_ok = 0u;
    return submit_result(
        fx_sdk_platform(&client, api, FX_BIND_CALL, card_binding,
                        FX_FILE_OPEN, 0u, &request,
                        (uint32_t)sizeof(request)),
        WAIT_CFG_SAVE_OPEN);
}

static int submit_cfg_save_close(const FxServiceModule *api)
{
    FxFileRequest request = file_request(file_handle, 0u, 0u, 0);
    return submit_result(
        fx_sdk_platform(&client, api, FX_BIND_CALL, card_binding,
                        FX_FILE_CLOSE, 0u, &request,
                        (uint32_t)sizeof(request)),
        WAIT_CFG_SAVE_CLOSE);
}

static int submit_stop_clear(const FxServiceModule *api)
{
    return submit_result(
        fx_sdk_platform(&client, api, FX_BIND_CALL, r3d_binding,
                        R3D_NE_SERVICE_CLEAR, 0u, 0, 0u),
        WAIT_STOP_CLEAR);
}

static int submit_stop_file_close(const FxServiceModule *api)
{
    FxFileRequest request = file_request(file_handle, 0u, 0u, 0);
    stop_close_kind = STOP_CLOSE_FILE;
    return submit_result(
        fx_sdk_platform(&client, api, FX_BIND_CALL, card_binding,
                        FX_FILE_CLOSE, 0u, &request,
                        (uint32_t)sizeof(request)),
        WAIT_STOP_CLOSE);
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

static void mark_app_ready_from_probe(void)
{
    app_ready = 1u;
    ready_probe_state = READY_PROBE_READY;
    config_load_pending = 1u;
    config_load_done = 0u;
}

static void mark_app_ready_from_ui(void)
{
    if (app_ready) return;
    /* A native menu event proves APP_READY. Skip the boot config replay so a
     * stale saved preference cannot override the user's explicit action. */
    app_ready = 1u;
    ready_probe_state = READY_PROBE_READY;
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
        ui_event_seen = 1u;
        mark_app_ready_from_ui();
        if (!r3d_binding || !have_status) {
            set_text("服务尚未就绪");
            return FX_OK;
        }
        switch (r3d_ne_option_action(event->value, current_enabled,
                                     status_mode)) {
        case R3D_NE_OPTION_APPLY:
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
        ui_event_seen = 1u;
        mark_app_ready_from_ui();
        status_refresh = 1u;
    }
    return FX_OK;
}

static int submit_ui_poll(const FxServiceModule *api)
{
    if (menu_binding && m2_handle)
        return submit_result(
            fx_sdk_z63_menu2_event(&client, api, menu_binding, m2_handle),
            WAIT_UI_POLL);
    return submit_result(fx_sdk_events(&client, api), WAIT_UI_POLL);
}

static FxResult handle_status_reply(const FxServiceReply *reply)
{
    uint32_t job = status_job;
    r3d_ne_status_t status;
    if (reply->result == FX_OK &&
        reply->bytes >= (uint32_t)sizeof(r3d_ne_status_t)) {
        decode_status(reply, &status);
        status_revision = status.revision;
        status_mode = status.mode_id;
        current_enabled = status.enabled ? 1u : 0u;
        have_status = 1u;
        if (job == STATUS_JOB_VERIFY) {
            busy_attempts = 0u;
            if (r3d_ne_apply_verified(status.enabled, action_target)) {
                if (action_restore) {
                    set_text(action_target ? "已恢复 R3D NE" : "已恢复原厂");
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
            m2_handle = (uint32_t)reply->value[0];
            m2_shown_valid = 0u;
            ui_stage = 3u;
            ui_dirty = 1u;
        } else {
            m2_shown_valid = 1u;
            ui_stage = 3u;
            ui_dirty = 0u;
        }
        return FX_OK;

    case WAIT_UI_POLL:
        if (reply->result == FX_OK && reply->bytes >= 8u && m2_handle) {
            const uint8_t *p = reply->data;
            uint32_t ev = (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
                          ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
            uint32_t val = (uint32_t)p[4] | ((uint32_t)p[5] << 8) |
                           ((uint32_t)p[6] << 16) | ((uint32_t)p[7] << 24);
            if (ev == FX_Z63_MENU2_CONTROL_TOGGLE) {
                m2_shown_valid = 0u;
                ui_dirty = 1u;
                FxUiEvent event = {0};
                event.control = R3D_UI_SWITCH_ID;
                event.event = FX_INPUT_CHANGE;
                event.value = val ? 1u : 0u;
                return handle_ui_event(&event);
            }
        }
        return FX_OK;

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
        return handle_status_reply(reply);

    case WAIT_R3D_ACTION:
        if (reply->result == FX_BUSY) {
            if (r3d_ne_retry_busy(&busy_attempts)) {
                return (FxResult)submit_action_request(api, action_subop);
            }
            if (action_subop == R3D_NE_SERVICE_CLEAR)
                (void)r3d_ne_clear_result(1, 0);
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

    case WAIT_READY_PROBE_OPEN:
        if (reply->result == FX_OK && reply->value[0]) {
            ready_probe_binding = reply->value[0];
            return (FxResult)submit_binding_close(
                api, ready_probe_binding, WAIT_READY_PROBE_CLOSE);
        }
        if (reply->result == FX_INTERRUPTED ||
            reply->result == FX_STATE ||
            reply->result == FX_BUSY) {
            ready_probe_state = READY_PROBE_WAIT;
            ready_probe_retry_at = api->time_ms + 250u;
        } else if (reply->result == FX_CAPABILITY && !reply->value[0]) {
            ready_probe_state = READY_PROBE_UNAVAILABLE;
        } else {
            ready_probe_state = READY_PROBE_WAIT;
            ready_probe_retry_at = api->time_ms + 1000u;
        }
        return FX_OK;

    case WAIT_READY_PROBE_CLOSE:
        if (reply->result == FX_OK || reply->result == FX_STALE)
            ready_probe_binding = 0u;
        mark_app_ready_from_probe();
        return FX_OK;

    case WAIT_CARD_OPEN: {
        int was_save = config_save_pending != 0u;
        int was_load = config_load_pending != 0u && !config_load_done;
        if (reply->result == FX_OK && reply->value[0]) {
            card_binding = reply->value[0];
            return FX_OK;
        }
        config_load_pending = 0u;
        config_load_done = 1u;
        config_save_pending = 0u;
        set_text(was_save && !was_load
                     ? "已应用，配置未保存" : "卡配置服务不可用");
        return FX_OK;
    }

    case WAIT_CFG_LOAD_OPEN:
        if (reply->result == FX_OK && reply->value[0]) {
            file_handle = reply->value[0];
            return (FxResult)submit_cfg_load_read(api);
        }
        file_handle = 0u;
        config_load_pending = 0u;
        config_load_done = 1u;
        if (reply->result != FX_EMPTY) set_text("配置不可用");
        return FX_OK;

    case WAIT_CFG_LOAD_READ: {
        uint32_t remaining = R3D_NE_CONFIG_BYTES - config_read_used;
        if (reply->result == FX_OK &&
            reply->bytes <= remaining) {
            uint32_t i;
            for (i = 0u; i < reply->bytes; ++i)
                config_read[config_read_used + i] = reply->data[i];
            config_read_used += reply->bytes;
            if (config_read_used < R3D_NE_CONFIG_BYTES &&
                reply->bytes != 0u) {
                return (FxResult)submit_cfg_load_read(api);
            }
            if (config_read_used != R3D_NE_CONFIG_BYTES)
                config_read_ok = 0u;
        } else {
            config_read_ok = 0u;
        }
        return (FxResult)submit_cfg_load_close(api);
    }

    case WAIT_CFG_LOAD_CLOSE: {
        int close_ok = reply->result == FX_OK;
        if (close_ok || reply->result == FX_STALE) {
            file_handle = 0u;
        } else {
            card_blocked = 1u;
        }
        config_load_pending = 0u;
        config_load_done = 1u;
        if (close_ok && config_read_ok) {
            uint32_t value0 = 0u;
            uint32_t value1 = 0u;
            if (r3d_ne_config_decode(config_read, &value0, &value1)) {
                if (!action_pending) {
                    switch (r3d_ne_restore_action(
                                1, value0, current_enabled, status_mode)) {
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
                }
            } else {
                set_text("配置无效");
            }
        } else if (!close_ok && reply->result != FX_STALE) {
            set_text("配置关闭失败");
        }
        return FX_OK;
    }

    case WAIT_CFG_SAVE_OPEN:
        if (reply->result == FX_OK && reply->value[0]) {
            uint8_t packet[sizeof(FxFileRequest) + R3D_NE_CONFIG_BYTES];
            FxFileRequest request = file_request(
                reply->value[0], R3D_NE_CONFIG_BYTES, 0u, 0);
            const uint8_t *request_bytes = (const uint8_t *)&request;
            uint32_t i;
            file_handle = reply->value[0];
            for (i = 0u; i < (uint32_t)sizeof(request); ++i)
                packet[i] = request_bytes[i];
            for (i = 0u; i < R3D_NE_CONFIG_BYTES; ++i)
                packet[sizeof(request) + i] = config_record[i];
            return (FxResult)submit_result(
                fx_sdk_platform(&client, api, FX_BIND_CALL, card_binding,
                                FX_FILE_WRITE, 0u, packet,
                                (uint32_t)sizeof(packet)),
                WAIT_CFG_SAVE_WRITE);
        }
        config_save_pending = 0u;
        set_text("已应用，配置未保存");
        return FX_OK;

    case WAIT_CFG_SAVE_WRITE:
        config_write_ok = reply->result == FX_OK &&
            reply->value[0] == R3D_NE_CONFIG_BYTES;
        return (FxResult)submit_cfg_save_close(api);

    case WAIT_CFG_SAVE_CLOSE: {
        int close_ok = reply->result == FX_OK;
        if (close_ok || reply->result == FX_STALE) {
            file_handle = 0u;
        } else {
            card_blocked = 1u;
        }
        config_save_pending = 0u;
        set_text(close_ok && config_write_ok
                     ? "已应用并保存" : "已应用，保存失败");
        return FX_OK;
    }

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
    if (kind == WAIT_STOP_CLOSE) {
        switch (stop_close_kind) {
        case STOP_CLOSE_FILE:
            file_handle = 0u;
            break;
        case STOP_CLOSE_READY_PROBE:
            ready_probe_binding = 0u;
            break;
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
    if (reply->result != FX_OK) {
        if ((kind == WAIT_CFG_LOAD_CLOSE ||
             kind == WAIT_CFG_SAVE_CLOSE) &&
            reply->result == FX_STALE) {
            file_handle = 0u;
        }
        return;
    }
    switch (kind) {
    case WAIT_R3D_OPEN:
        if (reply->value[0]) r3d_binding = reply->value[0];
        break;
    case WAIT_READY_PROBE_OPEN:
        if (reply->value[0]) ready_probe_binding = reply->value[0];
        break;
    case WAIT_CARD_OPEN:
        if (reply->value[0]) card_binding = reply->value[0];
        break;
    case WAIT_CFG_LOAD_OPEN:
    case WAIT_CFG_SAVE_OPEN:
        if (reply->value[0]) file_handle = reply->value[0];
        break;
    case WAIT_CFG_LOAD_CLOSE:
    case WAIT_CFG_SAVE_CLOSE:
        file_handle = 0u;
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
    if (file_handle) {
        if (!card_binding) {
            file_handle = 0u;
        } else {
            return (FxResult)submit_stop_file_close(api);
        }
    }
    if (ready_probe_binding) {
        return (FxResult)submit_stop_binding_close(
            api, ready_probe_binding, STOP_CLOSE_READY_PROBE);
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
        if (ui_event_seen) {
            mark_app_ready_from_ui();
        } else if (ready_probe_state == READY_PROBE_UNAVAILABLE) {
            return (FxResult)submit_ui_poll(api);
        } else if (api->time_ms >= ready_probe_retry_at) {
            return (FxResult)submit_ready_probe(api);
        } else {
            return (FxResult)submit_ui_poll(api);
        }
    }
    if (card_blocked && config_save_pending) {
        config_save_pending = 0u;
        set_text("已应用，配置未保存");
    }
    if (config_load_pending && !config_load_done) {
        if (!card_binding) return (FxResult)submit_card_open(api);
        if (file_handle) return (FxResult)submit_cfg_load_close(api);
        return (FxResult)submit_cfg_load_open(api);
    }
    if (config_save_pending) {
        if (!card_binding) return (FxResult)submit_card_open(api);
        if (file_handle) return (FxResult)submit_cfg_save_close(api);
        return (FxResult)submit_cfg_save_open(api);
    }
    if (action_pending) return (FxResult)submit_action(api);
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
        if (kind == WAIT_STOP_CLEAR || kind == WAIT_STOP_CLOSE ||
            kind == WAIT_STOP_EVENT) {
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
