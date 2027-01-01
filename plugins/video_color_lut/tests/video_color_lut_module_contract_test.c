#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "fenestra_resources.h"
#include "vcl_log_curves.h"
#include "vcl_log_interlock.h"
#include "vcl_lut3d.h"
#include "vcl_lut_config.h"
#include "vcl_view_assist.h"
#include "menu2_fake_host.h"
#include "fenestra_z63_menu3.h"

#include <stdio.h>
#include <string.h>

#define COLOR_TOKEN   UINT64_C(0x1111)
#define TONE_TOKEN    UINT64_C(0x2222)
#define PHOTO_TOKEN   UINT64_C(0x3333)
#define DISPLAY_TOKEN UINT64_C(0x4444)
#define CONFIG_TOKEN  UINT64_C(0x4545)
#define FILE_TOKEN    UINT64_C(0x5555)
#define GATE_TOKEN    UINT64_C(0x6666)
#define CFG_HANDLE    UINT64_C(0x5151)
#define LUT_HANDLE    UINT64_C(0x5252)
#define DIR_HANDLE    UINT64_C(0x5353)
#define LUT_READ_CHUNK \
    (FX_SERVICE_BYTES - (uint32_t)sizeof(FxFileRequest))

extern int fenestra_module_entry(const FxModuleServices *);

static FxServiceModule api;
static FxServiceExchange exchange;
static FakeMenu menu;
static uint32_t generation = 1u;
static uint32_t app_ready;
static uint32_t photo_late;     /* this service opens later than the rest */
static uint32_t file_type = VCL_LOG_FILE_H265_10;
static uint32_t current_tone = VCL_LOG_TONE_SDR;
static uint32_t saved_tone = VCL_LOG_TONE_SDR;
static uint32_t native_va = VCL_VA_ON;
static uint32_t color_generation = 1u;
static uint32_t tone_generation = 1u;
static uint32_t color_committed;
static uint32_t cfg_present;
static uint32_t cfg_short;
static uint32_t cfg_legacy_v1;
static uint32_t lut_present;
static uint32_t dir_has_red;
static uint32_t dir_open_fail, dir_fault, commit_fault;
static uint32_t list_reject_tail;
static uint32_t dir_entry_index;
static uint8_t lut_data[30000];
static uint32_t lut_data_len;
static uint32_t lut_pos;
static vcl_lut_cfg disk_cfg;
static char opened_file[64];
static char opened_dir[64];
static FxZ63VideoColorView published_view;
static uint32_t published_view_calls;
static FxZ63VideoColorCommand ui_command;
static uint32_t ui_command_pending;
static uint32_t ui_command_consumed;
static uint32_t config_write_calls, write_failures;
static FxResult write_fault;
static FxZ63CardConfigRecord last_config_record;
static uint32_t file_open_calls;
static uint32_t file_read_calls;
static uint32_t file_close_calls;
static uint32_t dir_open_calls;
static uint32_t dir_next_calls;
static uint32_t dir_close_calls;
static uint32_t tone_set_calls;
static uint32_t log_handles[2], pending_mutex, reject_attach, m3_polls;
static uint32_t switch_while_reading;
static FxZ63LogDisplayConfig display;
static uint32_t last_tone_set;
static uint32_t last_tone_key;
static uint32_t curve_stage_calls;
static FxZ63VideoColorCurve last_curve;
static uint32_t va_stage_calls;
static FxZ63VideoColorViewAssist last_va_record;
static uint32_t commit_calls;
static FxZ63VideoColorCommit last_commit;
static uint32_t restore_calls;
static uint32_t restore_fail;
static uint32_t photo_clear_calls;
static uint32_t photo_publish_calls;
static FxZ63PhotoLogCache last_photo;
static uint32_t display_clear_calls;
static uint32_t gate_on;
static uint32_t gate_set_calls;
static uint32_t gate_persist_calls;
static uint32_t max_request_bytes;
static uint32_t failures;
static uint32_t checks;

static void check(int condition, const char *name)
{
    ++checks;
    if (condition) {
        printf("PASS %s\n", name);
    } else {
        ++failures;
        printf("FAIL %s\n", name);
    }
}

static int text_eq(const char *left, const char *right)
{
    if (!left || !right)
        return 0;
    while (*left && *left == *right) {
        ++left;
        ++right;
    }
    return *left == *right;
}

static void reset_module(void)
{
    memset(&api, 0, sizeof(api));
    memset(&exchange, 0, sizeof(exchange));
    memset(&menu, 0, sizeof(menu));
    ++generation;
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.owner = 17u;
    api.generation = generation;
    api.capabilities = FX_SDK_QUERY | FX_SDK_BINDING | FX_SDK_FILES |
                       FX_SDK_MENU;
    api.exchange = &exchange;
    app_ready = 0u;
    photo_late = 0u;
    file_type = VCL_LOG_FILE_H265_10;
    current_tone = VCL_LOG_TONE_SDR;
    saved_tone = VCL_LOG_TONE_SDR;
    native_va = VCL_VA_ON;
    color_generation = 1u;
    tone_generation = 1u;
    color_committed = 0u;
    cfg_present = 0u;
    cfg_short = 0u;
    cfg_legacy_v1 = 0u;
    lut_present = 0u;
    dir_has_red = 0u;
    dir_open_fail = dir_fault = commit_fault = list_reject_tail = 0u;
    dir_entry_index = 0u;
    lut_data_len = 0u;
    lut_pos = 0u;
    memset(&disk_cfg, 0, sizeof(disk_cfg));
    disk_cfg.strength = VCL_LUT3D_STRENGTH_DEFAULT;
    disk_cfg.route = VCL_LUT3D_ROUTE_DEFAULT;
    memset(opened_file, 0, sizeof(opened_file));
    memset(opened_dir, 0, sizeof(opened_dir));
    memset(&published_view, 0, sizeof(published_view));
    published_view_calls = 0u;
    memset(&ui_command, 0, sizeof(ui_command));
    ui_command_pending = 0u;
    ui_command_consumed = 0u;
    config_write_calls = write_failures = 0u;
    write_fault = FX_OK;
    memset(&last_config_record, 0, sizeof(last_config_record));
    file_open_calls = 0u;
    file_read_calls = 0u;
    file_close_calls = 0u;
    dir_open_calls = 0u;
    dir_next_calls = 0u;
    dir_close_calls = 0u;
    tone_set_calls = 0u;
    memset(log_handles, 0, sizeof(log_handles));
    pending_mutex = reject_attach = m3_polls = 0u;
    switch_while_reading = 0u;
    memset(&display, 0, sizeof(display));
    last_tone_set = UINT32_MAX;
    last_tone_key = UINT32_MAX;
    curve_stage_calls = 0u;
    memset(&last_curve, 0, sizeof(last_curve));
    va_stage_calls = 0u;
    memset(&last_va_record, 0, sizeof(last_va_record));
    commit_calls = 0u;
    memset(&last_commit, 0, sizeof(last_commit));
    restore_calls = 0u;
    restore_fail = 0u;
    photo_clear_calls = 0u;
    photo_publish_calls = 0u;
    memset(&last_photo, 0, sizeof(last_photo));
    display_clear_calls = 0u;
    gate_on = 0u;
    gate_set_calls = 0u;
    gate_persist_calls = 0u;
    max_request_bytes = 0u;
}

static void make_zero_cube(void)
{
    static const char header[] = "LUT_3D_SIZE 17\n";
    static const char row[] = "0 0 0\n";
    uint32_t pos = 0u;
    memcpy(lut_data + pos, header, sizeof(header) - 1u);
    pos += (uint32_t)sizeof(header) - 1u;
    for (uint32_t i = 0u; i < 17u * 17u * 17u; ++i) {
        memcpy(lut_data + pos, row, sizeof(row) - 1u);
        pos += (uint32_t)sizeof(row) - 1u;
    }
    lut_data_len = pos;
    lut_pos = 0u;
}

static void fill_cfg(void)
{
    memset(exchange.reply.data, 0, sizeof(exchange.reply.data));
    if (cfg_legacy_v1) {
        uint8_t *raw = exchange.reply.data;
        const char *name = disk_cfg.names[VCL_LOG_LOG3G10];
        uint32_t n = (uint32_t)strlen(name);
        if (n >= 32u)
            n = 31u;
        memcpy(raw + 0u, "FXLUT1", 6u);
        raw[8] = (uint8_t)disk_cfg.strength;
        raw[12] = disk_cfg.route == 3u ? 1u : 0u;
        if (n)
            memcpy(raw + 20u, name, n);
        vcl_lut_cfg_sha256(raw + 20u, n, raw + 52u);
        {
            uint32_t crc = vcl_lut_cfg_crc32(raw, 84u);
            raw[84] = (uint8_t)crc;
            raw[85] = (uint8_t)(crc >> 8);
            raw[86] = (uint8_t)(crc >> 16);
            raw[87] = (uint8_t)(crc >> 24);
        }
        exchange.reply.bytes = 88u;
    } else {
        (void)vcl_lut_cfg_build(exchange.reply.data, &disk_cfg);
        exchange.reply.bytes = VCL_CFG_BYTES;
    }
}

static void reply_tone_state(FxServiceReply *reply, uint32_t value)
{
    FxZ63VideoToneState state;
    memset(&state, 0, sizeof(state));
    state.value = value;
    state.generation = tone_generation;
    memcpy(reply->data, &state, sizeof(state));
    reply->bytes = (uint32_t)sizeof(state);
}

