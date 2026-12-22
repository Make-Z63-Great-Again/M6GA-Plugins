#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "fenestra_file_sdk.h"
#include "sound_layout.h"
#include "wav_shutter_policy.h"

#include <stdint.h>

#define WAV_POLL_MS 250u
#define WAV_RETRY_MS 1000u
#define WAV_RADIO_COUNT 5u

enum {
    OP_NONE = 0u,
    OP_OPEN_FILES, OP_OPEN_MENU, OP_M2_REG, OP_M2_UPD, OP_M2_POLL,
    OP_OPEN_SERVICE, OP_CONFIGURE,
    OP_QUERY, OP_NEXT_EVENT,
    OP_FILE_OPEN, OP_FILE_SIZE, OP_FILE_SEEK0, OP_FILE_READ,
    OP_FILE_CLOSE, OP_PUBLISH, OP_CLEAR
};

static FxSdkClient client;
static WavShutterPolicy policy;
static WavShutterLayout layout;
static uint32_t owner, generation;
static uint32_t op, setup_step;
static uint64_t service_binding, file_binding, menu_binding;
static uint64_t retry_menu_at, next_poll_at;
static uint64_t file_handle;
static uint32_t selection_preset, selection_bytes, selection_abort_after_close;
static uint32_t selection_read_done;
static uint8_t wav_file[WAV_SHUTTER_MAX_FILE_BYTES + 1u];

/* z63.menu v2 self-declared state: parent SUBPAGE on Sound menu + 5 RADIO rows. */
static uint32_t m2_radio[WAV_RADIO_COUNT];
static uint32_t m2_step;       /* 0=parent, 1..5=radio 0..4, 6=ready */
static uint32_t m2_shown_valid;
static uint32_t m2_shown_preset;
static uint32_t m2_upd_idx;
static uint32_t m2_want_preset;
static uint32_t m2_poll_idx;
static uint32_t m2_allowed;

static const char *const k_wav_ids[WAV_RADIO_COUNT] = {
    "wavshut.off", "wavshut.1", "wavshut.2", "wavshut.3", "wavshut.4",
};
static const uint16_t k_wav_title_zh[] = u"卡内 WAV 快门声";
static const uint16_t k_wav_title_en[] = u"WAV shutter";
static const uint16_t k_wav_help_zh[] = u"卡内WAV1-4做快门声";
static const uint16_t k_wav_help_en[] = u"Card WAV 1-4 shutter sound";
static const uint16_t *const k_wav_opt_zh[WAV_RADIO_COUNT] = {
    u"关闭", u"WAV 1", u"WAV 2", u"WAV 3", u"WAV 4",
};
static const uint16_t *const k_wav_opt_en[WAV_RADIO_COUNT] = {
    u"Off", u"WAV 1", u"WAV 2", u"WAV 3", u"WAV 4",
};

static uint32_t read_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void zero_bytes(void *dst, uint32_t n)
{
    uint8_t *p = (uint8_t *)dst;
    for (uint32_t i = 0u; i < n; ++i) p[i] = 0u;
}

static void copy_id(char *dst, uint32_t cap, const char *src)
{
    uint32_t i = 0u;
    while (i + 1u < cap && src && src[i]) { dst[i] = src[i]; ++i; }
    while (i < cap) dst[i++] = '\0';
}

static void copy_u16(uint16_t *dst, uint32_t cap, const uint16_t *src)
{
    uint32_t i = 0u;
    while (i + 1u < cap && src && src[i]) { dst[i] = src[i]; ++i; }
    while (i < cap) dst[i++] = 0u;
}

static void reset_runtime(void)
{
    client = (FxSdkClient){0u, 0u};
    wav_shutter_policy_init(&policy);
    wav_shutter_layout_default(&layout);
    op = setup_step = 0u;
    service_binding = file_binding = menu_binding = 0u;
    retry_menu_at = next_poll_at = 0u;
    file_handle = 0u;
    selection_preset = selection_bytes = selection_abort_after_close = 0u;
    selection_read_done = 0u;
    for (uint32_t i = 0u; i < WAV_RADIO_COUNT; ++i) m2_radio[i] = 0u;
    m2_step = m2_shown_valid = m2_shown_preset = 0u;
    m2_upd_idx = m2_want_preset = m2_poll_idx = m2_allowed = 0u;
}

