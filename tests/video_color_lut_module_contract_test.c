#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "vcl_log_curves.h"
#include "vcl_log_interlock.h"
#include "vcl_lut3d.h"
#include "vcl_view_assist.h"

#include <stdio.h>
#include <string.h>

#define LOG_TOKEN UINT64_C(0x1111)
#define VA_TOKEN UINT64_C(0x2222)
#define TONE_TOKEN UINT64_C(0x3333)
#define FILE_TOKEN UINT64_C(0x4444)
#define GATE_TOKEN UINT64_C(0x5555)
#define MENU_TOKEN UINT64_C(0x6666)
#define CFG_HANDLE UINT64_C(0x5151)
#define LUT_HANDLE UINT64_C(0x5252)
#define ROW_HANDLE 1u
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
static uint32_t cfg_present;
static uint32_t lut_present;
static uint32_t cfg_type;
static uint8_t lut_data[30000];
static uint32_t lut_data_len;
static uint32_t lut_pos;
static char cfg_name[64];
static char opened_file[64];
static uint32_t open_attempts[4];
static uint32_t file_open_calls;
static uint32_t file_read_calls;
static uint32_t file_close_calls;
static uint32_t tone_set_calls;
static uint32_t last_tone_set;
static uint32_t curve_apply_calls;
static uint32_t last_curve_type;
static uint16_t last_curve[229];
static uint32_t curve_restore_calls;
static uint32_t last_restore_type;
static uint32_t va_sync_calls;
static uint32_t last_va_sync_type;
static uint32_t va_query_calls;
static uint32_t last_query_table[8];
static uint32_t va_restore_calls;
static uint32_t va_invalidate_calls;
static uint32_t gate_on;
static uint32_t gate_set_calls;
static uint32_t persist_calls;
static uint32_t menu_registered;
static uint32_t update_value = UINT32_MAX;
static uint32_t pending_event;
static FxZ63Menu2Event injected_event;
static FxZ63Menu2Row registered_row;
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

static void write_u32(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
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
    cfg_present = 0u;
    lut_present = 0u;
    cfg_type = VCL_LOG_SLOG3;
    lut_data_len = 0u;
    lut_pos = 0u;
    memset(cfg_name, 0, sizeof(cfg_name));
    memset(opened_file, 0, sizeof(opened_file));
    memset(open_attempts, 0, sizeof(open_attempts));
    file_open_calls = 0u;
    file_read_calls = 0u;
    file_close_calls = 0u;
    tone_set_calls = 0u;
    last_tone_set = UINT32_MAX;
    curve_apply_calls = 0u;
    last_curve_type = UINT32_MAX;
    memset(last_curve, 0, sizeof(last_curve));
    curve_restore_calls = 0u;
    last_restore_type = UINT32_MAX;
    va_sync_calls = 0u;
    last_va_sync_type = UINT32_MAX;
    va_query_calls = 0u;
    memset(last_query_table, 0, sizeof(last_query_table));
    va_restore_calls = 0u;
    va_invalidate_calls = 0u;
    gate_on = 0u;
    gate_set_calls = 0u;
    persist_calls = 0u;
    menu_registered = 0u;
    update_value = UINT32_MAX;
    pending_event = 0u;
    memset(&injected_event, 0, sizeof(injected_event));
    memset(&registered_row, 0, sizeof(registered_row));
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
    memset(exchange.reply.data, 0, sizeof(exchange.reply.data));
    memcpy(exchange.reply.data, "FXLUT3", 6u);
    write_u32(exchange.reply.data + 8u, VCL_LUT3D_STRENGTH_DEFAULT);
    if (type < 3u && name) {
        uint32_t n = (uint32_t)strlen(name);
        if (n >= 64u)
            n = 63u;
        memcpy(exchange.reply.data + 20u + type * 64u, name, n);
    }
    exchange.reply.bytes = 248u;
}