static void fill_dir_entry(FxServiceReply *reply, const char *name)
{
    FxFileDirectoryEntry entry;
    memset(&entry, 0, sizeof(entry));
    uint32_t n = (uint32_t)strlen(name);
    for (uint32_t i = 0u; i < n && i < 255u; ++i)
        entry.name[i] = (uint16_t)(unsigned char)name[i];
    memcpy(reply->data, &entry, sizeof(entry));
    reply->bytes = (uint32_t)sizeof(entry);
}

static void respond(const FxServiceRequest *request)
{
    FxServiceReply reply;
    memset(&reply, 0, sizeof(reply));
    reply.sequence = request->sequence;
    if (request->bytes > max_request_bytes)
        max_request_bytes = request->bytes;
    if (request->bytes > FX_SERVICE_BYTES) {
        ++failures;
        reply.result = FX_ARGUMENT;
        exchange.reply = reply;
        return;
    }
    if (request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_OPEN) {
        const char *name = (const char *)request->data;
        if (request->bytes != 64u) {
            reply.result = FX_ARGUMENT;
        } else if (text_eq(name, FX_Z63_VIDEO_COLOR_BINDING)) {
            reply.result = app_ready ? FX_OK : FX_INTERRUPTED;
            reply.value[0] = app_ready ? COLOR_TOKEN : 0u;
            reply.value[1] = FX_BIND_DEVICE;
            reply.value[2] = FX_CALL_DEVICE;
        } else if (text_eq(name, FX_Z63_VIDEO_TONE_BINDING)) {
            reply.result = app_ready ? FX_OK : FX_INTERRUPTED;
            reply.value[0] = app_ready ? TONE_TOKEN : 0u;
            reply.value[1] = FX_BIND_DEVICE;
            reply.value[2] = FX_CALL_DEVICE;
        } else if (text_eq(name, FX_Z63_VIDEO_PHOTO_LOG_BINDING)) {
            reply.result = app_ready && !photo_late ? FX_OK : FX_INTERRUPTED;
            reply.value[0] = app_ready && !photo_late ? PHOTO_TOKEN : 0u;
            reply.value[1] = FX_BIND_DEVICE;
            reply.value[2] = FX_CALL_DEVICE;
        } else if (text_eq(name, FX_Z63_VIDEO_LOG_DISPLAY_BINDING)) {
            reply.result = app_ready ? FX_OK : FX_INTERRUPTED;
            reply.value[0] = app_ready ? DISPLAY_TOKEN : 0u;
            reply.value[1] = FX_BIND_DEVICE;
            reply.value[2] = FX_CALL_DEVICE;
        } else if (text_eq(name, FX_Z63_CARD_CONFIG_BINDING)) {
            reply.result = app_ready ? FX_OK : FX_INTERRUPTED;
            reply.value[0] = app_ready ? CONFIG_TOKEN : 0u;
            reply.value[1] = FX_BIND_DEVICE;
            reply.value[2] = FX_CALL_DEVICE;
        } else if (text_eq(name, FX_Z63_FILE_BINDING)) {
            reply.result = app_ready ? FX_OK : FX_INTERRUPTED;
            reply.value[0] = app_ready ? FILE_TOKEN : 0u;
        } else if (text_eq(name, FX_Z63_GATE_BINDING)) {
            reply.result = app_ready ? FX_OK : FX_INTERRUPTED;
            reply.value[0] = app_ready ? GATE_TOKEN : 0u;
            reply.value[1] = FX_BIND_DEVICE;
            reply.value[2] = FX_CALL_DEVICE;
        } else if (text_eq(name, FX_Z63_MENU_BINDING)) {
            reply.result = FX_OK;
            reply.value[0] = FAKE_MENU_BINDING;
            reply.value[1] = FX_BIND_DEVICE;
            reply.value[2] = FX_CALL_DEVICE;
        } else {
            reply.result = FX_CAPABILITY;
        }
        exchange.reply = reply;
        return;
    }
    if (request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_CALL &&
        request->arg[1] == FAKE_MENU_BINDING) {
        if (list_reject_tail && request->arg[2] == FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_LIST_SET) {
            FxZ63Menu2ListChunk chunk;
            memcpy(&chunk, request->data, sizeof(chunk));
            if (chunk.total > FX_Z63_MENU2_LIST_CHUNK) {
                if (chunk.offset && list_reject_tail < 3u) {
                    list_reject_tail = 2u;
                    reply.result = FX_ARGUMENT;
                    exchange.reply = reply;
                    return;
                }
                if (!chunk.offset && list_reject_tail == 2u) list_reject_tail = 3u;
            }
        }
        fake_menu_call(&menu, request, &reply);
        uint32_t cmd = (uint32_t)request->arg[2];
        if (cmd == FX_Z63_M3_CMD(FX_Z63_MENU3_MUTEX_OPTION)) {
            FxZ63Menu3Mutex mx;
            memcpy(&mx, request->data, sizeof(mx));
            log_handles[mx.option_id == FX_Z63_M3_TONE_HV_LOG3G10] = (uint32_t)reply.value[0];
        }
        if (reject_attach && cmd == FX_Z63_M3_CMD(FX_Z63_MENU3_ATTACH_SUBPAGE))
            reply.result = FX_CAPABILITY;
        if (cmd == FX_Z63_M3_CMD(FX_Z63_MENU3_POLL_EVENT))
            ++m3_polls;
        if (pending_mutex && cmd == FX_Z63_M3_CMD(FX_Z63_MENU3_SET_VALUE))
            check(0, "SET_VALUE must not run while a menu3 event is pending");
        if (pending_mutex && cmd == FX_Z63_M3_CMD(FX_Z63_MENU3_POLL_EVENT)) {
            int stock = pending_mutex == FX_Z63_M3_ROW_H265_NLOG || pending_mutex == 1u;
            FxZ63Menu3Event ev = {log_handles[pending_mutex != FX_Z63_M3_TONE_HV_SLOG3],
                stock ? FX_Z63_M3_EV_STOCK_SELECT : FX_Z63_M3_EV_MUTEX_SELECT, 2u,
                FX_Z63_M3_PAGE_VIDEO_TONE, pending_mutex == 1u ? 0u : pending_mutex, 1u, 0u, 0u};
            memcpy(reply.data, &ev, sizeof(ev));
            reply.bytes = sizeof(ev);
            reply.result = FX_OK;
            pending_mutex = 0u;
        }
        exchange.reply = reply;
        return;
    }
    if (request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_CALL &&
        request->arg[1] == COLOR_TOKEN) {
        uint32_t op = (uint32_t)request->arg[2];
        if (op == FX_Z63_VIDEO_COLOR_STAGE_CURVE &&
            request->bytes == sizeof(FxZ63VideoColorCurve)) {
            memcpy(&last_curve, request->data, sizeof(last_curve));
            ++curve_stage_calls;
            reply.result = last_curve.reserved == 0u ? FX_OK : FX_ARGUMENT;
        } else if (op == FX_Z63_VIDEO_COLOR_STAGE_VIEW_ASSIST &&
                   request->bytes == sizeof(FxZ63VideoColorViewAssist)) {
            memcpy(&last_va_record, request->data, sizeof(last_va_record));
            ++va_stage_calls;
            reply.result = (last_va_record.flags == 0u &&
                            last_va_record.reserved0 == 0u &&
                            last_va_record.reserved1 == 0u &&
                            last_va_record.record[0] == 1u &&
                            last_va_record.record[1] == 1u) ? FX_OK :
                                                            FX_ARGUMENT;
        } else if (op == FX_Z63_VIDEO_COLOR_COMMIT &&
                   request->bytes == sizeof(FxZ63VideoColorCommit)) {
            memcpy(&last_commit, request->data, sizeof(last_commit));
            ++commit_calls;
            if (last_commit.flags != 0u || last_commit.reserved != 0u ||
                last_commit.tone != FX_Z63_VIDEO_COLOR_TONE_LOG) {
                reply.result = FX_ARGUMENT;
            } else if (last_commit.expected_generation != 0u &&
                       last_commit.expected_generation != color_generation) {
                reply.result = FX_STALE;
            } else {
                if (!color_committed)
                    saved_tone = current_tone;
                current_tone = last_commit.tone;
                ++color_generation;
                color_committed = 1u;
                reply.value[0] = color_generation;
                reply.value[1] = last_commit.log_type;
                reply.result = FX_OK;
            }
        } else if (op == FX_Z63_VIDEO_COLOR_RESTORE &&
                   request->bytes == 0u) {
            ++restore_calls;
            if (restore_fail) {
                reply.result = FX_IO;
                exchange.reply = reply;
                return;
            }
            color_committed = 0u;
            current_tone = saved_tone;
            ++color_generation;
            reply.value[0] = color_generation;
            reply.result = FX_OK;
        } else if (op == FX_Z63_VIDEO_COLOR_STATUS &&
                   request->bytes == 0u) {
            FxZ63VideoColorStatus status;
            memset(&status, 0, sizeof(status));
            status.generation = color_generation;
            status.flags = color_committed
                ? FX_Z63_VIDEO_COLOR_STATUS_COMMITTED
                : FX_Z63_VIDEO_COLOR_STATUS_ATTACHED;
            if (color_committed && commit_fault == 1u) status.flags = FX_Z63_VIDEO_COLOR_STATUS_ATTACHED;
            if (color_committed && commit_fault == 2u) ++status.generation;
            memcpy(reply.data, &status, sizeof(status));
            reply.bytes = (uint32_t)sizeof(status);
            reply.result = FX_OK;
        } else if (op == FX_Z63_VIDEO_COLOR_UI_VIEW &&
                   request->bytes == sizeof(FxZ63VideoColorView)) {
            memcpy(&published_view, request->data, sizeof(published_view));
            ++published_view_calls;
            reply.result = FX_OK;
        } else if (op == FX_Z63_VIDEO_COLOR_UI_POLL &&
                   request->bytes == 0u) {
            if (ui_command_pending) {
                memcpy(reply.data, &ui_command, sizeof(ui_command));
                reply.bytes = (uint32_t)sizeof(ui_command);
                ui_command_pending = 0u;
                ui_command_consumed = 1u;
                reply.result = FX_OK;
            } else {
                reply.result = FX_EMPTY;
            }
        } else {
            reply.result = FX_ARGUMENT;
        }
        exchange.reply = reply;
        return;
    }
    if (request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_CALL &&
        request->arg[1] == PHOTO_TOKEN) {
        if (request->arg[2] == FX_Z63_VIDEO_PHOTO_LOG_CLEAR &&
            request->bytes == 0u) {
            ++photo_clear_calls;
            last_photo.enable = 0u;
            reply.result = FX_OK;
        } else if (request->arg[2] == FX_Z63_VIDEO_PHOTO_LOG_PUBLISH &&
                   request->bytes == sizeof(FxZ63PhotoLogCache)) {
            memcpy(&last_photo, request->data, sizeof(last_photo));
            ++photo_publish_calls;
            reply.result = last_photo.enable <= 1u && !last_photo.reserved0 &&
                           !last_photo.reserved1 ? FX_OK : FX_ARGUMENT;
        } else {
            reply.result = FX_ARGUMENT;
        }
        exchange.reply = reply;
        return;
    }
    if (request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_CALL &&
        request->arg[1] == DISPLAY_TOKEN) {
        if (request->arg[2] == FX_Z63_VIDEO_LOG_DISPLAY_CONFIG && request->bytes == sizeof(display))
            memcpy(&display, request->data, sizeof(display));
        if (request->arg[2] == FX_Z63_VIDEO_LOG_DISPLAY_CONFIG ||
            request->arg[2] == FX_Z63_VIDEO_LOG_DISPLAY_COMMIT) {
            reply.result = FX_OK;
            exchange.reply = reply;
            return;
        }
        if (request->arg[2] == FX_Z63_VIDEO_LOG_DISPLAY_CLEAR &&
            request->bytes == 0u) {
            ++display_clear_calls;
            reply.result = FX_OK;
        } else {
            reply.result = FX_ARGUMENT;
        }
        exchange.reply = reply;
        return;
    }
    if (request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_CALL &&
        request->arg[1] == GATE_TOKEN) {
        uint32_t op = (uint32_t)request->arg[2];
        if (op == FX_Z63_GATE_LOOKUP && request->bytes == 32u) {
            reply.result = text_eq((const char *)request->data,
                                   "video_color_lut") ? FX_OK : FX_ARGUMENT;
            reply.value[0] = 14u;
        } else if (op == FX_Z63_GATE_GET &&
                   request->bytes == sizeof(FxZ63GateRequest)) {
            FxZ63GateRequest gate;
            memcpy(&gate, request->data, sizeof(gate));
            reply.result = gate.id_code == 14u ? FX_OK : FX_ARGUMENT;
            reply.value[0] = gate_on;
        } else if (op == FX_Z63_GATE_SET &&
                   request->bytes == sizeof(FxZ63GateRequest)) {
            FxZ63GateRequest gate;
            memcpy(&gate, request->data, sizeof(gate));
            ++gate_set_calls;
            reply.result = gate.id_code == 14u && gate.value <= 1u
                ? FX_OK : FX_ARGUMENT;
            if (reply.result == FX_OK)
                gate_on = gate.value;
        } else if (op == FX_Z63_GATE_PERSIST && request->bytes == 0u) {
            ++gate_persist_calls;
            reply.result = FX_OK;
        } else {
            reply.result = FX_ARGUMENT;
        }
        exchange.reply = reply;
        return;
    }
    if (request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_CALL &&
        request->arg[1] == TONE_TOKEN) {
        uint32_t op = (uint32_t)request->arg[2];
        if (request->bytes != sizeof(FxZ63VideoToneRequest)) {
            reply.result = FX_ARGUMENT;
        } else {
            FxZ63VideoToneRequest tone;
            memcpy(&tone, request->data, sizeof(tone));
            if (op == FX_Z63_VIDEO_TONE_GET) {
                if (tone.key == FX_Z63_TONE_KEY_FILE_TYPE) {
                    reply.result = FX_OK;
                    reply_tone_state(&reply, file_type);
                } else if (tone.key == FX_Z63_TONE_KEY_VIEW_ASSIST) {
                    reply.result = FX_OK;
                    reply_tone_state(&reply, native_va);
                } else if (tone.key == FX_Z63_TONE_KEY_TONE_H265 ||
                           tone.key == FX_Z63_TONE_KEY_TONE_PRORES) {
                    reply.result = FX_OK;
                    reply_tone_state(&reply, current_tone);
                } else if (tone.key == 0x06000016u || tone.key == 0x07000593u) {
                    reply.result = FX_OK;
                    reply_tone_state(&reply, 0u);
                } else {
                    reply.result = FX_CAPABILITY;
                }
            } else if (op == FX_Z63_VIDEO_TONE_SET) {
                ++tone_set_calls;
                last_tone_key = tone.key;
                last_tone_set = tone.value;
                if (tone.key == FX_Z63_TONE_KEY_VIEW_ASSIST)
                    native_va = tone.value;
                else if (tone.key == FX_Z63_TONE_KEY_TONE_H265 ||
                         tone.key == FX_Z63_TONE_KEY_TONE_PRORES)
                    current_tone = tone.value;
                ++tone_generation;
                reply.result = FX_OK;
                reply_tone_state(&reply, tone.key == FX_Z63_TONE_KEY_VIEW_ASSIST ?
                                           native_va : current_tone);
            } else {
                reply.result = FX_ARGUMENT;
            }
        }
        exchange.reply = reply;
        return;
    }
    if (request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_CALL &&
        request->arg[1] == CONFIG_TOKEN) {
        if (request->arg[2] == FX_Z63_CARD_CONFIG_WRITE &&
            request->bytes == sizeof(FxZ63CardConfigRecord)) {
            FxZ63CardConfigRecord rec;
            memcpy(&rec, request->data, sizeof(rec));
            ++config_write_calls;
            if (write_failures) {
                --write_failures;
                reply.result = write_fault;
                exchange.reply = reply;
                return;
            }
            memcpy(&last_config_record, &rec, sizeof(rec));
            reply.result = (rec.path == FX_Z63_CARD_CONFIG_PATH_LUT_CFG &&
                            rec.bytes == FX_Z63_CARD_CONFIG_RECORD_BYTES &&
                            rec.step == 0u && rec.rc == 0u)
                ? FX_OK : FX_ARGUMENT;
            if (reply.result == FX_OK) {
                vcl_lut_cfg decoded = {0};
                int legacy = 0;
                if (vcl_lut_cfg_decode(rec.record, FX_Z63_CARD_CONFIG_RECORD_BYTES,
                                       VCL_LOG_LOG3G10, &decoded, &legacy) == 1) {
                    disk_cfg = decoded;
                    cfg_present = 1u;
                    cfg_legacy_v1 = 0u;
                }
            }
        } else {
            reply.result = FX_ARGUMENT;
        }
        exchange.reply = reply;
        return;
    }
    if (request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_CALL &&
        request->arg[1] == FILE_TOKEN) {
        uint32_t op = (uint32_t)request->arg[2];
        if (op == FX_FILE_DIRECTORY_OPEN) {
            ++dir_open_calls;
            if (dir_open_fail == 2u) {
                dir_open_fail = 0u;
                reply.result = FX_BUSY;
                exchange.reply = reply;
                return;
            }
            if (dir_open_fail) {
                reply.result = FX_IO;
                exchange.reply = reply;
                return;
            }
            uint32_t n = request->bytes < sizeof(opened_dir)
                ? request->bytes : (uint32_t)sizeof(opened_dir) - 1u;
            memset(opened_dir, 0, sizeof(opened_dir));
            memcpy(opened_dir, request->data, n);
            dir_entry_index = 0u;
            reply.value[0] = DIR_HANDLE;
            reply.result = FX_OK;
        } else if (op == FX_FILE_DIRECTORY_NEXT) {
            ++dir_next_calls;
            if (request->arg[3] != DIR_HANDLE || request->bytes != 0u) {
                reply.result = FX_STALE;
            } else if (dir_fault == 3u && dir_entry_index == 0u) {
                ++dir_entry_index;
                fill_dir_entry(&reply, "123456789012345678901234567890123456789012345678901234567.cube");
                reply.result = FX_OK;
            } else if (dir_fault == 4u) {
                fill_dir_entry(&reply, "never.cube");
                reply.result = FX_OK;
            } else if (dir_has_red == 4u) {
                reply.result = FX_EMPTY;
                if (dir_entry_index < 14u) {
                    char name[] = "a.cube";
                    name[0] = (char)('a' + dir_entry_index++);
                    fill_dir_entry(&reply, name);
                    reply.result = FX_OK;
                }
            } else if (dir_has_red == 3u) {
                reply.result = FX_EMPTY;
                if (text_eq(opened_dir, "LUTS\\LOG3G10")) {
                    const char *dirs[] = {"02_Creative", "My Empty", "01_Technical", "red.cube"};
                    if (dir_entry_index < 4u) {
                        fill_dir_entry(&reply, dirs[dir_entry_index++]);
                        if (dir_entry_index <= 3u) {
                            FxFileDirectoryEntry entry;
                            memcpy(&entry,reply.data,sizeof(entry));
                            entry.attributes = 0x10u;
                            memcpy(reply.data,&entry,sizeof(entry));
                        }
                        reply.result = FX_OK;
                    }
                } else if (text_eq(opened_dir, "LUTS\\LOG3G10\\01_Technical") && !dir_entry_index++) {
                    fill_dir_entry(&reply,"ipp2_medium_r2_medium.cube"); reply.result = FX_OK;
                } else if (text_eq(opened_dir, "LUTS\\LOG3G10\\02_Creative") && !dir_entry_index++) {
                    fill_dir_entry(&reply,"red_awash_to_rec709_bt1886.cube"); reply.result = FX_OK;
                } else if (text_eq(opened_dir, "LUTS\\SLOG3") && !dir_entry_index++) {
                    fill_dir_entry(&reply,"red.cube"); reply.result = FX_OK;
                }
            } else if (dir_has_red && dir_entry_index++ == 0u) {
                fill_dir_entry(&reply, "red.cube");
                reply.result = FX_OK;
            } else if (dir_has_red == 2u && dir_entry_index == 2u) {
                fill_dir_entry(&reply, "zzz.cube");
                reply.result = FX_OK;
            } else {
                if (dir_fault == 5u) reply.bytes = FX_SERVICE_BYTES + 1u;
                reply.result = dir_fault == 1u ? FX_IO : FX_EMPTY;
            }
        } else if (op == FX_FILE_DIRECTORY_CLOSE) {
            ++dir_close_calls;
            reply.result = request->arg[3] == DIR_HANDLE &&
                           request->bytes == 0u ? (dir_fault == 2u ? FX_CLOSE : FX_OK) : FX_STALE;
        } else if (request->bytes != sizeof(FxFileRequest)) {
            reply.result = FX_ARGUMENT;
        } else {
            FxFileRequest file;
            memcpy(&file, request->data, sizeof(file));
            if (op == FX_FILE_OPEN) {
                ++file_open_calls;
                memcpy(opened_file, file.name, sizeof(opened_file));
                if (text_eq(file.name, "LUT.CFG")) {
                reply.result = cfg_present ? FX_OK : FX_EMPTY;
                    reply.value[0] = cfg_present ? CFG_HANDLE : 0u;
                } else if (text_eq(file.name, "LUTS\\NLOG\\red.cube") ||
                           text_eq(file.name, "LUTS\\LOG3G10\\red.cube") ||
                           text_eq(file.name, "LUTS\\LOG3G10\\02_creative\\red_awash_to_rec709_bt1886.cube") ||
                           text_eq(file.name, "LUTS\\LOG3G10\\01_technical\\ipp2_medium_r2_medium.cube") ||
                           text_eq(file.name, "LUTS\\SLOG3\\red.cube")) {
                    reply.result = lut_present && lut_data_len ? FX_OK : FX_IO;
                    reply.value[0] = reply.result == FX_OK ? LUT_HANDLE : 0u;
                    if (reply.result == FX_OK)
                        lut_pos = 0u;
                } else {
                    reply.result = FX_IO;
                }
            } else if (op == FX_FILE_READ) {
                ++file_read_calls;
                if (file.handle == CFG_HANDLE) {
                    fill_cfg();
                    memcpy(reply.data, exchange.reply.data,
                           exchange.reply.bytes);
                reply.bytes = exchange.reply.bytes - cfg_short;
                    reply.result = FX_OK;
                } else if (file.handle == LUT_HANDLE) {
                    uint32_t left = lut_data_len - lut_pos;
                    uint32_t take = file.bytes < left ? file.bytes : left;
                    if (take > LUT_READ_CHUNK)
                        take = LUT_READ_CHUNK;
                    if (take) {
                        memcpy(reply.data, lut_data + lut_pos, take);
                        if (text_eq(opened_file, "LUTS\\SLOG3\\red.cube")) {
                            for (uint32_t i = 0; i < take; ++i)
                                if (reply.data[i] == '0') reply.data[i] = '1';
                        }
                        lut_pos += take;
                    }
                    reply.bytes = take;
                    reply.result = FX_OK;
                } else {
                    reply.result = FX_STALE;
                }
            } else if (op == FX_FILE_CLOSE) {
                ++file_close_calls;
                reply.result = file.handle == CFG_HANDLE ||
                               file.handle == LUT_HANDLE ? FX_OK : FX_STALE;
            } else {
                reply.result = FX_ARGUMENT;
            }
        }
        exchange.reply = reply;
        return;
    }
    reply.result = FX_ARGUMENT;
    exchange.reply = reply;
}

