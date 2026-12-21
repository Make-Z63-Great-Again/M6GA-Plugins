/* Runtime adapter for the pure N-RAW tier policy. */
#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "nraw_tier_policy.h"

enum {
    CTRL_NONE = 0,
    CTRL_MODERN,
    CTRL_TIER,
    CTRL_CODEC,
};
enum {
    RESTORE_DISABLE = 0,
    RESTORE_STOP = 1,
};
enum {
    STEP_BOOT = 0,
    STEP_OPEN_CTRL_WAIT,
    STEP_WINDOW_OPEN_WAIT,
    STEP_CODEC_STATUS_WAIT,
    STEP_WINDOW_STATUS_WAIT,
    STEP_UI_QUERY_WAIT,
    STEP_UI_PAGE_WAIT,
    STEP_UI_OPTION_WAIT,
    STEP_UI_ACTION_WAIT,
    STEP_UI_STATUS_WAIT,
    STEP_POLL,
    STEP_SET_WAIT,
    STEP_RESTORE_WAIT,
    STEP_CARD_OPEN_WAIT,
    STEP_FILE_OPEN_WAIT,
    STEP_FILE_READ_WAIT,
    STEP_FILE_CLOSE_WAIT,
    STEP_IDLE,
    STEP_STOPPED,
};
enum {
    UI_PAGE_ID = 1u,
    UI_ACTION_ID = 3u,
    UI_STATUS_ID = 4u,
};

static FxSdkClient client;
static int step = STEP_BOOT;
static int ctrl_kind = CTRL_NONE;
static int restore_reason = RESTORE_DISABLE;
static uint32_t ctrl_candidate;
static uint32_t busy_retries;
static uint32_t observed_tier = NRAW_TIER_NONE;
static uint32_t pending_tier;
static uint32_t saved_tier = NRAW_TIER_NONE;
static uint32_t writable;
static uint32_t ui_caps;
static uint32_t option_revision;
static uint32_t action_revision;
static uint64_t ctrl_binding;
static uint64_t window_binding;
static uint64_t card_binding;
static uint64_t file_handle;
static uint64_t last_event_serial;
static uint64_t next_open_ms;
static uint64_t next_ui_ms;
static uint64_t next_restore_ms;
static int applied;
static int config_loaded;
static int stop_requested;
static char status_message[FX_UI_TEXT];

static void copy_text(char *dst, uint32_t capacity, const char *src)
{
    uint32_t i = 0u;
    if (!dst || !capacity)
        return;
    if (src) {
        while (i + 1u < capacity && src[i]) {
            dst[i] = src[i];
            ++i;
        }
    }
    while (i < capacity)
        dst[i++] = 0;
}

static void append_text(char *dst, uint32_t capacity, const char *src)
{
    uint32_t at = 0u;
    if (!dst || !capacity)
        return;
    while (at < capacity && dst[at])
        ++at;
    if (at >= capacity)
        return;
    copy_text(dst + at, capacity - at, src);
}

static void set_status(const char *text)
{
    copy_text(status_message, (uint32_t)sizeof(status_message), text);
}

static uint32_t read_le32(const uint8_t *data)
{
    return (uint32_t)data[0] | (uint32_t)data[1] << 8 |
           (uint32_t)data[2] << 16 | (uint32_t)data[3] << 24;
}

static void copy_bytes(void *dst, const void *src, uint32_t bytes)
{
    uint8_t *out = dst;
    const uint8_t *in = src;
    for (uint32_t i = 0u; i < bytes; ++i)
        out[i] = in[i];
}

static int submit_open(const FxServiceModule *api)
{
    static const char *const names[] = {
        "z63.nraw",
        NRAW_TIER_BINDING,
        "camera.video.codec_nraw",
    };
    if (ctrl_candidate > 2u)
        return -1;
    step = STEP_OPEN_CTRL_WAIT;
    return fx_sdk_open(&client, api, names[ctrl_candidate], 1u) == FX_OK ? 0 : -1;
}

static int submit_window_open(const FxServiceModule *api)
{
    step = STEP_WINDOW_OPEN_WAIT;
    return fx_sdk_open(&client, api, "camera.sensor.window", 1u) == FX_OK ? 0 : -1;
}