static void respond(const FxServiceRequest *request)
{
    FxServiceReply reply;
    memset(&reply, 0, sizeof(reply));
    reply.sequence = request->sequence;
    if (request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_OPEN) {
        const char *name = (const char *)request->data;
        check(request->bytes == 64u, "open uses copied 64-byte name");
        if (text_eq(name, FX_Z63_LOG_CURVE_BINDING)) {
            ++open_attempts[0];
            reply.result = app_ready ? FX_OK : FX_INTERRUPTED;
            reply.value[0] = app_ready ? LOG_TOKEN : 0u;
        } else if (text_eq(name, FX_Z63_VIEW_ASSIST_BINDING)) {
            ++open_attempts[1];
            reply.result = app_ready ? FX_OK : FX_INTERRUPTED;
            reply.value[0] = app_ready ? VA_TOKEN : 0u;
        } else if (text_eq(name, FX_Z63_TONE_BINDING)) {
            ++open_attempts[2];
            reply.result = app_ready ? FX_OK : FX_INTERRUPTED;
            reply.value[0] = app_ready ? TONE_TOKEN : 0u;
        } else if (text_eq(name, FX_Z63_FILE_BINDING)) {
            ++open_attempts[3];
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
        uint32_t key = read_u32(request->data);
        uint32_t value = read_u32(request->data + 4u);
        if (request->bytes != 8u) {
            reply.result = FX_ARGUMENT;
        } else if (op == FX_Z63_TONE_GET) {
            reply.result = FX_OK;
            reply.bytes = 4u;
            if (key == FX_Z63_TONE_KEY_FILE_TYPE)
                write_u32(reply.data, file_type);
            else if (key == FX_Z63_TONE_KEY_VIEW_ASSIST)
                write_u32(reply.data, native_va);
            else if (key == FX_Z63_TONE_KEY_TONE_H265 ||
                     key == FX_Z63_TONE_KEY_TONE_PRORES)
                write_u32(reply.data, current_tone);
            else
                reply.result = FX_CAPABILITY;
        } else if (op == FX_Z63_TONE_SET) {
            ++tone_set_calls;
            last_tone_set = value;
            current_tone = value;
            reply.result = FX_OK;
        } else {
            reply.result = FX_ARGUMENT;
        }
        exchange.reply = reply;
        return;
    }
    if (request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_CALL &&
        request->arg[1] == LOG_TOKEN) {
        uint32_t op = (uint32_t)request->arg[2];
        if (op == FX_Z63_LOG_CURVE_APPLY_CUSTOM) {
            FxZ63LogCurveCustom custom;
            memcpy(&custom, request->data, sizeof(custom));
            ++curve_apply_calls;
            last_curve_type = custom.type;
            memcpy(last_curve, custom.curve, sizeof(last_curve));
            reply.result = request->bytes == sizeof(custom) ?
                FX_OK : FX_ARGUMENT;
        } else if (op == FX_Z63_LOG_CURVE_RESTORE) {
            FxZ63LogCurveRequest restore;
            memcpy(&restore, request->data, sizeof(restore));
            ++curve_restore_calls;
            last_restore_type = restore.type;
            reply.result = request->bytes == sizeof(restore) ?
                FX_OK : FX_ARGUMENT;
        } else if (op == FX_Z63_LOG_CURVE_DETECT) {
            reply.result = FX_OK;
            reply.value[0] = cfg_type;
        } else {
            reply.result = FX_ARGUMENT;
        }
        exchange.reply = reply;
        return;
    }
    if (request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_CALL &&
        request->arg[1] == VA_TOKEN) {
        uint32_t op = (uint32_t)request->arg[2];
        if (op == FX_Z63_VIEW_ASSIST_SYNC) {
            FxZ63ViewAssistSync sync;
            memcpy(&sync, request->data, sizeof(sync));
            ++va_sync_calls;
            last_va_sync_type = sync.log_type;
            reply.result = request->bytes == sizeof(sync) ?
                FX_OK : FX_ARGUMENT;
        } else if (op == FX_Z63_VIEW_ASSIST_QUERY) {
            FxZ63ViewAssistQuery query;
            memcpy(&query, request->data, sizeof(query));
            if (va_query_calls < 8u)
                last_query_table[va_query_calls] = query.table;
            ++va_query_calls;
            reply.result = FX_OK;
            reply.value[0] = 1u;
        } else if (op == FX_Z63_VIEW_ASSIST_RESTORE) {
            ++va_restore_calls;
            reply.result = FX_OK;
        } else if (op == FX_Z63_VIEW_ASSIST_INVALIDATE) {
            ++va_invalidate_calls;
            reply.result = FX_OK;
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
                memcpy(reply.data, exchange.reply.data, 248u);
                reply.bytes = 248u;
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
    for (uint32_t attempt = 0u; attempt < 40u; ++attempt) {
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

int main(void)
{
    FxServiceRequest request;
    reset_module();

    /* Default off + APP_READY fail-closed: no card access or writes. */
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_open(&request, FX_Z63_LOG_CURVE_BINDING),
          "default startup opens z63.log_curve first");
    drive(2u);
    check(file_open_calls == 0u && file_read_calls == 0u &&
          tone_set_calls == 0u && curve_apply_calls == 0u &&
          va_sync_calls == 0u,
          "pre-APP_READY/default-off makes no write or card call");

    app_ready = 1u;
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_open(&request, FX_Z63_LOG_CURVE_BINDING),
          "retries z63.log_curve after APP_READY refusal");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_open(&request, FX_Z63_VIEW_ASSIST_BINDING),
          "opens z63.view_assist second");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_open(&request, FX_Z63_TONE_BINDING),
          "opens z63.tone third");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_open(&request, FX_Z63_FILE_BINDING),
          "opens z63.file last after APP_READY");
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
          is_call(&request, LOG_TOKEN, FX_Z63_LOG_CURVE_DETECT),
          "detects the existing Log state for menu compatibility");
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
          curve_apply_calls == 0u,
          "default-off produces no mutation and no card I/O");

    /* S-Log3: missing LUT.CFG falls back to the built-in curve. */
    cfg_present = 0u;
    check(take_request(FX_EVENT_ACTION, VCL_LOG_SLOG3, &request) &&
          is_call(&request, TONE_TOKEN, FX_Z63_TONE_GET) &&
          read_u32(request.data) == FX_Z63_TONE_KEY_FILE_TYPE,
          "ACTION S-Log3 reads the movie file type");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, TONE_TOKEN, FX_Z63_TONE_GET) &&
          read_u32(request.data) == FX_Z63_TONE_KEY_TONE_H265,
          "reads the H.265 tone key chosen by policy");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, TONE_TOKEN, FX_Z63_TONE_GET) &&
          read_u32(request.data) == FX_Z63_TONE_KEY_VIEW_ASSIST,
          "reads native View Assist state");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, FILE_TOKEN, FX_FILE_OPEN) &&
          text_eq(opened_file, "LUT.CFG"),
          "opens relative LUT.CFG only after z63.file is ready");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, TONE_TOKEN, FX_Z63_TONE_SET) &&
          read_u32(request.data) == FX_Z63_TONE_KEY_TONE_H265 &&
          read_u32(request.data + 4u) == VCL_LOG_TONE_NLOG,
          "invalid tone is replaced with the tone 2 N-Log carrier");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, LOG_TOKEN, FX_Z63_LOG_CURVE_APPLY_CUSTOM) &&
          last_curve_type == VCL_LOG_SLOG3 &&
          memcmp(last_curve, vcl_slog3_curve, sizeof(last_curve)) == 0,
          "applies the S-Log3 built-in 229-point curve");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, VA_TOKEN, FX_Z63_VIEW_ASSIST_SYNC) &&
          last_va_sync_type == VCL_LOG_SLOG3,
          "syncs View Assist with log type 1");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, VA_TOKEN, FX_Z63_VIEW_ASSIST_QUERY) &&
          last_query_table[0] == FX_Z63_VIEW_ASSIST_TABLE_MATRIX,
          "queries the policy-selected stock matrix");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, VA_TOKEN, FX_Z63_VIEW_ASSIST_QUERY) &&
          va_query_calls == 2u &&
          last_query_table[1] == FX_Z63_VIEW_ASSIST_TABLE_CURVE_B,
          "queries stock curve B without touching stock curve A");
    check(!take_request(FX_EVENT_TICK, 0u, &request),
          "S-Log3 apply cycle completes");

    /* Log3G10: LUT.CFG selects only a validated relative LUTS path. */
    cfg_present = 1u;
    lut_present = 1u;
    cfg_type = VCL_LOG_LOG3G10;
    make_zero_cube();
    memcpy(cfg_name, "red.cube", 9u);
    check(take_request(FX_EVENT_ACTION, VCL_LOG_LOG3G10, &request) &&
          is_call(&request, TONE_TOKEN, FX_Z63_TONE_GET),
          "ACTION Log3G10 starts a new observation cycle");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, TONE_TOKEN, FX_Z63_TONE_GET),
          "reads current tone before Log3G10");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, TONE_TOKEN, FX_Z63_TONE_GET),
          "reads View Assist before Log3G10");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, FILE_TOKEN, FX_FILE_OPEN) &&
          text_eq(opened_file, "LUT.CFG"),
          "opens LUT.CFG for Log3G10");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, FILE_TOKEN, FX_FILE_READ),
          "reads the 248-byte LUT.CFG record");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, FILE_TOKEN, FX_FILE_CLOSE) &&
          file_close_calls > 0u,
          "closes LUT.CFG before opening a cube");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, FILE_TOKEN, FX_FILE_OPEN) &&
          text_eq(opened_file, "LUTS\\LOG3G10\\red.cube"),
          "opens the policy-validated relative cube path");
    drive(80u);
    uint32_t lut_chunks = (lut_data_len + 687u) / 688u + 1u;
    check(file_read_calls == 1u + lut_chunks,
          "streams every selected cube chunk plus EOF through z63.file");
    check(file_close_calls == 2u,
          "closes LUT.CFG and the cube after streaming");
    check(curve_apply_calls == 2u && last_curve_type == VCL_LOG_LOG3G10 &&
          memcmp(last_curve, vcl_log3g10_curve, sizeof(last_curve)) != 0,
          "resampled LUT curve, not the built-in fallback, is applied");
    check(tone_set_calls == 1u && current_tone == VCL_LOG_TONE_NLOG,
          "Log3G10 keeps the existing tone 2 carrier");
    check(va_sync_calls == 2u && last_va_sync_type == VCL_LOG_LOG3G10 &&
          va_query_calls == 5u &&
          last_query_table[2] == FX_Z63_VIEW_ASSIST_TABLE_MATRIX &&
          last_query_table[3] == FX_Z63_VIEW_ASSIST_TABLE_CURVE_B &&
          last_query_table[4] == FX_Z63_VIEW_ASSIST_TABLE_CURVE_A &&
          tone_set_calls == 1u,
          "Log3G10 custom LUT selects all VA roles and never tone 3");

    /* Disable restores stock curve, VA, cache, and tone 2 for the active codec. */
    check(take_request(FX_EVENT_ACTION, VCL_LOG_NLOG, &request) &&
          is_call(&request, LOG_TOKEN, FX_Z63_LOG_CURVE_RESTORE) &&
          last_restore_type == VCL_LOG_NLOG,
          "disable restores the stock N-Log curve");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, VA_TOKEN, FX_Z63_VIEW_ASSIST_RESTORE),
          "disable restores stock View Assist");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, VA_TOKEN, FX_Z63_VIEW_ASSIST_INVALIDATE),
          "disable invalidates the stock View Assist cache");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, TONE_TOKEN, FX_Z63_TONE_SET) &&
          last_tone_set == VCL_LOG_TONE_NLOG,
          "disable restores tone 2 on the active file type");
    check(!take_request(FX_EVENT_TICK, 0u, &request) &&
          tone_set_calls == 2u,
          "disable completes without tone 3 or card I/O");
    check(file_open_calls == 3u && file_read_calls == 1u + lut_chunks &&
          file_close_calls == 2u,
          "card I/O stays bounded to LUT.CFG and the selected cube");
    check(va_invalidate_calls == 1u,
          "disable uses the cache-invalid policy path");

    /* Menu v2 choice uses the same runtime and keeps legacy feature code 14. */
    injected_event.handle = ROW_HANDLE;
    injected_event.event = FX_Z63_MENU2_CONTROL_CHOICE;
    injected_event.value = VCL_LOG_LOG3G10;
    injected_event.reserved = 0u;
    pending_event = 1u;
    check(take_menu_event(&request) &&
          is_menu_event_request(&request),
          "menu v2 poll receives the Log choice event");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, GATE_TOKEN, FX_Z63_GATE_SET) &&
          read_u32(request.data) == 14u &&
          read_u32(request.data + 4u) == 1u &&
          gate_set_calls == 1u,
          "menu choice updates existing feature code 14");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, MENU_TOKEN,
                  FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_UPDATE) &&
          update_value == VCL_LOG_LOG3G10,
          "menu choice refreshes its declared row value");
    check(take_request(FX_EVENT_TICK, 0u, &request) &&
          is_call(&request, GATE_TOKEN, FX_Z63_GATE_PERSIST) &&
          persist_calls == 1u,
          "menu choice persists only after gate update");
    drive(40u);
    check(gate_on == 1u && curve_apply_calls == 3u &&
          last_curve_type == VCL_LOG_LOG3G10,
          "menu choice runs the existing Log3G10 apply path");

    /* Re-enable and unload: STOP performs the same stock restore once. */
    cfg_present = 0u;
    lut_present = 0u;
    check(take_request(FX_EVENT_ACTION, VCL_LOG_SLOG3, &request) != 0,
          "re-enable starts another S-Log3 cycle");
    drive(20u);
    uint32_t restore_before = curve_restore_calls;
    uint32_t va_restore_before = va_restore_calls;
    check(take_request(FX_EVENT_STOP, 0u, &request) &&
          is_call(&request, LOG_TOKEN, FX_Z63_LOG_CURVE_RESTORE),
          "STOP restores the stock curve");
    drive(8u);
    check(curve_restore_calls == restore_before + 1u &&
          va_restore_calls == va_restore_before + 1u &&
          current_tone == VCL_LOG_TONE_NLOG,
          "STOP restores stock VA and tone");
    uint32_t stopped_sequence = exchange.request.sequence;
    for (uint32_t i = 0u; i < 4u; ++i) {
        api.event = FX_EVENT_STOP;
        check(fenestra_module_entry(&api.base) == FX_OK,
              "stopped entry returns zero");
    }
    check(exchange.request.sequence == stopped_sequence,
          "unloaded module quiesces without repeated service calls");

    check(checks > 0u && failures == 0u, "all module contract checks passed");
    printf("SUMMARY %u/%u passed\n", checks - failures, checks);
    return failures == 0u ? 0 : 1;
}