static int take_request(FxServiceRequest *out)
{
    for (uint32_t attempt = 0u; attempt < 50u; ++attempt) {
        uint32_t previous = exchange.request.sequence;
        api.time_ms += 33u;
        api.event = FX_EVENT_TICK;
        api.event_value = 0u;
        if (switch_while_reading && lut_pos && lut_pos < lut_data_len) {
            api.event = FX_EVENT_ACTION;
            api.event_value = VCL_LOG_SLOG3;
            switch_while_reading = 0u;
        }
        if (fenestra_module_entry(&api.base) != FX_OK) {
            check(0, "module entry returns zero");
            return 0;
        }
        if (exchange.request.sequence != previous) {
            if (out)
                *out = exchange.request;
            respond(&exchange.request);
            return 1;
        }
    }
    return 0;
}

static void drive(uint32_t requests)
{
    for (uint32_t i = 0u; i < requests; ++i)
        if (!take_request(NULL))
            break;
}

static void enqueue_ui(uint32_t op, uint32_t arg)
{
    ui_command = (FxZ63VideoColorCommand){op, arg, 0u, 0u};
    ui_command_pending = 1u;
    ui_command_consumed = 0u;
}

static void deliver_ui(uint32_t op, uint32_t arg)
{
    enqueue_ui(op, arg);
    for (uint32_t i = 0u; i < 40u && !ui_command_consumed; ++i)
        (void)take_request(NULL);
    drive(80u);
}