static void copy_config(FxZ63WavConfig *out)
{
    out->sound_id = layout.sound_id;
    out->row_id = layout.row_id;
    out->row_text_id = layout.row_text_id;
    out->page_id = layout.page_id;
    out->title_text_id = layout.title_text_id;
    out->option_row_base = layout.option_row_ids[0];
    out->option_text_base = layout.option_text_ids[0];
}

static void schedule_menu(const FxServiceModule *api)
{
    menu_binding = 0u;
    for (uint32_t i = 0u; i < WAV_RADIO_COUNT; ++i) m2_radio[i] = 0u;
    m2_step = m2_shown_valid = 0u;
    retry_menu_at = api->time_ms > UINT64_MAX - WAV_RETRY_MS ?
                    UINT64_MAX : api->time_ms + WAV_RETRY_MS;
}

static void schedule_poll(const FxServiceModule *api)
{
    next_poll_at = api->time_ms > UINT64_MAX - WAV_POLL_MS ?
                   UINT64_MAX : api->time_ms + WAV_POLL_MS;
}

static void schedule_retry(const FxServiceModule *api)
{
    next_poll_at = api->time_ms > UINT64_MAX - WAV_RETRY_MS ?
                   UINT64_MAX : api->time_ms + WAV_RETRY_MS;
}

static int queue_m2_reg(const FxServiceModule *api)
{
    FxZ63Menu2Row row;
    zero_bytes(&row, (uint32_t)sizeof(row));
    row.size = (uint32_t)sizeof(row);
    row.version = FX_Z63_MENU2_VERSION;
    row.visible = 1u;
    row.enabled = 1u;
    if (m2_step == 0u) {
        copy_id(row.id, FX_Z63_MENU2_ID_BYTES, "wavshut.menu");
        row.place = FX_Z63_MENU_PLACE_NATIVE_SOUND_ROW;
        row.control = FX_Z63_MENU2_CONTROL_SUBPAGE;
        row.order = 10;
        copy_u16(row.title_zh, FX_Z63_MENU2_TEXT_UTF16, k_wav_title_zh);
        copy_u16(row.title_en, FX_Z63_MENU2_TEXT_UTF16, k_wav_title_en);
        copy_u16(row.help_zh, FX_Z63_MENU2_HELP_UTF16, k_wav_help_zh);
        copy_u16(row.help_en, FX_Z63_MENU2_HELP_UTF16, k_wav_help_en);
    } else {
        uint32_t idx = m2_step - 1u;
        copy_id(row.id, FX_Z63_MENU2_ID_BYTES, k_wav_ids[idx]);
        row.place = FX_Z63_MENU_PLACE_OWN_PAGE;
        row.control = FX_Z63_MENU2_CONTROL_RADIO;
        row.order = (int32_t)((idx + 1u) * 10u);
        copy_u16(row.title_zh, FX_Z63_MENU2_TEXT_UTF16, k_wav_opt_zh[idx]);
        copy_u16(row.title_en, FX_Z63_MENU2_TEXT_UTF16, k_wav_opt_en[idx]);
        row.option_count = 2u;
        copy_u16(row.options[0], FX_Z63_MENU2_OPTION_UTF16, k_wav_opt_zh[idx]);
        copy_u16(row.options[1], FX_Z63_MENU2_OPTION_UTF16, k_wav_opt_en[idx]);
        row.value = (idx == policy.selected) ? 1u : 0u;
    }
    if (fx_sdk_z63_menu2_register(&client, api, menu_binding, &row) != FX_OK)
        return 0;
    op = OP_M2_REG;
    return 1;
}

static int queue_m2_upd(const FxServiceModule *api, uint32_t idx, uint32_t preset)
{
    FxZ63Menu2Update upd;
    zero_bytes(&upd, (uint32_t)sizeof(upd));
    upd.handle = m2_radio[idx];
    upd.value = (idx == preset) ? 1u : 0u;
    upd.visible = 1u;
    upd.enabled = m2_allowed ? 1u : 0u;
    copy_u16(upd.options[0], FX_Z63_MENU2_OPTION_UTF16, k_wav_opt_zh[idx]);
    copy_u16(upd.options[1], FX_Z63_MENU2_OPTION_UTF16, k_wav_opt_en[idx]);
    m2_upd_idx = idx;
    m2_want_preset = preset;
    if (fx_sdk_z63_menu2_update(&client, api, menu_binding, &upd) != FX_OK)
        return 0;
    op = OP_M2_UPD;
    return 1;
}