static int submit_codec_status(const FxServiceModule *api)
{
    step = STEP_CODEC_STATUS_WAIT;
    return fx_sdk_platform(&client, api, FX_BIND_CALL, ctrl_binding,
                           (uint64_t)NRAW_TIER_OP_STATUS, 0u, 0, 0u) == FX_OK ? 0 : -1;
}

static int submit_window_status(const FxServiceModule *api)
{
    step = STEP_WINDOW_STATUS_WAIT;
    return fx_sdk_platform(&client, api, FX_BIND_CALL, window_binding,
                           (uint64_t)NRAW_TIER_OP_STATUS, 0u, 0, 0u) == FX_OK ? 0 : -1;
}

static int submit_ui_query(const FxServiceModule *api)
{
    step = STEP_UI_QUERY_WAIT;
    return fx_sdk_ui_query(&client, api, 0u) == FX_OK ? 0 : -1;
}

static void base_control(FxUiControl *control, uint32_t id, uint32_t parent,
                         uint32_t kind, uint32_t flags, const char *label,
                         const char *text)
{
    *control = (FxUiControl){0};
    control->abi = FX_PLATFORM_ABI;
    control->bytes = (uint32_t)sizeof(*control);
    control->id = id;
    control->parent = parent;
    control->kind = kind;
    control->flags = flags;
    copy_text(control->label, (uint32_t)sizeof(control->label), label);
    copy_text(control->text, (uint32_t)sizeof(control->text), text);
}

static int submit_ui_page(const FxServiceModule *api)
{
    FxUiControl control;
    uint32_t flags = (uint32_t)FX_UI_VISIBLE | (uint32_t)FX_UI_ENABLED;
    if (ui_caps & (uint32_t)FX_UI_CAP_ROOT)
        flags |= (uint32_t)FX_UI_ROOT;
    base_control(&control, UI_PAGE_ID, 0u, (uint32_t)FX_UI_PAGE, flags,
                 NRAW_TIER_MENU_TITLE, "N-RAW tier");
    step = STEP_UI_PAGE_WAIT;
    return fx_sdk_ui(&client, api, &control) == FX_OK ? 0 : -1;
}

static int submit_ui_option(const FxServiceModule *api)
{
    FxUiControl control;
    base_control(&control, NRAW_TIER_UI_OPTION_ID, UI_PAGE_ID,
                 (uint32_t)FX_UI_CHOICE,
                 (uint32_t)FX_UI_VISIBLE | (uint32_t)FX_UI_ENABLED,
                 "Tier", "");
    control.value = nraw_tier_ui_option(observed_tier);
    control.option_count = NRAW_TIER_TIER_COUNT;
    for (uint32_t i = 0u; i < NRAW_TIER_TIER_COUNT; ++i) {
        const char *label = nraw_tier_label(i);
        copy_text(control.options[i], (uint32_t)sizeof(control.options[i]),
                  label ? label : "");
    }
    step = STEP_UI_OPTION_WAIT;
    return fx_sdk_ui(&client, api, &control) == FX_OK ? 0 : -1;
}

static int submit_ui_action(const FxServiceModule *api)
{
    FxUiControl control;
    base_control(&control, UI_ACTION_ID, UI_PAGE_ID, (uint32_t)FX_UI_ACTION,
                 (uint32_t)FX_UI_VISIBLE | (uint32_t)FX_UI_ENABLED,
                 "Restore saved tier", "");
    step = STEP_UI_ACTION_WAIT;
    return fx_sdk_ui(&client, api, &control) == FX_OK ? 0 : -1;
}

static int submit_ui_status(const FxServiceModule *api)
{
    FxUiControl control;
    if (!status_message[0]) {
        if (observed_tier < NRAW_TIER_TIER_COUNT) {
            copy_text(status_message, (uint32_t)sizeof(status_message), "Tier: ");
            append_text(status_message, (uint32_t)sizeof(status_message),
                        nraw_tier_label(observed_tier));
        } else {
            set_status("Stock passthrough");
        }
    }
    base_control(&control, UI_STATUS_ID, UI_PAGE_ID, (uint32_t)FX_UI_DIALOG,
                 (uint32_t)FX_UI_VISIBLE, "Status", status_message);
    step = STEP_UI_STATUS_WAIT;
    return fx_sdk_ui(&client, api, &control) == FX_OK ? 0 : -1;
}

