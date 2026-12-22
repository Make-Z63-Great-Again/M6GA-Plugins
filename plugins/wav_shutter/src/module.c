#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "fenestra_file_sdk.h"
#include "sound_layout.h"
#include "wav_shutter_policy.h"
#include "wav_text.h"

#include <stdint.h>

#define WAV_FEATURE_ID 17u
#define WAV_POLL_MS 250u
#define WAV_RETRY_MS 1000u

enum {
    OP_NONE = 0u,
    OP_OPEN_MENU, OP_MENU_REGISTER, OP_MENU_SHOW,
    OP_OPEN_SERVICE, OP_CONFIGURE, OP_TEXT_HANS, OP_TEXT_HANT,
    OP_QUERY, OP_NEXT_EVENT,
    OP_FILE_OPEN, OP_FILE_SIZE, OP_FILE_SEEK0, OP_FILE_READ,
    OP_FILE_CLOSE, OP_PUBLISH, OP_CLEAR
};

static FxSdkClient client;
static WavShutterPolicy policy;
static WavShutterLayout layout;
static uint32_t owner, generation;
static uint32_t op, setup_step, menu_handle, menu_visible;
static uint64_t service_binding, file_binding, menu_binding;
static uint64_t retry_menu_at, next_poll_at;
static uint64_t file_handle;
static uint32_t selection_preset, selection_bytes, selection_abort_after_close;
static uint32_t selection_read_done;
static uint8_t wav_file[WAV_SHUTTER_MAX_FILE_BYTES + 1u];

static void reset_runtime(void)
{
    client = (FxSdkClient){0u, 0u};
    wav_shutter_policy_init(&policy);
    wav_shutter_layout_default(&layout);
    op = setup_step = menu_handle = menu_visible = 0u;
    service_binding = file_binding = menu_binding = 0u;
    retry_menu_at = next_poll_at = 0u;
    file_handle = 0u;
    selection_preset = selection_bytes = selection_abort_after_close = 0u;
    selection_read_done = 0u;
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

static int pack_text(uint32_t language, FxZ63FeatureTextBatch *out)
{
    uint32_t count = 0u, pos = 0u, i;
    const WavTextEntry *entries = wav_text_entries(language, &count);
    if (!entries || count != FX_Z63_WAV_TEXT_COUNT)
        return 0;
    for (i = 0u; i < (uint32_t)sizeof(*out); ++i)
        ((uint8_t *)out)[i] = 0u;
    out->first_slot = 0u;
    out->slot_count = count;
    out->language = language;
    for (i = 0u; i < count; ++i) {
        uint32_t j = 0u;
        if (entries[i].slot != i)
            return 0;
        while (entries[i].text[j]) {
            if (pos >= FX_Z63_TEXT_WORDS)
                return 0;
            out->text[pos++] = entries[i].text[j++];
        }
        if (pos >= FX_Z63_TEXT_WORDS || j >= 63u)
            return 0;
        out->text[pos++] = 0u;
    }
    out->units = pos;
    return 1;
}

static void schedule_menu(const FxServiceModule *api)
{
    menu_binding = 0u;
    menu_handle = 0u;
    menu_visible = 0u;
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
        /* A synchronous open failure must clear any prior selection and fall
         * back to the stock sound, exactly like a read or parse failure. */
        abandon_selection(api);
        return;
    }
    op = OP_FILE_OPEN;
}

static void handle_reply(const FxServiceModule *api, const FxServiceReply *r)
{
    const uint32_t current = op;
    switch (current) {
    case OP_OPEN_MENU:
        if (r->result == FX_OK && r->value[0]) {
            menu_binding = r->value[0];
            if (fx_sdk_z63_menu_register(&client, api, menu_binding,
                                          WAV_FEATURE_ID) == FX_OK)
                op = OP_MENU_REGISTER;
            else {
                schedule_menu(api);
                op = OP_NONE;
            }
        } else {
            schedule_menu(api);
            op = OP_NONE;
        }
        break;
    case OP_MENU_REGISTER:
        if (r->result == FX_OK && r->value[0]) {
            menu_handle = (uint32_t)r->value[0];
            if (fx_sdk_z63_menu_show(&client, api, menu_binding,
                                     menu_handle, 1u) == FX_OK)
                op = OP_MENU_SHOW;
            else {
                schedule_menu(api);
                op = OP_NONE;
            }
        } else if (r->result == FX_STATE) {
            retry_menu_at = UINT64_MAX;
            op = OP_NONE;
        } else {
            schedule_menu(api);
            op = OP_NONE;
        }
        break;
    case OP_MENU_SHOW:
        if (r->result == FX_OK) {
            menu_visible = 1u;
            retry_menu_at = UINT64_MAX;
        } else {
            schedule_menu(api);
        }
        op = OP_NONE;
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
    case OP_TEXT_HANS:
        if (r->result == FX_OK)
            setup_step = 3u;
        else
            schedule_retry(api);
        op = OP_NONE;
        break;
    case OP_TEXT_HANT:
        if (r->result == FX_OK)
            setup_step = 4u;
        else
            schedule_retry(api);
        op = OP_NONE;
        break;
    case OP_QUERY:
        if (r->result == FX_OK && r->bytes == (uint32_t)sizeof(FxZ63WavStatus)) {
            FxZ63WavStatus status;
            for (uint32_t i = 0u; i < (uint32_t)sizeof(status); ++i)
                ((uint8_t *)&status)[i] = r->data[i];
            if (!status.allowed) {
                wav_shutter_policy_clear(&policy);
                op = OP_NONE;
                schedule_poll(api);
            } else if (fx_sdk_z63_wav_next_event(
                           &client, api, service_binding) == FX_OK) {
                op = OP_NEXT_EVENT;
            } else {
                if (!status.active && !status.selected && policy.selected)
                    wav_shutter_policy_clear(&policy);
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
        op = OP_NONE;
        next_poll_at = 0u;
        break;
    case OP_CLEAR:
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
    if (setup_step == 2u || setup_step == 3u) {
        FxZ63FeatureTextBatch batch;
        const uint32_t language = setup_step == 2u ? 0u : 1u;
        if (pack_text(language, &batch) &&
            fx_sdk_z63_wav_text(&client, api, service_binding,
                                &batch) == FX_OK)
            op = setup_step == 2u ? OP_TEXT_HANS : OP_TEXT_HANT;
        return;
    }
    if (!menu_binding && op != OP_NONE)
        return;
    if (api->time_ms < next_poll_at) {
        if (!menu_binding && retry_menu_at != UINT64_MAX &&
            api->time_ms >= retry_menu_at) {
            if (fx_sdk_open(&client, api, FX_Z63_MENU_BINDING,
                            FX_Z63_MENU_VERSION) == FX_OK)
                op = OP_OPEN_MENU;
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
    submit_next(api);
    return 0;
}