static int submit_clear(const FxServiceModule *api)
{
    if (!service_binding)
        return 0;
    if (fx_sdk_z63_wav_clear(&client, api, service_binding) != FX_OK)
        return 0;
    op = OP_CLEAR;
    return 1;
}

static void abandon_selection(const FxServiceModule *api)
{
    wav_shutter_policy_clear(&policy);
    m2_shown_valid = 0u;
    if (file_handle) {
        selection_abort_after_close = 1u;
        FxFileRequest close = {.handle = file_handle, .bytes = 0u,
                               .mode = 0u, .name = {0}};
        if (fx_sdk_platform(&client, api, FX_BIND_CALL, file_binding,
                            FX_FILE_CLOSE, 0u, &close, sizeof(close)) == FX_OK) {
            op = OP_FILE_CLOSE;
            return;
        }
        file_handle = 0u;
    }
    if (!submit_clear(api))
        op = OP_NONE;
}

static void begin_selection(const FxServiceModule *api, uint32_t preset)
{
    op = OP_NONE;
    if (!preset || preset > FX_Z63_WAV_SHUTTER_PRESETS) {
        wav_shutter_policy_clear(&policy);
        m2_shown_valid = 0u;
        (void)submit_clear(api);
        return;
    }
    const char *path = wav_shutter_preset_path(preset);
    if (!path || !file_binding) {
        abandon_selection(api);
        return;
    }
    selection_preset = preset;
    selection_abort_after_close = 0u;
    selection_read_done = 0u;
    if (fx_sdk_z63_file_open(&client, api, file_binding, path) != FX_OK) {
        abandon_selection(api);
        return;
    }
    op = OP_FILE_OPEN;
}