static int submit_events(const FxServiceModule *api)
{
    step = STEP_POLL;
    return fx_sdk_events(&client, api) == FX_OK ? 0 : -1;
}

static int submit_set(const FxServiceModule *api, uint32_t tier)
{
    pending_tier = tier;
    step = STEP_SET_WAIT;
    if (ctrl_kind == CTRL_MODERN)
        return fx_sdk_z63_nraw_tier(&client, api, ctrl_binding, tier) == FX_OK ? 0 : -1;
    return fx_sdk_platform(&client, api, FX_BIND_CALL, ctrl_binding,
                           (uint64_t)NRAW_TIER_OP_SET, (uint64_t)tier,
                           0, 0u) == FX_OK ? 0 : -1;
}

static int submit_restore(const FxServiceModule *api)
{
    step = STEP_RESTORE_WAIT;
    if (ctrl_kind == CTRL_MODERN)
        return fx_sdk_z63_nraw_restore(&client, api, ctrl_binding) == FX_OK ? 0 : -1;
    return fx_sdk_platform(&client, api, FX_BIND_CALL, ctrl_binding,
                           (uint64_t)NRAW_TIER_OP_CLEAR, 0u, 0, 0u) == FX_OK ? 0 : -1;
}

static int submit_card_open(const FxServiceModule *api)
{
    step = STEP_CARD_OPEN_WAIT;
    return fx_sdk_open(&client, api, "card.files", 1u) == FX_OK ? 0 : -1;
}

static int submit_file_open(const FxServiceModule *api)
{
    FxFileRequest request = {0};
    request.mode = FX_FILE_READ_ONLY;
    copy_text(request.name, (uint32_t)sizeof(request.name), NRAW_TIER_CONFIG_PATH);
    step = STEP_FILE_OPEN_WAIT;
    return fx_sdk_platform(&client, api, FX_BIND_CALL, card_binding,
                           (uint64_t)FX_FILE_OPEN, 0u, &request,
                           (uint32_t)sizeof(request)) == FX_OK ? 0 : -1;
}

static int submit_file_read(const FxServiceModule *api)
{
    FxFileRequest request = {0};
    request.handle = file_handle;
    request.bytes = NRAW_TIER_CONFIG_BYTES;
    step = STEP_FILE_READ_WAIT;
    return fx_sdk_platform(&client, api, FX_BIND_CALL, card_binding,
                           (uint64_t)FX_FILE_READ, 0u, &request,
                           (uint32_t)sizeof(request)) == FX_OK ? 0 : -1;
}

static int submit_file_close(const FxServiceModule *api)
{
    FxFileRequest request = {0};
    request.handle = file_handle;
    step = STEP_FILE_CLOSE_WAIT;
    return fx_sdk_platform(&client, api, FX_BIND_CALL, card_binding,
                           (uint64_t)FX_FILE_CLOSE, 0u, &request,
                           (uint32_t)sizeof(request)) == FX_OK ? 0 : -1;
}

static int resubmit_phase(const FxServiceModule *api)
{
    switch (step) {
    case STEP_OPEN_CTRL_WAIT: return submit_open(api);
    case STEP_WINDOW_OPEN_WAIT: return submit_window_open(api);
    case STEP_CODEC_STATUS_WAIT: return submit_codec_status(api);
    case STEP_WINDOW_STATUS_WAIT: return submit_window_status(api);
    case STEP_UI_QUERY_WAIT: return submit_ui_query(api);
    case STEP_UI_PAGE_WAIT: return submit_ui_page(api);
    case STEP_UI_OPTION_WAIT: return submit_ui_option(api);
    case STEP_UI_ACTION_WAIT: return submit_ui_action(api);
    case STEP_UI_STATUS_WAIT: return submit_ui_status(api);
    case STEP_POLL: return submit_events(api);
    case STEP_SET_WAIT: return submit_set(api, pending_tier);
    case STEP_RESTORE_WAIT: return submit_restore(api);
    case STEP_CARD_OPEN_WAIT: return submit_card_open(api);
    case STEP_FILE_OPEN_WAIT: return submit_file_open(api);
    case STEP_FILE_READ_WAIT: return submit_file_read(api);
    case STEP_FILE_CLOSE_WAIT: return submit_file_close(api);
    default: return -1;
    }
}

