#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "vcl_log_curves.h"
#include "vcl_log_interlock.h"
#include "vcl_lut3d.h"
#include "vcl_lut_config.h"
#include "vcl_view_assist.h"

#include <stdio.h>
#include <string.h>

#define COLOR_TOKEN   UINT64_C(0x1111)
#define TONE_TOKEN    UINT64_C(0x2222)
#define PHOTO_TOKEN   UINT64_C(0x3333)
#define DISPLAY_TOKEN UINT64_C(0x4444)
#define CONFIG_TOKEN  UINT64_C(0x4545)
#define FILE_TOKEN    UINT64_C(0x5555)
#define GATE_TOKEN    UINT64_C(0x6666)
#define MENU_TOKEN    UINT64_C(0x7777)
#define CFG_HANDLE    UINT64_C(0x5151)
#define LUT_HANDLE    UINT64_C(0x5252)
#define ROW_HANDLE    1u
#define LUT_READ_CHUNK \
    (FX_SERVICE_BYTES - (uint32_t)sizeof(FxFileRequest))

extern int fenestra_module_entry(const FxModuleServices *);

static FxServiceModule api;
static FxServiceExchange exchange;
static uint32_t generation = 1u;
static uint32_t app_ready;
static uint32_t file_type = VCL_LOG_FILE_H265_10;
static uint32_t current_tone = 3u;
static uint32_t native_va = VCL_VA_ON;
static uint32_t color_generation = 1u;
static uint32_t tone_generation = 1u;
static uint32_t color_committed;
static uint32_t cfg_present;
static uint32_t cfg_legacy_v1;
static uint32_t lut_present;
static uint32_t cfg_type;
static uint8_t lut_data[30000];
static uint32_t lut_data_len;
static uint32_t lut_pos;
static char cfg_name[64];
static char opened_file[64];
static uint32_t config_write_calls;
static FxZ63CardConfigRecord last_config_record;
static uint32_t file_open_calls;
static uint32_t file_read_calls;
static uint32_t file_close_calls;
static uint32_t tone_set_calls;
static uint32_t last_tone_set;
static uint32_t last_tone_key;
static uint32_t curve_stage_calls;
static FxZ63VideoColorCurve last_curve;
static uint32_t va_stage_calls;
static FxZ63VideoColorViewAssist last_va_record;
static uint32_t commit_calls;
static FxZ63VideoColorCommit last_commit;
static uint32_t restore_calls;
static uint32_t photo_clear_calls;
static uint32_t display_clear_calls;
static uint32_t display_config_calls;
static uint32_t display_asset_calls;
static uint32_t display_commit_calls;
static uint32_t display_asset_mask;
static FxZ63LogDisplayConfig last_display_config;
static uint32_t gate_on;
static uint32_t gate_set_calls;
static uint32_t persist_calls;
static uint32_t menu_registered;
static uint32_t update_value = UINT32_MAX;
static uint32_t pending_event;
static FxZ63Menu2Event injected_event;
static FxZ63Menu2Row registered_row;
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

static uint32_t read_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}