static int last_curve_is(const uint16_t curve[229])
{
    return curve_stage_calls > 0u &&
           memcmp(last_curve.curve, curve, sizeof(last_curve.curve)) == 0;
}

static void boot_ready(void)
{
    drive(70u);
    check(published_view_calls > 0u,
          "ready plugin publishes a menu view");
    check(published_view.format_type == file_type,
          "published view tracks the active file type");
}

static void test_cfg_recovery(void)
{
    for (unsigned mode = 0u; mode < 3u; ++mode) {
        reset_module();
        gate_on = app_ready = cfg_present = 1u;
        current_tone = saved_tone = VCL_LOG_TONE_NLOG;
        disk_cfg.route = VCL_VA_MODE_OFF;
        disk_cfg.flags = VCL_LOG_SLOG3 << VCL_CFG_LOG_SHIFT;
        uint32_t op = mode == 0u ? FX_FILE_OPEN : FX_FILE_READ;
        uint32_t attempts = 0u;
        uint64_t last = 0u;
        int spaced = 1;
        for (unsigned i = 0u; i < 1600u; ++i) {
            FxServiceRequest q;
            if (!take_request(&q)) break;
            if (q.arg[1] != FILE_TOKEN || q.arg[2] != op || !text_eq(opened_file, "LUT.CFG"))
                continue;
            if (attempts && attempts <= 5u && api.time_ms - last < (1000u << (attempts - 1u)))
                spaced = 0;
            last = api.time_ms;
            if (++attempts > 1u && mode != 2u) continue;
            exchange.reply.result = FX_IO;
            exchange.reply.bytes = 0u;
            exchange.reply.value[0] = 0u;
        }
        if (mode == 2u) {
            check(attempts == 6u && file_close_calls == 6u && spaced &&
                  (int32_t)published_view.lut_error == VCL_LUT3D_ERR_IO &&
                  !config_write_calls, "persistent config read failure stops after five delayed retries");
            deliver_ui(FX_Z63_VIDEO_COLOR_UI_REFRESH, 0u);
            drive(200u);
        } else {
            check(attempts == 2u && spaced && file_close_calls == 1u + mode,
                  "transient config open/read failure backs off and closes each opened handle");
        }
        check(!config_write_calls && !published_view.lut_error &&
              published_view.curve_type == VCL_LOG_SLOG3 && last_curve_is(vcl_slog3_curve),
              "recover the saved curve after card IO without writing defaults");
    }
}