static int retry_busy(const FxServiceModule *api)
{
    if (!nraw_tier_retry_busy(&busy_retries))
        return 0;
    return resubmit_phase(api) == 0;
}

static int idle_retry(const FxServiceModule *api, uint64_t delay_ms)
{
    step = STEP_IDLE;
    next_ui_ms = api->time_ms + delay_ms;
    if (!ctrl_binding)
        next_open_ms = api->time_ms + delay_ms;
    return 0;
}

static int submit_result(const FxServiceModule *api, int submitted)
{
    return submitted == 0 ? 0 : idle_retry(api, 1000u);
}

static int begin_ui(const FxServiceModule *api)
{
    busy_retries = 0u;
    return submit_result(api, submit_ui_query(api));
}

static int begin_set(const FxServiceModule *api, uint32_t tier)
{
    if (!nraw_tier_set_tier_valid(tier)) {
        set_status("Invalid tier");
        return begin_ui(api);
    }
    busy_retries = 0u;
    return submit_result(api, submit_set(api, tier));
}

static int begin_restore(const FxServiceModule *api, int reason)
{
    restore_reason = reason;
    busy_retries = 0u;
    int submitted = submit_restore(api);
    if (submitted == 0)
        return 0;
    step = reason == RESTORE_STOP ? STEP_STOPPED : STEP_IDLE;
    if (reason != RESTORE_STOP)
        next_restore_ms = api->time_ms + 1000u;
    return 0;
}

static int decode_config(const uint8_t *record, uint32_t *tier)
{
    uint32_t magic = read_le32(record);
    uint32_t version = read_le32(record + 4u);
    uint32_t value0 = read_le32(record + 8u);
    uint32_t value1 = read_le32(record + 12u);
    uint32_t checksum = read_le32(record + 16u);
    if (magic != NRAW_TIER_CONFIG_MAGIC || version != 1u ||
        checksum != (magic ^ 1u ^ value0 ^ value1 ^ UINT32_C(0xa5c35a3c)) ||
        !nraw_tier_set_tier_valid(value0))
        return 0;
    *tier = value0;
    return 1;
}

/* Menu input is available only after APP_READY, so card I/O stays lazy. */
static int start_config_restore(const FxServiceModule *api)
{
    set_status("Reading saved tier");
    config_loaded = 0;
    saved_tier = NRAW_TIER_NONE;
    file_handle = 0u;
    busy_retries = 0u;
    return submit_result(api, card_binding ? submit_file_open(api) : submit_card_open(api));
}

static void parse_legacy_status(const FxServiceReply *reply, int *need_restore)
{
    uint32_t phase = read_le32(reply->data + 0u);
    uint32_t tier = read_le32(reply->data + 4u);
    uint32_t bound = read_le32(reply->data + 16u);
    *need_restore = 0;
    if (phase == NRAW_TIER_PHASE_ACTIVE && bound) {
        writable = 1u;
        if (tier < NRAW_TIER_TIER_COUNT) {
            observed_tier = tier;
            applied = 1;
        } else {
            observed_tier = NRAW_TIER_NONE;
            applied = 0;
        }
    } else {
        observed_tier = NRAW_TIER_NONE;
        writable = 0u;
        applied = 0;
        *need_restore = 1;
    }
}