static void handle_reply(const FxServiceModule *api, const FxServiceReply *r)
{
    const uint32_t current = op;
    switch (current) {
    case OP_OPEN_FILES:
        if (r->result == FX_OK && r->value[0])
            file_binding = r->value[0];
        else
            schedule_retry(api);
        op = OP_NONE;
        break;
    case OP_OPEN_MENU:
        if (r->result == FX_OK && r->value[0]) {
            menu_binding = r->value[0];
            op = OP_NONE;
        } else {
            schedule_menu(api);
            op = OP_NONE;
        }
        break;
    case OP_M2_REG:
        if (r->result == FX_OK && r->value[0]) {
            if (m2_step > 0u) m2_radio[m2_step - 1u] = (uint32_t)r->value[0];
            ++m2_step;
            m2_shown_valid = 0u;
            if (m2_step >= 1u + WAV_RADIO_COUNT)
                retry_menu_at = UINT64_MAX;
        } else if (r->result == FX_STATE) {
            retry_menu_at = UINT64_MAX;
        } else {
            schedule_menu(api);
        }
        op = OP_NONE;
        break;
    case OP_M2_UPD:
        if (r->result == FX_OK) {
            if (m2_upd_idx + 1u < WAV_RADIO_COUNT) {
                op = OP_NONE;
                (void)queue_m2_upd(api, m2_upd_idx + 1u, m2_want_preset);
                return;
            }
            m2_shown_valid = 1u;
            m2_shown_preset = m2_want_preset;
        }
        op = OP_NONE;
        break;
    case OP_M2_POLL:
        op = OP_NONE;
        if (r->result == FX_OK && r->bytes >= 12u) {
            uint32_t ev = read_u32(r->data + 4u);
            if (ev == FX_Z63_MENU2_CONTROL_RADIO && m2_allowed) {
                begin_selection(api, m2_poll_idx);
                m2_poll_idx = (m2_poll_idx + 1u) % WAV_RADIO_COUNT;
                return;
            }
        }
        m2_poll_idx = (m2_poll_idx + 1u) % WAV_RADIO_COUNT;
        break;
    case OP_OPEN_SERVICE:
        if (r->result == FX_OK && r->value[0]) {
            service_binding = r->value[0];
            setup_step = 1u;
        } else {
            schedule_retry(api);
        }
        op = OP_NONE;
        break;
    case OP_CONFIGURE:
        if (r->result == FX_OK)
            setup_step = 2u;
        else
            schedule_retry(api);
        op = OP_NONE;
        break;
    case OP_QUERY:
        if (r->result == FX_OK && r->bytes == (uint32_t)sizeof(FxZ63WavStatus)) {
            FxZ63WavStatus status;
            for (uint32_t i = 0u; i < (uint32_t)sizeof(status); ++i)
                ((uint8_t *)&status)[i] = r->data[i];
            if (m2_allowed != (status.allowed ? 1u : 0u)) {
                m2_allowed = status.allowed ? 1u : 0u;
                m2_shown_valid = 0u;
            }
            if (!status.allowed) {
                wav_shutter_policy_clear(&policy);
                op = OP_NONE;
                schedule_poll(api);
            } else if (fx_sdk_z63_wav_next_event(
                           &client, api, service_binding) == FX_OK) {
                op = OP_NEXT_EVENT;
            } else {
                if (!status.active && !status.selected && policy.selected) {
                    wav_shutter_policy_clear(&policy);
                    m2_shown_valid = 0u;
                }
                op = OP_NONE;
                schedule_poll(api);
            }
        } else {
            op = OP_NONE;
            schedule_retry(api);
        }
        break;
    case OP_NEXT_EVENT:
        if (r->result == FX_OK &&
            r->bytes == (uint32_t)sizeof(FxZ63FeatureEvent)) {
            FxZ63FeatureEvent event;
            for (uint32_t i = 0u; i < (uint32_t)sizeof(event); ++i)
                ((uint8_t *)&event)[i] = r->data[i];
            if (event.kind == FX_Z63_WAV_EVENT_SELECT) {
                begin_selection(api, event.value);
            } else {
                wav_shutter_policy_clear(&policy);
                m2_shown_valid = 0u;
                op = OP_NONE;
                next_poll_at = 0u;
            }
        } else {
            op = OP_NONE;
            schedule_poll(api);
        }
        break;
    case OP_FILE_OPEN:
        if (r->result == FX_OK && r->value[0]) {
            file_handle = r->value[0];
            if (fx_sdk_file_seek(&client, api, file_binding, file_handle,
                                 0, FX_SEEK_END) == FX_OK)
                op = OP_FILE_SIZE;
            else
                abandon_selection(api);
        } else {
            abandon_selection(api);
        }
        break;
    case OP_FILE_SIZE:
        if (r->result == FX_OK && r->value[0] &&
            r->value[0] <= (uint64_t)WAV_SHUTTER_MAX_FILE_BYTES + 1u) {
            selection_bytes = (uint32_t)r->value[0];
            if (fx_sdk_file_seek(&client, api, file_binding, file_handle,
                                 0, FX_SEEK_SET) == FX_OK)
                op = OP_FILE_SEEK0;
            else
                abandon_selection(api);
        } else {
            abandon_selection(api);
        }
        break;
    case OP_FILE_SEEK0:
        if (r->result == FX_OK && r->value[0] == 0u) {
            FxFileModuleRequest read = {
                file_handle, (uintptr_t)wav_file, selection_bytes, 0u,
            };
            if (fx_sdk_platform(&client, api, FX_BIND_CALL, file_binding,
                                FX_FILE_READ_MODULE, 0u, &read,
                                sizeof(read)) == FX_OK)
                op = OP_FILE_READ;
            else
                abandon_selection(api);
        } else {
            abandon_selection(api);
        }
        break;
    case OP_FILE_READ:
        if (r->result == FX_OK && r->value[0] == selection_bytes) {
            selection_read_done = 1u;
            FxFileRequest close = {.handle = file_handle, .bytes = 0u,
                                   .mode = 0u, .name = {0}};
            if (fx_sdk_platform(&client, api, FX_BIND_CALL, file_binding,
                                FX_FILE_CLOSE, 0u, &close, sizeof(close)) == FX_OK)
                op = OP_FILE_CLOSE;
            else
                abandon_selection(api);
        } else {
            abandon_selection(api);
        }
        break;
    case OP_FILE_CLOSE:
        file_handle = 0u;
        if (selection_abort_after_close) {
            selection_abort_after_close = 0u;
            if (!submit_clear(api))
                op = OP_NONE;
        } else if (selection_read_done &&
                   wav_shutter_policy_select_buffer(
                       &policy, 1, selection_preset, wav_file,
                       selection_bytes, (uint32_t)sizeof(wav_file))) {
            FxZ63WavPublish publish;
            publish.module_address = (uint64_t)(uintptr_t)policy.view.pcm;
            publish.preset = selection_preset;
            publish.sample_rate_hz = policy.view.sample_rate_hz;
            publish.channels = policy.view.channels;
            publish.bytes_per_frame = policy.view.bytes_per_frame;
            publish.frame_count = policy.view.frame_count;
            publish.duration_ms_floor = policy.view.duration_ms_floor;
            publish.pcm_bytes = (uint32_t)policy.view.pcm_bytes;
            publish.reserved = 0u;
            if (fx_sdk_z63_wav_publish(&client, api, service_binding,
                                       &publish) == FX_OK)
                op = OP_PUBLISH;
            else
                abandon_selection(api);
        } else {
            abandon_selection(api);
        }
        break;
    case OP_PUBLISH:
        if (r->result != FX_OK) {
            wav_shutter_policy_clear(&policy);
        }
        m2_shown_valid = 0u;
        op = OP_NONE;
        next_poll_at = 0u;
        break;
    case OP_CLEAR:
        m2_shown_valid = 0u;
        op = OP_NONE;
        schedule_poll(api);
        break;
    default:
        op = OP_NONE;
        break;
    }
}