static void reset_module(void)
{
    memset(&api, 0, sizeof(api));
    memset(&exchange, 0, sizeof(exchange));
    ++generation;
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.owner = 17u;
    api.generation = generation;
    api.capabilities = FX_SDK_QUERY | FX_SDK_BINDING | FX_SDK_FILES;
    api.exchange = &exchange;
    app_ready = 0u;
    file_type = VCL_LOG_FILE_H265_10;
    current_tone = 3u;
    native_va = VCL_VA_ON;
    color_generation = 1u;
    tone_generation = 1u;
    color_committed = 0u;
    cfg_present = 0u;
    cfg_legacy_v1 = 0u;
    lut_present = 0u;
    cfg_type = VCL_LOG_SLOG3;
    lut_data_len = 0u;
    lut_pos = 0u;
    memset(cfg_name, 0, sizeof(cfg_name));
    memset(opened_file, 0, sizeof(opened_file));
    config_write_calls = 0u;
    memset(&last_config_record, 0, sizeof(last_config_record));
    file_open_calls = 0u;
    file_read_calls = 0u;
    file_close_calls = 0u;
    tone_set_calls = 0u;
    last_tone_set = UINT32_MAX;
    last_tone_key = UINT32_MAX;
    curve_stage_calls = 0u;
    memset(&last_curve, 0, sizeof(last_curve));
    va_stage_calls = 0u;
    memset(&last_va_record, 0, sizeof(last_va_record));
    commit_calls = 0u;
    memset(&last_commit, 0, sizeof(last_commit));
    restore_calls = 0u;
    photo_clear_calls = 0u;
    display_clear_calls = 0u;
    display_config_calls = 0u;
    display_asset_calls = 0u;
    display_commit_calls = 0u;
    display_asset_mask = 0u;
    gate_on = 0u;
    gate_set_calls = 0u;
    persist_calls = 0u;
    menu_registered = 0u;
    update_value = UINT32_MAX;
    pending_event = 0u;
    memset(&injected_event, 0, sizeof(injected_event));
    memset(&registered_row, 0, sizeof(registered_row));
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

static void fill_cfg_for(uint32_t type, const char *name)
{
    vcl_lut_cfg cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.strength = VCL_LUT3D_STRENGTH_DEFAULT;
    cfg.route = VCL_VA_MODE_BOTH;
    if (type < 3u && name) {
        uint32_t n = (uint32_t)strlen(name);
        if (n >= VCL_CFG_NAME_MAX)
            n = VCL_CFG_NAME_MAX - 1u;
        memcpy(cfg.names[type], name, n);
    }
    memset(exchange.reply.data, 0, sizeof(exchange.reply.data));
    if (cfg_legacy_v1) {
        uint8_t *raw = exchange.reply.data;
        uint32_t len = 0u;
        memcpy(raw + 0u, "FXLUT1", 6u);
        raw[6] = 0u; raw[7] = 0u;
        raw[8] = (uint8_t)cfg.strength; raw[9] = 0u; raw[10] = 0u; raw[11] = 0u;
        raw[12] = cfg.route == VCL_VA_MODE_BOTH ? 1u : 0u;
        raw[13] = 0u; raw[14] = 0u; raw[15] = 0u;
        raw[16] = 0u; raw[17] = 0u; raw[18] = 0u; raw[19] = 0u;
        if (name) {
            uint32_t n = (uint32_t)strlen(name);
            if (n >= 32u) n = 31u;
            memcpy(raw + 20u, name, n);
        }
        vcl_lut_cfg_sha256(raw + 20u, (uint32_t)strlen(name),
                           raw + 52u);
        {
            uint32_t crc = vcl_lut_cfg_crc32(raw, 84u);
            raw[84] = (uint8_t)crc;
            raw[85] = (uint8_t)(crc >> 8);
            raw[86] = (uint8_t)(crc >> 16);
            raw[87] = (uint8_t)(crc >> 24);
        }
        len = 88u;
        exchange.reply.bytes = len;
    } else {
        (void)vcl_lut_cfg_build(exchange.reply.data, &cfg);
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
            reply.result = app_ready ? FX_OK : FX_INTERRUPTED;
            reply.value[0] = app_ready ? PHOTO_TOKEN : 0u;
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
            reply.result = app_ready ? FX_OK : FX_INTERRUPTED;
            reply.value[0] = app_ready ? MENU_TOKEN : 0u;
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
                            last_va_record.record[1] == 1u) ? FX_OK
                                                            : FX_ARGUMENT;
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
                ++color_generation;
                color_committed = 1u;
                reply.value[0] = color_generation;
                reply.result = FX_OK;
            }
        } else if (op == FX_Z63_VIDEO_COLOR_RESTORE &&
                   request->bytes == 0u) {
            ++restore_calls;
            color_committed = 0u;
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
            memcpy(reply.data, &status, sizeof(status));
            reply.bytes = (uint32_t)sizeof(status);
            reply.result = FX_OK;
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
            reply.result = FX_OK;
        } else {
            reply.result = FX_ARGUMENT;
        }
        exchange.reply = reply;
        return;
    }
    if (request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_CALL &&
        request->arg[1] == DISPLAY_TOKEN) {
        uint32_t op = (uint32_t)request->arg[2];
        if (op == FX_Z63_VIDEO_LOG_DISPLAY_CLEAR &&
            request->bytes == 0u) {
            ++display_clear_calls;
            display_asset_mask = 0u;
            reply.result = FX_OK;
        } else if (op == FX_Z63_VIDEO_LOG_DISPLAY_CONFIG &&
                   request->bytes == sizeof(FxZ63LogDisplayConfig)) {
            memcpy(&last_display_config, request->data,
                   sizeof(last_display_config));
            ++display_config_calls;
            display_asset_mask = 0u;
            reply.result = (last_display_config.fill <= 0xffffu &&
                            last_display_config.selected <= 2u &&
                            last_display_config.flags == 0u &&
                            last_display_config.reserved == 0u &&
                            last_display_config.label[0][15] == 0u &&
                            last_display_config.label[1][15] == 0u)
                ? FX_OK : FX_ARGUMENT;
        } else if (op == FX_Z63_VIDEO_LOG_DISPLAY_ASSET &&
                   request->bytes == sizeof(FxZ63LogDisplayAsset)) {
            FxZ63LogDisplayAsset asset;
            memcpy(&asset, request->data, sizeof(asset));
            ++display_asset_calls;
            if (asset.reserved != 0u || asset.index >= 4u ||
                asset.bytes == 0u ||
                asset.bytes > FX_Z63_VIDEO_LOG_DISPLAY_DATA_BYTES) {
                reply.result = FX_ARGUMENT;
            } else {
                display_asset_mask |= 1u << asset.index;
                reply.result = FX_OK;
            }
        } else if (op == FX_Z63_VIDEO_LOG_DISPLAY_COMMIT &&
                   request->bytes == 0u) {
            ++display_commit_calls;
            reply.result = (display_config_calls > 0u &&
                            display_asset_mask == 0x0fu)
                ? FX_OK : FX_ARGUMENT;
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
                                   "video_color_lut")
                ? FX_OK : FX_ARGUMENT;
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
            ++persist_calls;
            reply.result = FX_OK;
        } else {
            reply.result = FX_ARGUMENT;
        }
        exchange.reply = reply;
        return;
    }
    if (request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_CALL &&
        request->arg[1] == MENU_TOKEN) {
        uint32_t op = (uint32_t)request->arg[2];
        if (op == FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_REGISTER &&
            request->bytes == sizeof(FxZ63Menu2Row)) {
            memcpy(&registered_row, request->data, sizeof(registered_row));
            menu_registered = 1u;
            reply.result = FX_OK;
            reply.value[0] = ROW_HANDLE;
        } else if (op == FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_EVENT &&
                   request->bytes == 8u) {
            if (pending_event) {
                pending_event = 0u;
                reply.result = FX_OK;
                reply.bytes = (uint32_t)sizeof(injected_event);
                memcpy(reply.data, &injected_event, sizeof(injected_event));
            } else {
                reply.result = FX_EMPTY;
            }
        } else if (op == FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_UPDATE &&
                   request->bytes == sizeof(FxZ63Menu2Update)) {
            FxZ63Menu2Update update;
            memcpy(&update, request->data, sizeof(update));
            update_value = update.value;
            reply.result = update.handle == ROW_HANDLE ? FX_OK : FX_STALE;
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
                current_tone = tone.value;
                ++tone_generation;
                reply.result = FX_OK;
                reply_tone_state(&reply, current_tone);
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
            memcpy(&last_config_record, &rec, sizeof(rec));
            reply.result = (rec.path == FX_Z63_CARD_CONFIG_PATH_LUT_CFG &&
                            rec.bytes == FX_Z63_CARD_CONFIG_RECORD_BYTES &&
                            rec.step == 0u && rec.rc == 0u)
                ? FX_OK : FX_ARGUMENT;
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
        FxFileRequest file;
        if (request->bytes != sizeof(FxFileRequest)) {
            reply.result = FX_ARGUMENT;
            exchange.reply = reply;
            return;
        }
        memcpy(&file, request->data, sizeof(file));
        if (op == FX_FILE_OPEN) {
            ++file_open_calls;
            memcpy(opened_file, file.name, sizeof(opened_file));
            if (text_eq(file.name, "LUT.CFG")) {
                reply.result = cfg_present ? FX_OK : FX_IO;
                reply.value[0] = cfg_present ? CFG_HANDLE : 0u;
            } else if (text_eq(file.name, "LUTS\\LOG3G10\\red.cube")) {
                reply.result = lut_present && lut_data_len ? FX_OK : FX_IO;
                reply.value[0] = reply.result == FX_OK ? LUT_HANDLE : 0u;
            } else {
                reply.result = FX_IO;
            }
        } else if (op == FX_FILE_READ) {
            ++file_read_calls;
            if (file.handle == CFG_HANDLE) {
                fill_cfg_for(cfg_type, cfg_name);
                memcpy(reply.data, exchange.reply.data,
                       exchange.reply.bytes);
                reply.bytes = exchange.reply.bytes;
                reply.result = FX_OK;
            } else if (file.handle == LUT_HANDLE) {
                uint32_t left = lut_data_len - lut_pos;
                uint32_t take = file.bytes < left ? file.bytes : left;
                if (take > LUT_READ_CHUNK)
                    take = LUT_READ_CHUNK;
                if (take) {
                    memcpy(reply.data, lut_data + lut_pos, take);
                    lut_pos += take;
                }
                reply.bytes = take;
                reply.result = FX_OK;
            } else {
                reply.result = FX_STALE;
            }
        } else if (op == FX_FILE_CLOSE) {
            ++file_close_calls;
            reply.result = (file.handle == CFG_HANDLE ||
                            file.handle == LUT_HANDLE) ? FX_OK : FX_STALE;
        } else {
            reply.result = FX_ARGUMENT;
        }
        exchange.reply = reply;
        return;
    }
    reply.result = FX_ARGUMENT;
    exchange.reply = reply;
}