static int handle_open_ctrl_reply(const FxServiceModule *api,
                                  const FxServiceReply *reply)
{
    if (reply->result == (uint32_t)FX_BUSY && retry_busy(api))
        return 0;
    if (reply->result == (uint32_t)FX_OK && reply->value[0]) {
        ctrl_binding = reply->value[0];
        ctrl_kind = ctrl_candidate == 0u ? CTRL_MODERN :
                    ctrl_candidate == 1u ? CTRL_TIER : CTRL_CODEC;
        busy_retries = 0u;
        if (ctrl_kind == CTRL_MODERN) {
            observed_tier = NRAW_TIER_NONE;
            writable = 1u;
            applied = 0;
            return submit_result(api, submit_window_open(api));
        }
        return submit_result(api, submit_codec_status(api));
    }
    if (ctrl_candidate < 2u) {
        ++ctrl_candidate;
        busy_retries = 0u;
        return submit_result(api, submit_open(api));
    }
    ctrl_binding = 0u;
    ctrl_kind = CTRL_NONE;
    observed_tier = NRAW_TIER_NONE;
    writable = 0u;
    applied = 0;
    return idle_retry(api, 1000u);
}

static int handle_codec_status_reply(const FxServiceModule *api,
                                     const FxServiceReply *reply)
{
    int need_restore = 0;
    if (reply->result == (uint32_t)FX_BUSY && retry_busy(api))
        return 0;
    if (reply->result == (uint32_t)FX_OK &&
        reply->bytes >= NRAW_TIER_CODEC_STATUS_BYTES) {
        nraw_tier_codec_status_t status;
        if (nraw_tier_parse_codec_status(reply->data, reply->bytes, &status) &&
            status.readable && status.observed_tier < NRAW_TIER_TIER_COUNT) {
            observed_tier = status.observed_tier;
            writable = status.writable ? 1u : 0u;
            applied = 1;
        } else {
            observed_tier = NRAW_TIER_NONE;
            writable = 0u;
            applied = 0;
        }
    } else if (reply->result == (uint32_t)FX_OK && reply->bytes >= 48u) {
        parse_legacy_status(reply, &need_restore);
    } else if (reply->result == (uint32_t)FX_CAPABILITY ||
               reply->result == (uint32_t)FX_STALE) {
        need_restore = 1;
    } else if (reply->result == (uint32_t)FX_OK) {
        observed_tier = NRAW_TIER_NONE;
        writable = 0u;
        applied = 0;
    }
    if (need_restore) {
        set_status("Disabled - restoring stock");
        return begin_restore(api, RESTORE_DISABLE);
    }
    busy_retries = 0u;
    return submit_result(api, submit_window_open(api));
}

static int handle_window_open_reply(const FxServiceModule *api,
                                    const FxServiceReply *reply)
{
    if (reply->result == (uint32_t)FX_BUSY && retry_busy(api))
        return 0;
    if (reply->result == (uint32_t)FX_OK && reply->value[0]) {
        window_binding = reply->value[0];
        busy_retries = 0u;
        return submit_result(api, submit_window_status(api));
    }
    window_binding = 0u;
    return begin_ui(api);
}

static int handle_ui_query_reply(const FxServiceModule *api,
                                 const FxServiceReply *reply)
{
    if (reply->result == (uint32_t)FX_BUSY && retry_busy(api))
        return 0;
    if (reply->result == (uint32_t)FX_OK &&
        reply->bytes >= (uint32_t)sizeof(FxUiInfo)) {
        ui_caps = read_le32(reply->data + 8u);
        busy_retries = 0u;
        return submit_result(api, submit_ui_page(api));
    }
    return idle_retry(api, 1000u);
}