static void test_catalog_handoff(void)
{
    for (unsigned sw = 0u; sw < 2u; ++sw) {
        reset_module();
        gate_on = app_ready = cfg_present = 1u;
        disk_cfg.route = VCL_VA_MODE_OFF;
        dir_has_red = 2u;
        drive(120u);
        dir_has_red = 4u;
        enqueue_ui(sw ? FX_Z63_VIDEO_COLOR_UI_SELECT_LOG : FX_Z63_VIDEO_COLOR_UI_SCAN, sw);
        for (unsigned i = 0u; i < 100u && dir_open_calls < 2u; ++i) (void)take_request(NULL);
        check(dir_open_calls == 2u && text_eq(published_view.page_names[1], sw ? "" : "zzz.cube") &&
              menu.last_list.total == 3u && fake_menu_press(&menu, "videocol.file", 2u),
              "queue the old row while a fresh catalog is being scanned");
        drive(300u);
        check(!menu.press_ready && config_write_calls == sw && !disk_cfg.names[sw][0] &&
              menu.last_list.total == 15u && !menu.last_list.selected,
              "a row from the previous catalog cannot select a replacement file");
        check(fake_menu_press(&menu, "videocol.file", 2u), "pick the newly published row");
        drive(300u);
        check(config_write_calls == sw + 1u && text_eq(disk_cfg.names[sw], "b.cube") &&
              menu.last_list.selected == 2u, "the same row works after publication");
    }
}

static void test_unsaved_cfg(void)
{
    reset_module();
    gate_on = app_ready = cfg_present = 1u;
    disk_cfg.route = VCL_VA_MODE_OFF;
    dir_has_red = 2u;
    drive(120u);
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LOG, VCL_LOG_SLOG3);
    write_fault = FX_IO;
    write_failures = 1u;
    enqueue_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LUT, 1u);
    for (unsigned i = 0u; i < 120u && config_write_calls < 2u; ++i) (void)take_request(NULL);
    check(config_write_calls == 2u && !disk_cfg.names[1][0], "fail the first LUT name write");
    file_type = VCL_LOG_FILE_PRORES;
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_REFRESH, 0u);
    drive(300u);
    file_type = VCL_LOG_FILE_H265_10;
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LOG, VCL_LOG_SLOG3);
    check(config_write_calls == 3u && text_eq(disk_cfg.names[1], "zzz.cube") &&
          published_view.lut_file_idx == 1u && !published_view.lut_error,
          "the pending LUT name survives a format refresh during save backoff");
    write_failures = 99u;
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LOG, VCL_LOG_LOG3G10);
    drive(1500u);
    uint32_t commits = commit_calls;
    check(config_write_calls == 9u && (int32_t)published_view.lut_error == VCL_LUT3D_ERR_SAVE,
          "save attempts are bounded until the user reselects the curve");
    write_failures = 0u;
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LOG, VCL_LOG_LOG3G10);
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LOG, VCL_LOG_LOG3G10);
    check(config_write_calls == 10u && !published_view.lut_error && commits == commit_calls &&
          (disk_cfg.flags >> VCL_CFG_LOG_SHIFT) == VCL_LOG_LOG3G10 &&
          text_eq(disk_cfg.names[1], "zzz.cube"),
          "reselecting the active curve recovers the save once without applying it again");
}