static int is_menu_event_request(const FxServiceRequest *request)
{
    return request->operation == FX_S_PLATFORM &&
           request->arg[0] == FX_BIND_CALL &&
           request->arg[1] == MENU_TOKEN &&
           request->arg[2] == FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_EVENT;
}

static int take_request_filtered(uint32_t event, uint32_t event_value,
                                 FxServiceRequest *out, int allow_event)
{
    for (uint32_t attempt = 0u; attempt < 80u; ++attempt) {
        uint32_t previous = exchange.request.sequence;
        api.time_ms += 1000u;
        api.event = event;
        api.event_value = event_value;
        if (fenestra_module_entry(&api.base) != FX_OK) {
            check(0, "module entry returns zero");
            return 0;
        }
        if (exchange.request.sequence != previous) {
            if (!allow_event && is_menu_event_request(&exchange.request)) {
                respond(&exchange.request);
                continue;
            }
            *out = exchange.request;
            respond(out);
            return 1;
        }
    }
    return 0;
}

static int take_request(uint32_t event, uint32_t event_value,
                        FxServiceRequest *out)
{
    return take_request_filtered(event, event_value, out, 0);
}

static int take_menu_event(FxServiceRequest *out)
{
    return take_request_filtered(FX_EVENT_TICK, 0u, out, 1);
}