static int handle_poll_reply(const FxServiceModule *api,
                             const FxServiceReply *reply)
{
    if (reply->result == (uint32_t)FX_BUSY) {
        if (retry_busy(api))
            return 0;
        return idle_retry(api, 1000u);
    }
    if (reply->result != (uint32_t)FX_OK ||
        reply->bytes < (uint32_t)sizeof(FxUiEvent)) {
        busy_retries = 0u;
        return submit_result(api, submit_events(api));
    }

    FxUiEvent event;
    copy_bytes(&event, reply->data, (uint32_t)sizeof(event));
    if (event.serial && event.serial <= last_event_serial) {
        busy_retries = 0u;
        return submit_result(api, submit_events(api));
    }
    if (event.serial)
        last_event_serial = event.serial;
    uint32_t revision = fx_sdk_event_revision(&event);
    if ((ui_caps & (uint32_t)FX_UI_CAP_EVENT_REVISION) && revision) {
        if ((event.control == NRAW_TIER_UI_OPTION_ID && option_revision &&
             revision != option_revision) ||
            (event.control == UI_ACTION_ID && action_revision &&
             revision != action_revision)) {
            busy_retries = 0u;
            return submit_result(api, submit_events(api));
        }
    }

    uint32_t selected = 0u;
    nraw_tier_ui_action_t action =
        nraw_tier_ui_event(event.control, event.event, event.value,
                           observed_tier, writable ? 1 : 0, &selected);
    if (event.control == UI_ACTION_ID &&
        event.event == (uint32_t)NRAW_TIER_UI_INPUT_ACTIVATE &&
        action == NRAW_TIER_UI_REFRESH)
        return start_config_restore(api);
    if (action == NRAW_TIER_UI_SELECT) {
        set_status("Applying tier");
        return begin_set(api, selected);
    }
    if (action == NRAW_TIER_UI_READONLY)
        set_status("Recording: read only");
    return begin_ui(api);
}

static int handle_set_reply(const FxServiceModule *api,
                            const FxServiceReply *reply)
{
    if (reply->result == (uint32_t)FX_BUSY) {
        if (retry_busy(api))
            return 0;
        set_status("Busy - not applied");
        return begin_ui(api);
    }
    if (reply->result == (uint32_t)FX_OK) {
        observed_tier = pending_tier;
        writable = 1u;
        applied = 1;
        set_status("Tier applied");
        return begin_ui(api);
    }
    if (reply->result == (uint32_t)FX_CAPABILITY ||
        reply->result == (uint32_t)FX_STALE) {
        set_status("Disabled - restoring stock");
        return begin_restore(api, RESTORE_DISABLE);
    }
    set_status("Tier set failed");
    return begin_ui(api);
}

static int handle_restore_reply(const FxServiceModule *api,
                                const FxServiceReply *reply)
{
    if (reply->result == (uint32_t)FX_BUSY) {
        if (retry_busy(api))
            return 0;
        if (restore_reason == RESTORE_STOP) {
            step = STEP_STOPPED;
            return 0;
        }
        next_restore_ms = api->time_ms + 1000u;
        return idle_retry(api, 1000u);
    }
    if (reply->result == (uint32_t)FX_OK ||
        reply->result == (uint32_t)FX_CAPABILITY ||
        reply->result == (uint32_t)FX_STALE) {
        observed_tier = NRAW_TIER_NONE;
        applied = 0;
    } else if (restore_reason == RESTORE_DISABLE) {
        set_status("Restore failed - retrying");
        next_restore_ms = api->time_ms + 1000u;
        return idle_retry(api, 1000u);
    }
    if (restore_reason == RESTORE_STOP) {
        step = STEP_STOPPED;
        return 0;
    }
    ctrl_binding = 0u;
    ctrl_kind = CTRL_NONE;
    observed_tier = NRAW_TIER_NONE;
    writable = 0u;
    applied = 0;
    next_open_ms = api->time_ms + 1000u;
    step = STEP_IDLE;
    return 0;
}

static int handle_card_open_reply(const FxServiceModule *api,
                                  const FxServiceReply *reply)
{
    if (reply->result == (uint32_t)FX_BUSY && retry_busy(api))
        return 0;
    if (reply->result == (uint32_t)FX_OK && reply->value[0]) {
        card_binding = reply->value[0];
        busy_retries = 0u;
        return submit_result(api, submit_file_open(api));
    }
    card_binding = 0u;
    set_status("Card unavailable");
    return begin_ui(api);
}