static void submit_next(const FxServiceModule *api)
{
    if (!service_binding) {
        if (fx_sdk_open(&client, api, FX_Z63_WAV_SHUTTER_BINDING,
                        FX_Z63_WAV_SHUTTER_VERSION) == FX_OK)
            op = OP_OPEN_SERVICE;
        return;
    }
    if (setup_step == 1u) {
        FxZ63WavConfig config;
        copy_config(&config);
        if (fx_sdk_z63_wav_configure(&client, api, service_binding,
                                     &config) == FX_OK)
            op = OP_CONFIGURE;
        return;
    }
    if (!menu_binding && retry_menu_at != UINT64_MAX &&
        api->time_ms >= retry_menu_at) {
        if (fx_sdk_open(&client, api, FX_Z63_MENU_BINDING,
                        FX_Z63_MENU_VERSION) == FX_OK)
            op = OP_OPEN_MENU;
        return;
    }
    if (menu_binding && m2_step < 1u + WAV_RADIO_COUNT) {
        (void)queue_m2_reg(api);
        return;
    }
    if (api->time_ms < next_poll_at) {
        if (menu_binding && m2_step >= 1u + WAV_RADIO_COUNT) {
            if (!m2_shown_valid || m2_shown_preset != policy.selected) {
                (void)queue_m2_upd(api, 0u, policy.selected);
                return;
            }
            if (m2_radio[m2_poll_idx] &&
                fx_sdk_z63_menu2_event(&client, api, menu_binding,
                                       m2_radio[m2_poll_idx]) == FX_OK) {
                op = OP_M2_POLL;
                return;
            }
        }
        return;
    }
    if (fx_sdk_z63_wav_query(&client, api, service_binding) == FX_OK)
        op = OP_QUERY;
}

int fenestra_module_entry(const FxModuleServices *base)
{
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (!base || base->abi != FX_ABI ||
        base->bytes < (uint32_t)sizeof(FxServiceModule) ||
        api->service_abi != FX_SERVICE_ABI || !api->exchange)
        return FX_ARGUMENT;
    const uint32_t required = FX_SDK_QUERY | FX_SDK_MENU |
                              FX_SDK_BINDING | FX_SDK_FILES;
    if ((api->capabilities & required) != required)
        return FX_CAPABILITY;
    if (api->owner != owner || api->generation != generation) {
        owner = api->owner;
        generation = api->generation;
        reset_runtime();
    }
    if (api->event == FX_EVENT_STOP) {
        wav_shutter_policy_clear(&policy);
        if (!client.pending && service_binding &&
            fx_sdk_z63_wav_clear(&client, api, service_binding) == FX_OK)
            op = OP_CLEAR;
        return 0;
    }
    if (client.pending) {
        FxServiceReply reply;
        const FxResult taken = fx_sdk_take(&client, api, &reply);
        if (taken == FX_BUSY)
            return 0;
        if (taken != FX_OK) {
            client.pending = 0u;
            schedule_retry(api);
            return 0;
        }
        handle_reply(api, &reply);
        return 0;
    }
    if (!file_binding) {
        if (api->time_ms >= next_poll_at &&
            fx_sdk_open(&client, api, FX_Z63_FILE_BINDING,
                        FX_Z63_FILE_VERSION) == FX_OK)
            op = OP_OPEN_FILES;
        return 0;
    }
    submit_next(api);
    return 0;
}