static void drive(uint32_t requests)
{
    FxServiceRequest request;
    for (uint32_t i = 0u; i < requests; ++i)
        if (!take_request(FX_EVENT_TICK, 0u, &request))
            break;
}

static int is_open(const FxServiceRequest *request, const char *name)
{
    return request->operation == FX_S_PLATFORM &&
           request->arg[0] == FX_BIND_OPEN &&
           request->bytes == 64u &&
           text_eq((const char *)request->data, name);
}

static int is_call(const FxServiceRequest *request, uint64_t token,
                   uint32_t op)
{
    return request->operation == FX_S_PLATFORM &&
           request->arg[0] == FX_BIND_CALL &&
           request->arg[1] == token &&
           request->arg[2] == op;
}

static void choose_via_menu(uint32_t value)
{
    injected_event.handle = ROW_HANDLE;
    injected_event.event = FX_Z63_MENU2_CONTROL_CHOICE;
    injected_event.value = value;
    injected_event.reserved = 0u;
    pending_event = 1u;
    FxServiceRequest request;
    check(take_menu_event(&request) && is_menu_event_request(&request),
          "menu v2 poll receives the Log choice event");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, GATE_TOKEN, FX_Z63_GATE_SET) &&
          read_u32(request.data) == 14u &&
          read_u32(request.data + 4u) == (value == VCL_LOG_NLOG ? 0u : 1u),
          "menu choice updates existing feature code 14");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, MENU_TOKEN,
                  FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_UPDATE) &&
          update_value == value,
          "menu choice refreshes its declared row value");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, GATE_TOKEN, FX_Z63_GATE_PERSIST),
          "menu choice persists only after gate update");
}