static int handle_file_open_reply(const FxServiceModule *api,
                                  const FxServiceReply *reply)
{
    if (reply->result == (uint32_t)FX_BUSY && retry_busy(api))
        return 0;
    if ((reply->result == (uint32_t)FX_STALE ||
         reply->result == (uint32_t)FX_CAPABILITY) && card_binding) {
        card_binding = 0u;
        busy_retries = 0u;
        return submit_result(api, submit_card_open(api));
    }
    if (reply->result == (uint32_t)FX_OK && reply->value[0]) {
        file_handle = reply->value[0];
        busy_retries = 0u;
        return submit_result(api, submit_file_read(api));
    }
    set_status("No saved tier");
    return begin_ui(api);
}

static int handle_file_read_reply(const FxServiceModule *api,
                                  const FxServiceReply *reply)
{
    if (reply->result == (uint32_t)FX_BUSY && retry_busy(api))
        return 0;
    config_loaded = 0;
    if (reply->result == (uint32_t)FX_OK &&
        reply->bytes == NRAW_TIER_CONFIG_BYTES) {
        uint8_t record[NRAW_TIER_CONFIG_BYTES];
        copy_bytes(record, reply->data, NRAW_TIER_CONFIG_BYTES);
        if (decode_config(record, &saved_tier))
            config_loaded = 1;
    }
    busy_retries = 0u;
    return submit_result(api, submit_file_close(api));
}

static int handle_file_close_reply(const FxServiceModule *api,
                                   const FxServiceReply *reply)
{
    if (reply->result == (uint32_t)FX_BUSY && retry_busy(api))
        return 0;
    int close_ok = reply->result == (uint32_t)FX_OK;
    file_handle = 0u;
    if (close_ok && config_loaded &&
        nraw_tier_config_restore(1, saved_tier, observed_tier,
                                 writable ? 1 : 0) &&
        nraw_tier_set_tier_valid(saved_tier)) {
        set_status("Restoring saved tier");
        return begin_set(api, saved_tier);
    }
    set_status(config_loaded ? "Saved tier unchanged" : "No valid saved tier");
    return begin_ui(api);
}

static int handle_reply(const FxServiceModule *api, const FxServiceReply *reply)
{
    switch (step) {
    case STEP_OPEN_CTRL_WAIT: return handle_open_ctrl_reply(api, reply);
    case STEP_WINDOW_OPEN_WAIT: return handle_window_open_reply(api, reply);
    case STEP_CODEC_STATUS_WAIT: return handle_codec_status_reply(api, reply);
    case STEP_WINDOW_STATUS_WAIT: {
        if (reply->result == (uint32_t)FX_BUSY && retry_busy(api))
            return 0;
        if (reply->result == (uint32_t)FX_OK &&
            reply->bytes >= NRAW_TIER_WINDOW_STATUS_BYTES) {
            nraw_tier_window_status_t window;
            (void)nraw_tier_parse_window_status(reply->data, reply->bytes,
                                                &window);
        }
        return begin_ui(api);
    }
    case STEP_UI_QUERY_WAIT: return handle_ui_query_reply(api, reply);
    case STEP_UI_PAGE_WAIT:
        if (reply->result == (uint32_t)FX_BUSY && retry_busy(api))
            return 0;
        if (reply->result != (uint32_t)FX_OK)
            return idle_retry(api, 1000u);
        busy_retries = 0u;
        return submit_result(api, submit_ui_option(api));
    case STEP_UI_OPTION_WAIT:
        if (reply->result == (uint32_t)FX_BUSY && retry_busy(api))
            return 0;
        if (reply->result != (uint32_t)FX_OK)
            return idle_retry(api, 1000u);
        option_revision = (uint32_t)reply->value[0];
        busy_retries = 0u;
        return submit_result(api, submit_ui_action(api));
    case STEP_UI_ACTION_WAIT:
        if (reply->result == (uint32_t)FX_BUSY && retry_busy(api))
            return 0;
        if (reply->result != (uint32_t)FX_OK)
            return idle_retry(api, 1000u);
        action_revision = (uint32_t)reply->value[0];
        busy_retries = 0u;
        return submit_result(api, submit_ui_status(api));
    case STEP_UI_STATUS_WAIT:
        if (reply->result == (uint32_t)FX_BUSY && retry_busy(api))
            return 0;
        if (reply->result != (uint32_t)FX_OK)
            return idle_retry(api, 1000u);
        busy_retries = 0u;
        return submit_result(api, submit_events(api));
    case STEP_POLL: return handle_poll_reply(api, reply);
    case STEP_SET_WAIT: return handle_set_reply(api, reply);
    case STEP_RESTORE_WAIT: return handle_restore_reply(api, reply);
    case STEP_CARD_OPEN_WAIT: return handle_card_open_reply(api, reply);
    case STEP_FILE_OPEN_WAIT: return handle_file_open_reply(api, reply);
    case STEP_FILE_READ_WAIT: return handle_file_read_reply(api, reply);
    case STEP_FILE_CLOSE_WAIT: return handle_file_close_reply(api, reply);
    default: return idle_retry(api, 1000u);
    }
}