int main(void)
{
    test_cfg_recovery();
    test_catalog_handoff();
    test_unsaved_cfg();
    reset_module();
    drive(8u);
    check(file_open_calls == 0u && dir_open_calls == 0u &&
          config_write_calls == 0u && tone_set_calls == 0u &&
          curve_stage_calls == 0u && commit_calls == 0u,
          "pre-APP_READY performs no card, tone, curve or commit call");

    app_ready = 1u;
    drive(40u);
    check(gate_on == 0u && !(published_view.flags & FX_Z63_VIDEO_COLOR_VIEW_ACTIVE),
          "default-off publishes an inactive view");
    check(dir_open_calls == 1u && text_eq(opened_dir, "LUTS\\NLOG") && file_open_calls == 0u &&
          config_write_calls == 0u && tone_set_calls == 0u &&
          photo_publish_calls == 0u &&
          curve_stage_calls == 0u && commit_calls == 0u,
          "default-off only lists N-Log after APP_READY and never loads a file");
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LOG, VCL_LOG_SLOG3);
    check(curve_stage_calls == 0u && commit_calls == 0u,
          "gate-off ignores a Log selection command");
    check(!fake_menu_handle(&menu, "videocol.route"), "no route row");
    drive(100u);
    check(!menu.press_ready && !gate_set_calls && !config_write_calls,
          "invalid route cannot turn on the plugin");
    check(fake_menu_press(&menu, "videocol.file", 1u), "file row");
    drive(100u);
    check(!menu.press_ready && !gate_set_calls && !config_write_calls,
          "an empty list has no first file and cannot enable the plugin");
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LOG, VCL_LOG_SLOG3);
    drive(120u);
    check(published_view.log_type == VCL_LOG_NLOG && !color_committed && !commit_calls,
          "gate-off ignores Log selection");
    gate_on = 1u;
    drive(120u);
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LOG, VCL_LOG_SLOG3);
    drive(120u);
    check(gate_on && published_view.log_type == VCL_LOG_SLOG3 && color_committed,
          "0x117 UI_SELECT_LOG applies the selected Log");

    reset_module();
    gate_on = 1u;
    app_ready = 1u;
    file_type = VCL_LOG_FILE_H265_10;
    current_tone = VCL_LOG_TONE_SDR;
    saved_tone = VCL_LOG_TONE_SDR;
    boot_ready();
    check((published_view.flags & FX_Z63_VIDEO_COLOR_VIEW_ACTIVE) != 0u &&
          published_view.log_type == VCL_LOG_NLOG &&
          published_view.supported_logs == 0x7u,
          "H.265 10-bit exposes N-Log, S-Log3 and Log3G10");

    deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LOG, VCL_LOG_SLOG3);
    check(last_curve.type == VCL_LOG_SLOG3 &&
          last_curve.curve_kind == FX_Z63_VIDEO_COLOR_CURVE_CUSTOM &&
          last_curve_is(vcl_slog3_curve),
          "S-Log3 stages the built-in 229-point curve unchanged");
    check(commit_calls == 1u && last_commit.log_type == VCL_LOG_SLOG3 &&
          last_commit.tone == FX_Z63_VIDEO_COLOR_TONE_LOG &&
          current_tone == VCL_LOG_TONE_NLOG,
          "S-Log3 commits through the N-Log tone-2 carrier");
    check(text_eq(opened_dir, "LUTS\\SLOG3") &&
          dir_close_calls >= 1u &&
          (int32_t)published_view.lut_error == 0 &&
          published_view.lut_selected == 0u &&
          published_view.lut_file_idx == VCL_LUT3D_FILE_OFF &&
          published_view.lut_active == 0u,
          "empty S-Log3 LUT folder is normal while built-in Log stays active");
    check(va_stage_calls == 1u && tone_set_calls == 0u &&
          last_va_record.log_type == VCL_LOG_SLOG3 &&
          published_view.va_active == 1u &&
          published_view.curve_active == 1u &&
          published_view.curve_type == VCL_LOG_SLOG3,
          "S-Log3 uses built-in preview without changing native settings");

    check(display.selected == VCL_LOG_SLOG3 && text_eq((const char *)display.label[0], "N-Log") &&
          text_eq((const char *)display.label[1], "S-Log3"),
          "ProRes retains N-Log while H.265 shows S-Log3");
    uint32_t curves_before = curve_stage_calls;
    uint32_t commits_before = commit_calls;
    file_type = VCL_LOG_FILE_PRORES;
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_REFRESH, 0u);
    check(published_view.format_type == VCL_LOG_FILE_PRORES &&
          published_view.supported_logs == 0x7u &&
          published_view.log_type == VCL_LOG_NLOG &&
          published_view.curve_active == 0u && published_view.lut_error == 0u,
          "ProRes keeps all three rows visible and falls back to stock N-Log");
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LOG, VCL_LOG_LOG3G10);
    check(curve_stage_calls == curves_before && commit_calls == commits_before,
          "unsupported ProRes Log selection is refused without recording SDR");

    reset_module();
    gate_on = app_ready = reject_attach = 1u;
    file_type = VCL_LOG_FILE_H265_10;
    native_va = VCL_VA_OFF;
    boot_ready();
    uint32_t previous_poll = m3_polls;
    for (unsigned i = 0; i < 50 && m3_polls == previous_poll; ++i)
        drive(1u);
    pending_mutex = FX_Z63_M3_TONE_HV_SLOG3;
    drive(6u);
    check(!pending_mutex, "native Log selection is polled within six idle exchanges");
    drive(94u);
    check(log_handles[0] && !pending_mutex && last_curve_is(vcl_slog3_curve) &&
          last_va_record.log_type == VCL_LOG_SLOG3 && native_va == VCL_VA_OFF &&
          !published_view.va_active && display.selected == VCL_LOG_SLOG3,
          "native Log selection survives missing subpage and respects disabled View Assist");
    pending_mutex = 1u;
    drive(50u);
    check(!pending_mutex && display.selected == VCL_LOG_SLOG3,
          "a non-Log stock event must not trigger a spurious N-Log selection");
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_REFRESH, 0u);
    check(published_view.log_type == VCL_LOG_SLOG3, "parent retains S-Log3 after refresh");
    pending_mutex = FX_Z63_M3_TONE_HV_LOG3G10;
    drive(100u);
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_REFRESH, 0u);
    check(log_handles[1] && !pending_mutex && last_curve_is(vcl_log3g10_curve) &&
          published_view.log_type == VCL_LOG_LOG3G10 && display.selected == VCL_LOG_LOG3G10,
          "parent retains selected Log3G10 after refresh");
    pending_mutex = FX_Z63_M3_ROW_H265_NLOG;
    drive(100u);
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_REFRESH, 0u);
    check(!pending_mutex && published_view.log_type == VCL_LOG_NLOG && gate_on,
          "stock N-Log clears the custom selection and keeps the gate on");

    reset_module();
    gate_on = 1u;
    app_ready = 1u;
    file_type = VCL_LOG_FILE_H265_10;
    current_tone = VCL_LOG_TONE_SDR;
    saved_tone = VCL_LOG_TONE_SDR;
    cfg_present = 1u;
    cfg_legacy_v1 = 1u;
    lut_present = 1u;
    dir_has_red = 1u;
    make_zero_cube();
    memcpy(disk_cfg.names[VCL_LOG_LOG3G10], "red.cube", 9u);
    boot_ready();
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LOG, VCL_LOG_LOG3G10);
    check(text_eq(opened_dir, "LUTS\\LOG3G10") &&
          text_eq(opened_file, "LUTS\\LOG3G10\\red.cube") &&
          file_open_calls >= 2u && file_read_calls > 1u,
          "Log3G10 scans its own folder and streams the selected cube");
    check(config_write_calls >= 1u &&
          last_config_record.path == FX_Z63_CARD_CONFIG_PATH_LUT_CFG &&
          last_config_record.bytes == FX_Z63_CARD_CONFIG_RECORD_BYTES,
          "legacy config is migrated through camera.card.config");
    check(last_curve.type == VCL_LOG_LOG3G10 &&
          last_curve_is(vcl_log3g10_curve) &&
          va_stage_calls >= 1u &&
          last_va_record.log_type == VCL_LOG_LOG3G10 &&
          published_view.lut_active == 1u &&
          published_view.lut_size == 17u &&
          text_eq(published_view.file_name, "red.cube"),
          "Log3G10 keeps the pure recording curve and single View Assist record");
    check(display.selected == VCL_LOG_LOG3G10 && text_eq((const char *)display.label[0], "N-Log") &&
          text_eq((const char *)display.label[1], "Log3G10"),
          "display service receives Log3G10 with custom LUT");
    check(published_view.lut_route == VCL_VA_MODE_MONITOR &&
          published_view.lut_strength == VCL_LUT3D_STRENGTH_100 &&
          published_view.lut_kind_mask == 7u && published_view.va_active,
          "legacy config yields passthrough on all three Logs and preview only");
    curves_before = curve_stage_calls;
    uint32_t va_before = va_stage_calls, writes_before = config_write_calls;
    for (uint32_t route = 0; route < 4u; ++route) {
        deliver_ui(FX_Z63_VIDEO_COLOR_UI_ROUTE, route);
        check(last_curve_is(vcl_log3g10_curve) && published_view.lut_route == VCL_VA_MODE_MONITOR &&
              va_before == va_stage_calls && curves_before == curve_stage_calls,
              "old route commands cannot burn or disable restore preview");
    }
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_STRENGTH, VCL_LUT3D_STRENGTH_50);
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_KIND, 0u);
    check(config_write_calls == writes_before && published_view.lut_kind_mask == 7u &&
          published_view.lut_strength == VCL_LUT3D_STRENGTH_100, "legacy controls ignored");

    writes_before = config_write_calls;
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LUT, VCL_LUT3D_OFF);
    check(published_view.lut_selected == 0u &&
          published_view.lut_file_idx == VCL_LUT3D_FILE_OFF,
          "Auto clears the selected custom cube");
    check(config_write_calls == writes_before + 1u &&
          disk_cfg.names[VCL_LOG_LOG3G10][0] == '\0' &&
          disk_cfg.strength == VCL_LUT3D_STRENGTH_100,
          "Auto is saved to LUT.CFG");


    uint32_t restores_before = restore_calls;
    gate_on = 0u;
    drive(100u);
    check(restore_calls > restores_before &&
          photo_clear_calls >= 1u && display_clear_calls >= 1u &&
          published_view.log_type == VCL_LOG_NLOG &&
          published_view.curve_active == 0u &&
          (published_view.flags & FX_Z63_VIDEO_COLOR_VIEW_ACTIVE) == 0u,
          "external gate-off restores color caches and publishes stock state");

    reset_module();
    gate_on = 1u;
    app_ready = 1u;
    file_type = VCL_LOG_FILE_H265_10;
    boot_ready();
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LOG, VCL_LOG_SLOG3);
    restores_before = restore_calls;
    /* The worker can clear a just-dispatched reply on the first STOP. */
    memset(&exchange.reply, 0, sizeof(exchange.reply));
    api.event = FX_EVENT_STOP;
    api.event_value = 0u;
    {
        uint32_t previous = exchange.request.sequence;
        (void)fenestra_module_entry(&api.base);
        if (exchange.request.sequence != previous)
            respond(&exchange.request);
    }
    drive(60u);
    check(restore_calls > restores_before &&
          photo_clear_calls >= 1u && display_clear_calls >= 1u,
          "STOP restores color, photo Log and Log display caches");

    reset_module();
    gate_on = 1u;
    app_ready = 1u;
    file_type = VCL_LOG_FILE_H265_10;
    boot_ready();
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LOG, VCL_LOG_SLOG3);
    restore_fail = 1u;
    photo_clear_calls = 0u;
    display_clear_calls = 0u;
    restores_before = restore_calls;
    gate_on = 0u;
    /* The gate is polled every few steps, so allow one full poll cycle. */
    drive(60u);
    check(restore_calls > restores_before &&
          photo_clear_calls == 0u && display_clear_calls == 0u,
          "failed color restore blocks photo and display cleanup");
    restore_fail = 0u;
    drive(120u);
    check(photo_clear_calls >= 1u && display_clear_calls >= 1u &&
          (int32_t)published_view.log_error == -7 &&
          !(published_view.flags & FX_Z63_VIDEO_COLOR_VIEW_ACTIVE),
          "cleanup finishes only after restore and retains the DIAG error");

    reset_module();
    gate_on = 1u;
    app_ready = 1u;
    file_type = VCL_LOG_FILE_H265_10;
    dir_open_fail = 1u;
    boot_ready();
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LOG, VCL_LOG_LOG3G10);
    check((int32_t)published_view.lut_error == VCL_LUT3D_ERR_IO &&
          published_view.lut_selected == 0u &&
          published_view.lut_active == 0u &&
          published_view.curve_active == 1u &&
          published_view.curve_type == VCL_LOG_LOG3G10,
          "unreadable LUT folder keeps the IO error and built-in Log");

    reset_module();
    gate_on = app_ready = 1u;
    dir_has_red = 4u;
    list_reject_tail = 1u;
    drive(500u);
    check(list_reject_tail == 3u && menu.last_list.total == 15u &&
          menu.last_list.offset == FX_Z63_MENU2_LIST_CHUNK,
          "a rejected list tail restarts at offset zero before re-publishing");

    reset_module();
    gate_on = app_ready = dir_has_red = 1u;
    dir_open_fail = 2u;
    drive(400u);
    check(dir_open_calls == 2u && dir_close_calls == 1u && menu.last_list.total == 2u,
          "one busy directory open does not leave an empty LUT list");

    for (uint32_t fault = 1u; fault <= 5u; ++fault) {
        reset_module();
        gate_on = app_ready = dir_has_red = 1u;
        dir_fault = fault;
        drive(1200u);
        check(dir_open_calls == dir_close_calls && dir_next_calls <= 257u &&
              dir_open_calls == (fault == 3u || fault == 4u ? 1u : fault == 2u ? 2u : 6u),
              "directory retries stop, close each handle once and respect the entry limit");
        check(!published_view.lut_file_count && !published_view.lut_selected &&
              !!(published_view.flags & FX_Z63_VIDEO_COLOR_VIEW_SCAN_DONE) == (fault == 3u),
              "only a completed scan can publish a usable list");
        deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LUT, 0u);
        check(!config_write_calls, "failed scan does not leave a selectable cache");
        dir_fault = 0u;
        deliver_ui(FX_Z63_VIDEO_COLOR_UI_SCAN, VCL_LOG_NLOG);
        check(published_view.lut_file_count == 1u && !published_view.lut_error,
              "explicit scan recovers after retry exhaustion");
    }
    reset_module();
    gate_on = app_ready = 1u;
    dir_has_red = 2u;
    drive(120u);
    dir_has_red = dir_fault = 1u;
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_SCAN, VCL_LOG_NLOG);
    check(published_view.lut_file_count == 2u && menu.last_list.total == 3u &&
          text_eq(published_view.page_names[1], "zzz.cube"),
          "failed rescan retains the last complete list");
    dir_fault = 0u;
    drive(600u);
    check(published_view.lut_file_count == 1u && !published_view.lut_error &&
          menu.last_list.total == 2u, "successful retry atomically replaces the list");

    for (uint32_t i = 0u; i < 3u; ++i) {
        reset_module();
        gate_on = app_ready = cfg_present = 1u;
        disk_cfg.route = VCL_VA_MODE_OFF;
        drive(100u);
        write_fault = i == 0u ? FX_BUSY : i == 1u ? FX_INTERRUPTED : FX_IO;
        write_failures = 1u;
        deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LOG, VCL_LOG_SLOG3);
        drive(600u);
        check(config_write_calls == 2u && !published_view.lut_error &&
              (disk_cfg.flags >> VCL_CFG_LOG_SHIFT) == VCL_LOG_SLOG3 &&
              published_view.curve_type == VCL_LOG_SLOG3, "retry a transient settings write failure");
    }
    reset_module();
    gate_on = app_ready = cfg_present = 1u;
    disk_cfg.route = VCL_VA_MODE_OFF;
    drive(100u);
    write_fault = FX_IO;
    write_failures = 99u;
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LOG, VCL_LOG_SLOG3);
    drive(1200u);
    check(config_write_calls == 6u && (int32_t)published_view.lut_error == VCL_LUT3D_ERR_SAVE &&
          (disk_cfg.flags >> VCL_CFG_LOG_SHIFT) == VCL_LOG_NLOG &&
          published_view.curve_type == VCL_LOG_SLOG3, "persistent save failure is bounded and visible");
    write_failures = 0u;
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_SAVE, 0u);
    check(config_write_calls == 7u && !published_view.lut_error &&
          (disk_cfg.flags >> VCL_CFG_LOG_SHIFT) == VCL_LOG_SLOG3,
          "manual save retries the unsaved choice after exhaustion");
    for (uint32_t fault = 1u; fault <= 2u; ++fault) {
        reset_module();
        gate_on = app_ready = 1u;
        file_type = VCL_LOG_FILE_H265_10;
        commit_fault = fault;
        boot_ready();
        deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LOG, VCL_LOG_SLOG3);
        check(commit_calls == 1u && restore_calls && !color_committed &&
              !published_view.curve_active && !photo_publish_calls && !config_write_calls,
              "missing commit flag or stale generation restores stock before publication");
    }

    for (uint32_t lt = VCL_LOG_SLOG3; lt <= VCL_LOG_LOG3G10; ++lt) {
        reset_module();
        gate_on = app_ready = cfg_present = 1u;
        disk_cfg.route = VCL_VA_MODE_OFF;
        memcpy(disk_cfg.names[VCL_LOG_NLOG], "keep.cube", 10u);
        drive(100u);
        deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LOG, lt);
        check(config_write_calls == 1u && (disk_cfg.flags >> VCL_CFG_LOG_SHIFT) == lt &&
              text_eq(disk_cfg.names[VCL_LOG_NLOG], "keep.cube"), "save verified curve without losing LUT settings");
        vcl_lut_cfg persisted = disk_cfg;
        for (uint32_t mode = 0u; mode < 4u; ++mode) {
            reset_module();
            gate_on = app_ready = cfg_present = 1u;
            disk_cfg = persisted;
            if (mode == 2u) file_type = VCL_LOG_FILE_PRORES;
            current_tone = saved_tone = mode < 2u ? mode : VCL_LOG_TONE_NLOG;
            drive(300u);
            if (mode < 3u) {
                check(!curve_stage_calls && !config_write_calls && !commit_calls &&
                      current_tone == (mode < 2u ? mode : VCL_LOG_TONE_NLOG),
                      "saved curve leaves SDR, HLG and ProRes alone");
            } else {
                check(!config_write_calls && published_view.log_type == lt &&
                      published_view.curve_active && !published_view.lut_active && display.selected == lt,
                      "cold boot restores curve and badge with preview disabled");
                deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LOG, VCL_LOG_NLOG);
                check(config_write_calls == 1u && (disk_cfg.flags >> VCL_CFG_LOG_SHIFT) == 0u,
                      "returning to stock N-Log clears saved custom curve");
            }
        }
    }

    /* Exercise actual list events including an unreadable second entry. */
    reset_module();
    gate_on = app_ready = lut_present = 1u;
    dir_has_red = 2u;
    file_type = VCL_LOG_FILE_H265_10;
    make_zero_cube();
    boot_ready();
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LOG, VCL_LOG_LOG3G10);
    drive(200u);
    check(menu.last_list.total == 3u && !menu.last_list.selected &&
          fake_menu_press(&menu, "videocol.file", 1u), "choose first restoration file");
    drive(500u);
    check(menu.last_list.selected == 1u && menu.last_list.labels[1][0] == 'r' &&
          published_view.lut_active && text_eq(published_view.file_name, "red.cube") &&
          text_eq(disk_cfg.names[VCL_LOG_LOG3G10], "red.cube") && last_curve_is(vcl_log3g10_curve),
          "checkmark, published name, saved name and pure Log agree");
    check(fake_menu_press(&menu, "videocol.auto", 0u), "disable preview with custom file");
    drive(400u);
    check(!published_view.lut_active && native_va == VCL_VA_OFF && disk_cfg.route == VCL_VA_MODE_OFF &&
          text_eq(disk_cfg.names[VCL_LOG_LOG3G10], "red.cube") && last_curve_is(vcl_log3g10_curve),
          "preview off preserves the custom name and Log curve");
    check(fake_menu_press(&menu, "videocol.auto", 1u), "reenable preview");
    drive(400u);
    check(published_view.lut_active && menu.last_list.selected == 1u &&
          disk_cfg.route == VCL_VA_MODE_MONITOR && last_curve_is(vcl_log3g10_curve),
          "reenabling restores the selected custom preview only");
    writes_before = config_write_calls;
    check(fake_menu_press(&menu, "videocol.file", 2u), "choose missing file");
    drive(500u);
    check(config_write_calls == writes_before && menu.last_list.selected == 1u &&
          published_view.lut_active && text_eq(published_view.file_name, "red.cube") &&
          text_eq(disk_cfg.names[VCL_LOG_LOG3G10], "red.cube"), "failed pick restores preview and previous check without saving");
    check(fake_menu_press(&menu, "videocol.file", 0u), "select auto");
    drive(300u);
    check(!menu.last_list.selected && !published_view.lut_active && !disk_cfg.names[VCL_LOG_LOG3G10][0],
          "auto clears custom override when the bundled file is absent");

    reset_module();
    gate_on = app_ready = lut_present = 1u;
    dir_has_red = 3u;
    make_zero_cube();
    boot_ready();
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LOG, VCL_LOG_LOG3G10);
    drive(240u);
    writes_before = config_write_calls;
    check(menu.last_list.total == 3u && !menu.last_list.selected &&
          menu.look_list.total == 2u && !menu.look_list.selected &&
          config_write_calls == writes_before &&
          fake_menu_press(&menu, "videocol.look", 1u), "pick a creative LUT directly");
    drive(500u);
    check(menu.last_list.selected == 3u && menu.look_list.selected == 1u && published_view.lut_active &&
          text_eq(disk_cfg.names[VCL_LOG_LOG3G10], "02_creative\\red_awash_to_rec709_bt1886.cube") &&
          last_curve_is(vcl_log3g10_curve), "RED look persists by filename without touching Log");
    vcl_lut_cfg nested_saved = disk_cfg;
    reset_module();
    gate_on = app_ready = lut_present = cfg_present = 1u;
    current_tone = saved_tone = VCL_LOG_TONE_NLOG;
    dir_has_red = 3u;
    disk_cfg = nested_saved;
    make_zero_cube();
    drive(1100u);
    check(menu.last_list.selected == 3u && menu.look_list.selected == 1u && published_view.va_active &&
          text_eq(published_view.file_name,"02_creative\\red_awash_to_rec709_bt1886.cube") &&
          !config_write_calls,"cold start restores nested file and folder without rewriting");
    check(menu.last_list.total == 4u && fake_menu_press(&menu, "videocol.file", 2u),
          "root file is selectable from the same list");
    drive(500u);
    check(menu.last_list.total == 3u && menu.last_list.selected == 2u && !menu.look_list.selected &&
          text_eq(disk_cfg.names[VCL_LOG_LOG3G10], "red.cube"), "custom file remaps to original scan");
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LOG, VCL_LOG_SLOG3);
    drive(200u);
    check(menu.last_list.total == 2u, "S-Log3 always shows its original unfiltered list");
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LOG, VCL_LOG_LOG3G10);
    drive(500u);
    check(menu.last_list.total == 3u && menu.last_list.selected == 2u && !menu.look_list.selected &&
          text_eq(published_view.file_name, "red.cube"), "RED returns to the selected file");

    /* Two distinct files can share a basename across Log folders. */
    reset_module();
    gate_on = app_ready = cfg_present = lut_present = dir_has_red = 1u;
    file_type = VCL_LOG_FILE_H265_10;
    make_zero_cube();
    memcpy(disk_cfg.names[VCL_LOG_LOG3G10], "red.cube", 9u);
    memcpy(disk_cfg.names[VCL_LOG_SLOG3], "red.cube", 9u);
    disk_cfg.route = VCL_VA_MODE_MONITOR;
    boot_ready();
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LOG, VCL_LOG_LOG3G10);
    check(published_view.lut_active && last_va_record.log_type == VCL_LOG_LOG3G10,
          "first Log loads its cube");
    uint32_t warm = file_open_calls;
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LOG, VCL_LOG_SLOG3);
    check(published_view.lut_active && last_va_record.log_type == VCL_LOG_SLOG3 &&
          last_curve_is(vcl_slog3_curve) && file_open_calls == warm + 1u, "same filename in other folder loads separately without rereading config");
    warm = file_open_calls;
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LOG, VCL_LOG_LOG3G10);
    check(published_view.lut_active && last_va_record.log_type == VCL_LOG_LOG3G10 &&
          last_curve_is(vcl_log3g10_curve) && file_open_calls == warm,
          "warm switch reuses the correct LUT and configuration");
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_STRENGTH, VCL_LUT3D_STRENGTH_50);
    check(last_curve_is(vcl_log3g10_curve),
          "legacy strength cannot alter cached Log curve");
    warm = file_open_calls;
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_BOOT, 0u);
    check(file_open_calls >= warm + 2u && published_view.lut_active,
          "new boot reloads both configuration and same-name LUT");

    reset_module();
    gate_on = app_ready = cfg_present = lut_present = dir_has_red = 1u;
    make_zero_cube();
    memcpy(disk_cfg.names[VCL_LOG_LOG3G10], "red.cube", 9u);
    memcpy(disk_cfg.names[VCL_LOG_SLOG3], "red.cube", 9u);
    boot_ready();
    switch_while_reading = 1u;
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LOG, VCL_LOG_LOG3G10);
    drive(160u);
    check(!switch_while_reading && published_view.lut_active &&
          last_va_record.log_type == VCL_LOG_SLOG3 && last_curve_is(vcl_slog3_curve),
          "action mid-read cannot bind the previous folder's cube to S-Log3");

    reset_module();
    gate_on = app_ready = cfg_present = 1u;
    current_tone = saved_tone = VCL_LOG_TONE_NLOG;
    native_va = VCL_VA_ON;
    disk_cfg.route = VCL_VA_MODE_OFF;
    drive(900u);
    check(!native_va && !published_view.lut_active && current_tone == VCL_LOG_TONE_NLOG,
          "saved preview Off suppresses native assist on N-Log startup");
    gate_on = 0u;
    drive(120u);
    check(native_va == VCL_VA_ON, "leaving N-Log override restores initial native assist");

    /* Legacy controls must not re-enable photo or burn. */
    reset_module();
    gate_on = app_ready = cfg_present = lut_present = dir_has_red = 1u;
    make_zero_cube();
    disk_cfg.flags = 8u;
    disk_cfg.route = VCL_VA_MODE_MONITOR;
    memcpy(disk_cfg.names[VCL_LOG_LOG3G10], "red.cube", 9u);
    native_va = VCL_VA_OFF;
    boot_ready();
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LOG, VCL_LOG_LOG3G10);
    for (uint32_t route = 0u; route < 4u; ++route) {
        deliver_ui(FX_Z63_VIDEO_COLOR_UI_PHOTO_LOG, 1u);
        deliver_ui(FX_Z63_VIDEO_COLOR_UI_ROUTE, route);
        check(!last_photo.enable && !published_view.lut_photo_log &&
              published_view.lut_active && last_curve_is(vcl_log3g10_curve) &&
              published_view.lut_route == VCL_VA_MODE_MONITOR && native_va == VCL_VA_ON,
              "old photo and recording options cannot override monitor only");
    }
    gate_on = 0u;
    drive(120u);
    check(native_va == VCL_VA_OFF, "disable restores View Assist");

    reset_module();
    gate_on = app_ready = cfg_present = cfg_short = 1u;
    memcpy(disk_cfg.names[VCL_LOG_SLOG3], "keep.cube", 10u);
    boot_ready();
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_STRENGTH, VCL_LUT3D_STRENGTH_75);
    check(!config_write_calls && file_close_calls > 0u &&
          text_eq(disk_cfg.names[VCL_LOG_SLOG3], "keep.cube"),
          "a short config read cannot authorize overwriting the other Log choices");

    reset_module();
    gate_on = 1u;
    app_ready = 1u;
    cfg_present = 1u;
    dir_has_red = 1u;
    lut_present = 1u;
    make_zero_cube();
    memcpy(disk_cfg.names[VCL_LOG_NLOG], "a_longer_name.cube", 19u);
    boot_ready();
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LUT, 0u);
    check(config_write_calls == 1u &&
          text_eq(disk_cfg.names[VCL_LOG_NLOG], "red.cube"),
          "a shorter file name replaces a longer one in LUT.CFG");
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LUT, UINT32_MAX);
    check(config_write_calls == 1u && text_eq(disk_cfg.names[VCL_LOG_NLOG], "red.cube"),
          "invalid UI slot is not the explicit Off choice");

    /* N-RAW has no Log mode, so no apply cycle runs. The menu still shows what
     * LUT.CFG holds, and a choice is kept without losing the rest of it. */
    reset_module();
    gate_on = 1u;
    app_ready = 1u;
    file_type = 9u; /* no Log tone item */
    cfg_present = 1u;
    disk_cfg.strength = VCL_LUT3D_STRENGTH_50;
    memcpy(disk_cfg.names[VCL_LOG_SLOG3], "keep.cube", 10u);
    boot_ready();
    check(published_view.lut_strength == VCL_LUT3D_STRENGTH_100 &&
          !published_view.lut_photo_log && !config_write_calls, "N-RAW normalizes old config in RAM");
    deliver_ui(FX_Z63_VIDEO_COLOR_UI_PHOTO_LOG, 1u);
    check(!published_view.lut_photo_log && !curve_stage_calls && !commit_calls &&
          !config_write_calls && text_eq(disk_cfg.names[VCL_LOG_SLOG3], "keep.cube"),
          "N-RAW leaves the config and photo route untouched");

    /* The file row is up before the services are: a choice made that early
     * waits for LUT.CFG and must not replace the rest of it. */
    reset_module();
    gate_on = 1u;
    app_ready = 1u;
    photo_late = 1u;
    file_type = VCL_LOG_FILE_H265_10;
    cfg_present = 1u;
    disk_cfg.strength = VCL_LUT3D_STRENGTH_50;
    memcpy(disk_cfg.names[VCL_LOG_NLOG], "gone.cube", 10u);
    memcpy(disk_cfg.names[VCL_LOG_SLOG3], "keep.cube", 10u);
    drive(60u);
    check(fake_menu_press(&menu, "videocol.file", 0u),
          "file row is there while a service is late");
    drive(60u);
    check(config_write_calls == 0u && !menu.press_ready,
          "an early file choice is taken but not saved yet");
    photo_late = 0u;
    drive(200u);
    check(config_write_calls >= 1u &&
          disk_cfg.names[VCL_LOG_NLOG][0] == '\0' &&
          disk_cfg.strength == VCL_LUT3D_STRENGTH_100 &&
          text_eq(disk_cfg.names[VCL_LOG_SLOG3], "keep.cube"),
          "an early file choice is saved, the rest of LUT.CFG is kept");

    /* Switched off, the row changes nothing and shows the kept choice again. */
    gate_on = 0u;
    drive(100u);
    {
        uint32_t va_h = fake_menu_handle(&menu, "videocol.va");
        uint32_t lut_h = fake_menu_handle(&menu, "videocol.lut");
        check(!va_h,
              "videocol.va hides when the switch is off");
        check(lut_h && fake_menu_row(&menu, lut_h)->visible == 0u,
              "videocol.lut stays hidden when v3 succeeded and switch is off");
        uint32_t writes = config_write_calls, lists = menu.list_sets;
        check(fake_menu_press(&menu, "videocol.file", 1u),
              "file row is there while the switch is off");
        drive(100u);
        gate_on = 1u;
        drive(200u);
        check(!fake_menu_handle(&menu, "videocol.va"),
              "videocol.va stays absent when the switch is back on");
        check(lut_h && fake_menu_row(&menu, lut_h)->visible == 0u,
              "videocol.lut stays hidden when v3 5 items are active");
        check(config_write_calls == writes && menu.list_sets > lists,
              "a file choice with the switch off changes nothing");
    }

    /* One row the menu does not take must not keep the rest from working. */
    {
        static const char *const ids[] = {"videocol.lut",
                                          "videocol.gate"};
        for (uint32_t i = 0u; i < 2u; ++i) {
            uint32_t seen = 0u;
            reset_module();
            menu.refuse_id = ids[i];
            gate_on = 1u;
            app_ready = 1u;
            boot_ready();
            check(menu.refused >= 1u && menu.live_count == 4u &&
                  !fake_menu_handle(&menu, ids[i]),
                  "all rows but the refused one are there");
            deliver_ui(FX_Z63_VIDEO_COLOR_UI_SELECT_LOG, VCL_LOG_SLOG3);
            check((published_view.flags & FX_Z63_VIDEO_COLOR_VIEW_ACTIVE) &&
                  last_curve.type == VCL_LOG_SLOG3 && commit_calls == 1u,
                  "the switch is read and a Log applied without that row");
            check(fake_menu_press(&menu, "videocol.file", 0u),
                  "another row is there to press");
            drive(200u);
            check(!menu.press_ready &&
                  published_view.lut_strength == VCL_LUT3D_STRENGTH_DEFAULT &&
                  menu.refused < 60u,
                  "another row still works");
            menu.refuse_id = NULL;
            drive(200u);
            drive(200u);
            for (uint32_t j = 0u; j < menu.count; ++j)
                if (menu.live[j] && strcmp(menu.row[j].id, ids[i]) == 0)
                    ++seen;
            check(fake_menu_handle(&menu, ids[i]) != 0u &&
                  menu.live_count == 5u && seen == 1u,
                  "the refused row is tried again and registered once");
        }
    }

    /* A pending native S-Log3 event must drain before SET_VALUE runs. */
    reset_module();
    gate_on = 1u;
    app_ready = 1u;
    file_type = VCL_LOG_FILE_H265_10;
    pending_mutex = FX_Z63_M3_TONE_HV_SLOG3;
    drive(240u);
    check(!pending_mutex && m3_polls > 0u &&
          published_view.log_type == VCL_LOG_SLOG3,
          "menu3 S-Log3 event drains before SET_VALUE runs");

    check(max_request_bytes <= FX_SERVICE_BYTES && max_request_bytes > 0u,
          "every request stayed inside the fixed exchange payload");
    check(checks > 0u && failures == 0u, "all module contract checks passed");
    printf("SUMMARY %u/%u passed\n", checks - failures, checks);
    return failures == 0u ? 0 : 1;
}