int main(void)
{
    FxServiceRequest request;
    reset_module();

    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_open(&request, FX_Z63_VIDEO_COLOR_BINDING),
          "default startup opens camera.video.color first");
    drive(4u);
    check(file_open_calls == 0u && tone_set_calls == 0u &&
          curve_stage_calls == 0u && va_stage_calls == 0u &&
          commit_calls == 0u,
          "pre-APP_READY makes no write or card call");

    app_ready = 1u;
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_open(&request, FX_Z63_VIDEO_COLOR_BINDING),
          "retries camera.video.color after APP_READY refusal");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_open(&request, FX_Z63_VIDEO_TONE_BINDING),
          "opens camera.video.tone second");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_open(&request, FX_Z63_VIDEO_PHOTO_LOG_BINDING),
          "opens camera.video.photo_log third");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_open(&request, FX_Z63_VIDEO_LOG_DISPLAY_BINDING),
          "opens camera.video.log_display fourth");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_open(&request, FX_Z63_CARD_CONFIG_BINDING),
          "opens camera.card.config before z63.file");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_open(&request, FX_Z63_FILE_BINDING),
          "opens read-only z63.file last after APP_READY");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, COLOR_TOKEN, FX_Z63_VIDEO_COLOR_STATUS),
          "queries camera.video.color status after opening");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_open(&request, FX_Z63_GATE_BINDING),
          "opens z63.gate after APP_READY");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, GATE_TOKEN, FX_Z63_GATE_LOOKUP) &&
          text_eq((const char *)request.data, "video_color_lut"),
          "resolves old video_color_lut feature code by name");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET) &&
          read_u32(request.data) == 14u,
          "reads old feature code 14 before registering the row");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_open(&request, FX_Z63_MENU_BINDING),
          "opens z63.menu v1 binding for menu v2 calls");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, MENU_TOKEN,
                  FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_REGISTER) &&
          request.bytes == sizeof(FxZ63Menu2Row),
          "registers a self-declared menu v2 row");
    check(menu_registered && registered_row.size == sizeof(registered_row) &&
          registered_row.version == FX_Z63_MENU2_VERSION &&
          text_eq(registered_row.id, "video_color_lut.log") &&
          registered_row.place == FX_Z63_MENU_PLACE_CAT_VIDEO &&
          registered_row.order == 40 &&
          registered_row.control == FX_Z63_MENU2_CONTROL_CHOICE &&
          registered_row.option_count == 3u && registered_row.value == 0u,
          "video_color_lut row keeps video position, options and default");
    check(!take_request(FX_EVENT_TICK, 0u, &request),
          "ready module stays dormant without an ACTION");
    check(file_open_calls == 0u && tone_set_calls == 0u &&
          curve_stage_calls == 0u && va_stage_calls == 0u &&
          commit_calls == 0u,
          "default-off produces no curve/tone/VA write and no card I/O");

    check(!take_request(FX_EVENT_ACTION, VCL_LOG_SLOG3, &request),
          "ACTION with the feature gate off runs no apply request");
    check(file_open_calls == 0u && tone_set_calls == 0u &&
          curve_stage_calls == 0u && commit_calls == 0u,
          "gate-off ACTION emits no curve/tone/VA write");

    cfg_present = 0u;
    choose_via_menu(VCL_LOG_SLOG3);
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, TONE_TOKEN, FX_Z63_VIDEO_TONE_GET) &&
          read_u32(request.data) == FX_Z63_TONE_KEY_FILE_TYPE,
          "apply reads the movie file type through camera.video.tone");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, TONE_TOKEN, FX_Z63_VIDEO_TONE_GET) &&
          read_u32(request.data) == FX_Z63_TONE_KEY_TONE_H265,
          "apply reads the H.265 tone key chosen by policy");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, TONE_TOKEN, FX_Z63_VIDEO_TONE_GET) &&
          read_u32(request.data) == FX_Z63_TONE_KEY_VIEW_ASSIST,
          "apply reads native View Assist state through camera.video.tone");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, FILE_TOKEN, FX_FILE_OPEN) &&
          text_eq(opened_file, "LUT.CFG"),
          "opens relative LUT.CFG only after z63.file is ready");
    uint32_t gen_before = color_generation;
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, COLOR_TOKEN, FX_Z63_VIDEO_COLOR_STAGE_CURVE) &&
          request.bytes == sizeof(FxZ63VideoColorCurve) &&
          last_curve.type == VCL_LOG_SLOG3 &&
          last_curve.curve_kind == FX_Z63_VIDEO_COLOR_CURVE_CUSTOM &&
          last_curve.name_kind == FX_Z63_VIDEO_COLOR_NAME_STOCK &&
          memcmp(last_curve.curve, vcl_slog3_curve,
                 sizeof(last_curve.curve)) == 0,
          "stages the S-Log3 built-in 229-point curve in a fixed payload");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, COLOR_TOKEN, FX_Z63_VIDEO_COLOR_COMMIT) &&
          request.bytes == sizeof(FxZ63VideoColorCommit) &&
          last_commit.file_type == VCL_LOG_FILE_H265_10 &&
          last_commit.log_type == VCL_LOG_SLOG3 &&
          last_commit.tone == FX_Z63_VIDEO_COLOR_TONE_LOG &&
          last_commit.expected_generation == gen_before,
          "commits curve and tone 2 atomically with expected generation");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, COLOR_TOKEN, FX_Z63_VIDEO_COLOR_STATUS),
          "queries camera.video.color status after commit");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, DISPLAY_TOKEN, FX_Z63_VIDEO_LOG_DISPLAY_CONFIG) &&
          request.bytes == sizeof(FxZ63LogDisplayConfig) &&
          last_display_config.fill == 0x7015u &&
          last_display_config.selected == VCL_LOG_SLOG3 &&
          text_eq((const char *)last_display_config.label[0], "S-Log3") &&
          text_eq((const char *)last_display_config.label[1], "S-Log3"),
          "publishes the S-Log3 Log display config and labels");
    uint32_t display_asset_bytes[4] = {0u, 0u, 0u, 0u};
    for (uint32_t i = 0u; i < 4u; ++i) {
        int ok = take_request(FX_EVENT_TICK, 0u, &request) &&
                 is_call(&request, DISPLAY_TOKEN,
                         FX_Z63_VIDEO_LOG_DISPLAY_ASSET) &&
                 request.bytes == sizeof(FxZ63LogDisplayAsset);
        if (ok) {
            FxZ63LogDisplayAsset asset;
            memcpy(&asset, request.data, sizeof(asset));
            ok = asset.index == i && asset.bytes > 0u &&
                 asset.bytes <= FX_Z63_VIDEO_LOG_DISPLAY_DATA_BYTES;
            display_asset_bytes[i] = asset.bytes;
        }
        check(ok, "publishes one fixed Log display PNG asset");
    }
    check(display_asset_bytes[0] == 523u &&
          display_asset_bytes[1] == 746u &&
          display_asset_bytes[2] == 540u &&
          display_asset_bytes[3] == 730u,
          "Log display assets keep the stock PNG byte lengths");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, DISPLAY_TOKEN, FX_Z63_VIDEO_LOG_DISPLAY_COMMIT),
          "commits Log display config and four assets together");
    check(!take_request(FX_EVENT_TICK, 0u, &request),
          "S-Log3 apply cycle completes");
    check(va_stage_calls == 0u && tone_set_calls == 0u &&
          commit_calls == 1u,
          "S-Log3 without a LUT stages no VA record and sends no tone 3");

    cfg_present = 1u;
    cfg_legacy_v1 = 1u;
    lut_present = 1u;
    cfg_type = VCL_LOG_LOG3G10;
    make_zero_cube();
    memcpy(cfg_name, "red.cube", 9u);
    choose_via_menu(VCL_LOG_LOG3G10);
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, TONE_TOKEN, FX_Z63_VIDEO_TONE_GET),
          "Log3G10 starts the next apply cycle");
    drive(80u);
    uint32_t lut_chunks = (lut_data_len + 687u) / 688u + 1u;
    check(file_read_calls == 1u + lut_chunks,
          "streams every selected cube chunk plus EOF through z63.file");
    check(file_close_calls == 2u,
          "closes LUT.CFG and the cube after streaming");
    check(config_write_calls == 1u &&
          last_config_record.path == FX_Z63_CARD_CONFIG_PATH_LUT_CFG &&
          last_config_record.bytes == FX_Z63_CARD_CONFIG_RECORD_BYTES,
          "migrates a legacy FXLUT1 config through camera.card.config");
    {
        vcl_lut_cfg migrated;
        int legacy = 0;
        check(vcl_lut_cfg_decode(last_config_record.record,
                                 FX_Z63_CARD_CONFIG_RECORD_BYTES,
                                 VCL_LOG_LOG3G10, &migrated,
                                 &legacy) == 1 &&
              legacy == 0u &&
              migrated.route == VCL_VA_MODE_BOTH &&
              text_eq(migrated.names[VCL_LOG_LOG3G10], "red.cube"),
              "writes migrated data as valid FXLUT3 preserving route and name");
    }
    check(curve_stage_calls == 2u && last_curve.type == VCL_LOG_LOG3G10 &&
          last_curve.name_kind == FX_Z63_VIDEO_COLOR_NAME_LUT &&
          text_eq(last_curve.name, "3D LUT") &&
          memcmp(last_curve.curve, vcl_log3g10_curve,
                 sizeof(last_curve.curve)) != 0,
          "stages the resampled LUT curve, not the built-in fallback");
    check(va_stage_calls == 1u &&
          last_va_record.log_type == VCL_LOG_LOG3G10 &&
          last_va_record.record[0] == 1u &&
          last_va_record.record[1] == 1u,
          "stages a fixed 280-byte View Assist record with the curve");
    check(display_config_calls == 2u && display_commit_calls == 2u &&
          display_asset_calls == 8u &&
          last_display_config.fill == 0x7017u &&
          text_eq((const char *)last_display_config.label[0], "Log3G10"),
          "publishes the Log3G10 Log display config and assets");
    check(commit_calls == 2u && last_commit.log_type == VCL_LOG_LOG3G10 &&
          last_commit.tone == FX_Z63_VIDEO_COLOR_TONE_LOG &&
          tone_set_calls == 0u,
          "Log3G10 commits through the transaction shell without tone 3");

    uint32_t restore_before = restore_calls;
    check(take_request(FX_EVENT_ACTION, VCL_LOG_NLOG, &request) &&
          is_call(&request, COLOR_TOKEN, FX_Z63_VIDEO_COLOR_RESTORE),
          "disable restores the color transaction");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, PHOTO_TOKEN, FX_Z63_VIDEO_PHOTO_LOG_CLEAR),
          "disable clears the photo Log cache");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, DISPLAY_TOKEN, FX_Z63_VIDEO_LOG_DISPLAY_CLEAR),
          "disable clears the Log display cache");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, TONE_TOKEN, FX_Z63_VIDEO_TONE_SET) &&
          last_tone_key == FX_Z63_TONE_KEY_TONE_H265 &&
          last_tone_set == VCL_LOG_TONE_NLOG,
          "disable sets the tone 2 N-Log carrier on the active file type");
    check(!take_request(FX_EVENT_TICK, 0u, &request),
          "disable completes without extra writes");
    check(restore_calls == restore_before + 1u && photo_clear_calls == 1u &&
          display_clear_calls == 1u && tone_set_calls == 1u &&
          last_tone_set == VCL_LOG_TONE_NLOG,
          "disable clears all caches, restores, and never writes tone 3");

    cfg_present = 0u;
    cfg_legacy_v1 = 0u;
    lut_present = 0u;
    check(take_request(FX_EVENT_ACTION, VCL_LOG_SLOG3, &request) != 0,
          "re-enable starts another S-Log3 cycle");
    drive(40u);
    uint32_t restore_before_stop = restore_calls;
    check(take_request(FX_EVENT_STOP, 0u, &request) &&
          is_call(&request, COLOR_TOKEN, FX_Z63_VIDEO_COLOR_RESTORE),
          "STOP restores the color transaction");
    drive(8u);
    check(restore_calls == restore_before_stop + 1u &&
          photo_clear_calls == 2u && display_clear_calls == 2u &&
          last_tone_set == VCL_LOG_TONE_NLOG,
          "STOP clears caches and restores tone 2");
    uint32_t stopped_sequence = exchange.request.sequence;
    for (uint32_t i = 0u; i < 4u; ++i) {
        api.event = FX_EVENT_STOP;
        check(fenestra_module_entry(&api.base) == FX_OK,
              "stopped entry returns zero");
    }
    check(exchange.request.sequence == stopped_sequence,
          "unloaded module quiesces without repeated service calls");

    check(max_request_bytes <= FX_SERVICE_BYTES && max_request_bytes > 0u,
          "every request stayed within the fixed exchange payload");
    check(gate_set_calls >= 2u && persist_calls >= 2u,
          "both menu choices wrote the gate then persisted it");
    check(checks > 0u && failures == 0u, "all module contract checks passed");
    printf("SUMMARY %u/%u passed\n", checks - failures, checks);
    return failures == 0u ? 0 : 1;
}