static int begin_stop(const FxServiceModule *api)
{
    if (ctrl_binding &&
        (applied || observed_tier < NRAW_TIER_TIER_COUNT)) {
        busy_retries = 0u;
        restore_reason = RESTORE_STOP;
        if (submit_restore(api) == 0)
            return 0;
    }
    step = STEP_STOPPED;
    return 0;
}

static int handle_stop_reply(const FxServiceModule *api,
                             const FxServiceReply *reply)
{
    if (step == STEP_SET_WAIT && reply->result == (uint32_t)FX_OK) {
        observed_tier = pending_tier;
        applied = 1;
    } else if (step == STEP_OPEN_CTRL_WAIT &&
               reply->result == (uint32_t)FX_OK && reply->value[0]) {
        ctrl_binding = reply->value[0];
        ctrl_kind = ctrl_candidate == 0u ? CTRL_MODERN :
                    ctrl_candidate == 1u ? CTRL_TIER : CTRL_CODEC;
    } else if (step == STEP_RESTORE_WAIT) {
        if (reply->result == (uint32_t)FX_BUSY && retry_busy(api))
            return 0;
        observed_tier = NRAW_TIER_NONE;
        applied = 0;
        step = STEP_STOPPED;
        return 0;
    }
    return begin_stop(api);
}

static int drive(const FxServiceModule *api)
{
    switch (step) {
    case STEP_BOOT:
        if (api->time_ms < next_open_ms)
            return 0;
        ctrl_candidate = 0u;
        ctrl_binding = 0u;
        ctrl_kind = CTRL_NONE;
        busy_retries = 0u;
        return submit_result(api, submit_open(api));
    case STEP_IDLE:
        if (applied && ctrl_binding && api->time_ms >= next_restore_ms) {
            busy_retries = 0u;
            return begin_restore(api, RESTORE_DISABLE);
        }
        if (!ctrl_binding && api->time_ms >= next_open_ms) {
            ctrl_candidate = 0u;
            busy_retries = 0u;
            return submit_result(api, submit_open(api));
        }
        if (ctrl_binding && api->time_ms >= next_ui_ms)
            return begin_ui(api);
        return 0;
    case STEP_POLL:
        return submit_result(api, submit_events(api));
    case STEP_STOPPED:
        return 0;
    default:
        return idle_retry(api, 1000u);
    }
}

int fenestra_module_entry(const FxModuleServices *base)
{
    if (!base || base->abi != FX_ABI ||
        base->bytes < (uint32_t)sizeof(FxServiceModule))
        return (int)FX_ARGUMENT;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange)
        return (int)FX_ARGUMENT;
    const uint32_t required = (uint32_t)FX_SDK_QUERY | (uint32_t)FX_SDK_FILES |
                              (uint32_t)FX_SDK_MENU | (uint32_t)FX_SDK_BINDING;
    if ((api->capabilities & required) != required)
        return (int)FX_CAPABILITY;

    if (api->event == (uint32_t)FX_EVENT_STOP)
        stop_requested = 1;
    if (step == STEP_STOPPED)
        return 0;

    if (client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&client, api, &reply);
        if (taken == FX_BUSY)
            return 0;
        if (taken != FX_OK)
            return (int)taken;
        return stop_requested ? handle_stop_reply(api, &reply) :
                                handle_reply(api, &reply);
    }
    if (stop_requested)
        return begin_stop(api);
    return drive(api);
}
