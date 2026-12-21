#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "photo_tools_policy.h"
#include "photo_tools_protocol.h"
#include "xmp_meta_core.h"
#include <stddef.h>

#include <stdio.h>
#include <string.h>

#define TOOLS_TOKEN UINT64_C(0x1111)
#define MENU_TOKEN UINT64_C(0x2222)
#define GATE_TOKEN UINT64_C(0x3333)
#define ROW_TOKEN UINT32_C(0x4444)

extern int fenestra_module_entry(const FxModuleServices *);

static FxServiceModule api;
static FxServiceExchange exchange;
static FxZ63PhotoToolsStatus status_now;

/* The plugin REPORT flag values must match the SDK contract. */
_Static_assert(FX_Z63_PT_R_SDR_HEIF == PT_REPORT_F_SDR_HEIF &&
               FX_Z63_PT_R_RAW_UNCROPPED == PT_REPORT_F_RAW_UNCROPPED &&
               FX_Z63_PT_R_ROUTEB_ACTIVE == PT_REPORT_F_ROUTEB_ACTIVE &&
               FX_Z63_PT_R_WIDE_DIRTY == PT_REPORT_F_WIDE_DIRTY &&
               FX_Z63_PT_R_SDR_READY == PT_REPORT_F_SDR_READY,
               "plugin REPORT flag values match the SDK");
static uint32_t generation = 1u;
static uint32_t gate_state;
static uint32_t current_time = 1000u;
static uint32_t failures;
static uint32_t checks;

static uint32_t tools_open_calls;
static uint32_t menu_open_calls;
static uint32_t gate_open_calls;
static uint32_t bad_open_version;
static uint32_t status_calls;
static uint32_t tone_calls;
static uint32_t area_calls;
static uint32_t restore_calls;
static uint32_t report_calls;
static uint32_t routeb_calls;
static uint32_t xmp_chunk_calls;
static uint32_t xmp_commit_calls;
static uint32_t last_tone_mode;
static uint32_t last_area;
static uint32_t last_report_flags;
static uint32_t last_report_area;
static uint32_t last_report_custom;
static FxZ63PhotoToolsRouteB last_routeb;
static uint32_t xmp_received;
static uint32_t xmp_committed_aspect;
static uint32_t xmp_bad;
static char xmp_first[17];
static uint32_t gate_get_calls;
static uint32_t gate_set_calls;
static uint32_t last_gate_get_id;
static uint32_t last_gate_set_id;
static uint32_t last_gate_set_value;
static uint32_t persist_calls;
static uint32_t card_io_calls;
static uint32_t register_calls;
static uint32_t last_register_id;
static uint32_t show_calls;
static uint32_t last_menu_visible;
static uint32_t dispatch_calls;
static uint32_t last_dispatch_event;
static uint32_t last_dispatch_value;
static uint32_t unregister_calls;
static uint32_t close_calls;
static uint64_t last_close_token;
static uint32_t close_tools_calls;
static uint32_t close_menu_calls;
static uint32_t close_gate_calls;

static FxResult tools_status_result;
static FxResult tone_result;
static FxResult area_result;
static FxResult restore_result;
static FxResult report_result;
static FxResult routeb_result;
static FxResult xmp_result;
static FxResult restore_result;
static FxResult gate_get_result;
static FxResult gate_set_result;
static FxResult persist_result;
static FxResult register_result;
static FxResult show_result;
static FxResult dispatch_result;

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
    memset(&status_now, 0, sizeof(status_now));
    ++generation;
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.owner = 17u;
    api.generation = generation;
    api.capabilities = FX_SDK_CAPS;
    api.exchange = &exchange;
    api.time_ms = current_time;
    status_now.flags = FX_Z63_PT_F_ADMITTED | FX_Z63_PT_F_PREIMAGE |
                      FX_Z63_PT_F_ORDINARY | FX_Z63_PT_F_SDR_WIRED |
                      FX_Z63_PT_F_ROUTEB_PREIMAGE;
    status_now.stock_area = FX_Z63_PHOTO_TOOLS_AREA_FX;
    status_now.tone_mode = PT_TONE_MODE_HLG;
    status_now.release_mode = 1u;
    gate_state = 0u;
    tools_open_calls = 0u;
    menu_open_calls = 0u;
    gate_open_calls = 0u;
    bad_open_version = 0u;
    status_calls = 0u;
    tone_calls = 0u;
    area_calls = 0u;
    restore_calls = 0u;
    report_calls = 0u;
    routeb_calls = 0u;
    xmp_chunk_calls = 0u;
    xmp_commit_calls = 0u;
    last_tone_mode = UINT32_MAX;
    last_area = UINT32_MAX;
    last_report_flags = 0u;
    last_report_area = UINT32_MAX;
    last_report_custom = UINT32_MAX;
    memset(&last_routeb, 0, sizeof(last_routeb));
    xmp_received = 0u;
    xmp_committed_aspect = 0u;
    xmp_bad = 0u;
    memset(xmp_first, 0, sizeof(xmp_first));
    gate_get_calls = 0u;
    gate_set_calls = 0u;
    last_gate_get_id = 0u;
    last_gate_set_id = 0u;
    last_gate_set_value = UINT32_MAX;
    persist_calls = 0u;
    card_io_calls = 0u;
    register_calls = 0u;
    last_register_id = 0u;
    show_calls = 0u;
    last_menu_visible = UINT32_MAX;
    dispatch_calls = 0u;
    last_dispatch_event = 0u;
    last_dispatch_value = UINT32_MAX;
    unregister_calls = 0u;
    close_calls = 0u;
    last_close_token = 0u;
    close_tools_calls = 0u;
    close_menu_calls = 0u;
    close_gate_calls = 0u;
    tools_status_result = FX_OK;
    tone_result = FX_OK;
    area_result = FX_OK;
    report_result = FX_OK;
    routeb_result = FX_OK;
    xmp_result = FX_OK;
    restore_result = FX_OK;
    gate_get_result = FX_OK;
    gate_set_result = FX_OK;
    persist_result = FX_OK;
    register_result = FX_OK;
    show_result = FX_OK;
    dispatch_result = FX_OK;
}

static FxResult open_reply(const char *name, uint32_t version)
{
    uint32_t expected = text_eq(name, FX_Z63_PHOTO_TOOLS_BINDING)
        ? FX_Z63_PHOTO_TOOLS_VERSION : 1u;
    if (version != expected)
        return FX_CAPABILITY;
    if (text_eq(name, FX_Z63_PHOTO_TOOLS_BINDING)) {
        ++tools_open_calls;
        return FX_OK;
    }
    if (text_eq(name, FX_Z63_MENU_BINDING)) {
        ++menu_open_calls;
        return FX_OK;
    }
    if (text_eq(name, FX_Z63_GATE_BINDING)) {
        ++gate_open_calls;
        return FX_OK;
    }
    return FX_CAPABILITY;
}

static void respond_tools(const FxServiceRequest *request,
                          FxServiceReply *reply)
{
    uint32_t op = (uint32_t)request->arg[2];
    FxZ63PhotoToolsRequest item;
    reply->result = FX_ARGUMENT;
    if (op == FX_Z63_PHOTO_TOOLS_STATUS) {
        ++status_calls;
        reply->result = tools_status_result;
        if (reply->result == FX_OK) {
            memcpy(reply->data, &status_now, sizeof(status_now));
            reply->bytes = (uint32_t)sizeof(status_now);
        }
        return;
    }
    if (op == FX_Z63_PHOTO_TOOLS_WRITE_AREA) {
        if (request->bytes != sizeof(item))
            return;
        memcpy(&item, request->data, sizeof(item));
        ++area_calls;
        last_area = item.value;
        reply->result = area_result;
        if (reply->result == FX_OK)
            status_now.stock_area = item.value;
        return;
    }
    if (op == FX_Z63_PHOTO_TOOLS_WRITE_TONE) {
        if (request->bytes != sizeof(item))
            return;
        memcpy(&item, request->data, sizeof(item));
        ++tone_calls;
        last_tone_mode = item.value;
        reply->result = tone_result;
        if (reply->result == FX_OK)
            status_now.tone_mode = item.value;
        return;
    }
    if (op == FX_Z63_PHOTO_TOOLS_REPORT) {
        FxZ63PhotoToolsReport report;
        if (request->bytes != sizeof(report))
            return;
        memcpy(&report, request->data, sizeof(report));
        ++report_calls;
        /* Same trust boundary as the Port service. */
        if (report.reserved ||
            (report.flags & ~(FX_Z63_PT_R_SDR_HEIF | FX_Z63_PT_R_RAW_UNCROPPED |
                              FX_Z63_PT_R_ROUTEB_ACTIVE | FX_Z63_PT_R_WIDE_DIRTY |
                              FX_Z63_PT_R_SDR_READY)) ||
            (report.selected_custom != 0u &&
             report.selected_custom != FX_Z63_PHOTO_TOOLS_AREA_239 &&
             report.selected_custom != FX_Z63_PHOTO_TOOLS_AREA_6524))
            return;
        last_report_flags = report.flags;
        last_report_area = report.image_area;
        last_report_custom = report.selected_custom;
        reply->result = report_result;
        return;
    }
    if (op == FX_Z63_PHOTO_TOOLS_ROUTEB_CONFIG) {
        FxZ63PhotoToolsRouteB config;
        uint64_t lhs, rhs, tol;
        if (request->bytes != sizeof(config))
            return;
        memcpy(&config, request->data, sizeof(config));
        ++routeb_calls;
        if (config.selector == 0u) {
            last_routeb = config;
            reply->result = FX_OK;
            return;
        }
        /* Port geometry checks: FX-width crop, even y, 8-aligned height,
         * ratio consistent with the ROI, AF window == ROI. */
        lhs = (uint64_t)config.roi_w * config.lv_den;
        rhs = (uint64_t)config.roi_h * config.lv_num;
        tol = (uint64_t)8u * (lhs >= rhs ? config.lv_num : config.lv_den);
        if (config.lv_num == 0u || config.lv_den == 0u ||
            (lhs >= rhs ? lhs - rhs : rhs - lhs) >= tol ||
            config.roi_x != 0u || config.roi_w != 6048u ||
            config.roi_h == 0u || config.roi_y > 4032u ||
            config.roi_h > 4032u - config.roi_y ||
            (config.roi_y & 1u) != 0u || (config.roi_h % 8u) != 0u ||
            config.af_x != config.roi_x || config.af_y != config.roi_y ||
            config.af_w != config.roi_w || config.af_h != config.roi_h)
            return;
        last_routeb = config;
        reply->result = routeb_result;
        return;
    }
    if (op == FX_Z63_PHOTO_TOOLS_RESTORE) {
        ++restore_calls;
        reply->result = restore_result;
        if (reply->result == FX_OK) {
            /* Same exit path as the Port: the stock key is restored and the
             * published selection is dropped. */
            status_now.stock_area = FX_Z63_PHOTO_TOOLS_AREA_FX;
            last_report_flags = 0u;
            last_report_custom = 0u;
            memset(&last_routeb, 0, sizeof(last_routeb));
        }
        return;
    }
    if (op == FX_Z63_PHOTO_TOOLS_XMP_CHUNK_OP) {
        FxZ63PhotoToolsXmpChunk chunk;
        uint32_t bytes;
        if (request->bytes <= (uint32_t)offsetof(FxZ63PhotoToolsXmpChunk, data))
            return;
        memcpy(&chunk, request->data,
               (size_t)offsetof(FxZ63PhotoToolsXmpChunk, data));
        bytes = request->bytes -
                (uint32_t)offsetof(FxZ63PhotoToolsXmpChunk, data);
        ++xmp_chunk_calls;
        /* Port bridge: contiguous, byte-exact, bounded by 4096. */
        if (chunk.total == 0u || chunk.total > 4096u ||
            chunk.offset != xmp_received || bytes > chunk.total - xmp_received)
            ++xmp_bad;
        else {
            if (xmp_received == 0u) {
                memcpy(xmp_first, request->data +
                       (size_t)offsetof(FxZ63PhotoToolsXmpChunk, data), 16u);
                xmp_first[16] = 0;
            }
            xmp_received += bytes;
        }
        reply->result = xmp_result;
        return;
    }
    if (op == FX_Z63_PHOTO_TOOLS_XMP_COMMIT) {
        FxZ63PhotoToolsXmpChunk commit;
        memcpy(&commit, request->data,
               (size_t)offsetof(FxZ63PhotoToolsXmpChunk, data));
        ++xmp_commit_calls;
        if (xmp_received == 0u || xmp_bad ||
            strcmp(xmp_first, "<?xpacket begin=") != 0)
            return;
        xmp_committed_aspect = commit.aspect;
        xmp_received = 0u;
        reply->result = xmp_result;
        return;
    }
}

static void respond_gate(const FxServiceRequest *request,
                         FxServiceReply *reply)
{
    uint32_t op = (uint32_t)request->arg[2];
    FxZ63GateRequest item;
    if (op == FX_Z63_GATE_GET) {
        memcpy(&item, request->data, sizeof(item));
        ++gate_get_calls;
        last_gate_get_id = item.id_code;
        reply->result = gate_get_result;
        if (reply->result == FX_OK)
            reply->value[0] = gate_state;
        return;
    }
    if (op == FX_Z63_GATE_SET) {
        memcpy(&item, request->data, sizeof(item));
        ++gate_set_calls;
        last_gate_set_id = item.id_code;
        last_gate_set_value = item.value;
        reply->result = gate_set_result;
        if (reply->result == FX_OK)
            gate_state = item.value;
        return;
    }
    if (op == FX_Z63_GATE_PERSIST) {
        ++persist_calls;
        reply->result = persist_result;
        if (reply->result == FX_OK)
            ++card_io_calls;
        return;
    }
    reply->result = FX_ARGUMENT;
}

static void respond_menu(const FxServiceRequest *request,
                         FxServiceReply *reply)
{
    uint32_t op = (uint32_t)request->arg[2];
    if (op == FX_Z63_MENU_REGISTER) {
        FxZ63MenuRegister item;
        memcpy(&item, request->data, sizeof(item));
        ++register_calls;
        last_register_id = item.id_code;
        reply->result = register_result;
        if (reply->result == FX_OK &&
            item.id_code == PT_CATALOG_FEATURE_ID && !item.reserved)
            reply->value[0] = ROW_TOKEN;
        return;
    }
    if (op == FX_Z63_MENU_SHOW) {
        FxZ63MenuShow item;
        memcpy(&item, request->data, sizeof(item));
        ++show_calls;
        last_menu_visible = item.visible;
        reply->result = show_result;
        if (reply->result == FX_OK && item.handle != ROW_TOKEN)
            reply->result = FX_STALE;
        return;
    }
    if (op == FX_Z63_MENU_UNREGISTER) {
        FxZ63MenuHandle item;
        memcpy(&item, request->data, sizeof(item));
        ++unregister_calls;
        reply->result = item.handle == ROW_TOKEN ? FX_OK : FX_STALE;
        return;
    }
    if (op == FX_Z63_MENU_DISPATCH) {
        FxZ63MenuDispatch item;
        memcpy(&item, request->data, sizeof(item));
        ++dispatch_calls;
        last_dispatch_event = item.event;
        last_dispatch_value = item.value;
        reply->result = dispatch_result;
        if (reply->result == FX_OK && item.handle != ROW_TOKEN)
            reply->result = FX_STALE;
        return;
    }
    reply->result = FX_ARGUMENT;
}

static void respond(const FxServiceRequest *request)
{
    FxServiceReply reply;
    memset(&reply, 0, sizeof(reply));
    reply.sequence = request->sequence;
    if (request->operation == FX_S_PLATFORM &&
        request->arg[0] == FX_BIND_OPEN) {
        uint32_t open_version = (uint32_t)request->arg[1];
        if (open_version == 0u || request->arg[2] != 0u ||
            request->arg[3] != 0u || request->bytes != 64u)
            ++bad_open_version;
        reply.result = open_reply((const char *)request->data, open_version);
        if (reply.result == FX_OK) {
            if (text_eq((const char *)request->data,
                        FX_Z63_PHOTO_TOOLS_BINDING))
                reply.value[0] = TOOLS_TOKEN;
            else if (text_eq((const char *)request->data,
                             FX_Z63_MENU_BINDING))
                reply.value[0] = MENU_TOKEN;
            else if (text_eq((const char *)request->data,
                             FX_Z63_GATE_BINDING))
                reply.value[0] = GATE_TOKEN;
        }
    } else if (request->operation == FX_S_PLATFORM &&
               request->arg[0] == FX_BIND_CLOSE) {
        ++close_calls;
        last_close_token = request->arg[1];
        if (last_close_token == TOOLS_TOKEN)
            ++close_tools_calls;
        else if (last_close_token == MENU_TOKEN)
            ++close_menu_calls;
        else if (last_close_token == GATE_TOKEN)
            ++close_gate_calls;
        reply.result = FX_OK;
    } else if (request->operation == FX_S_PLATFORM &&
               request->arg[0] == FX_BIND_CALL) {
        if (request->arg[1] == TOOLS_TOKEN) {
            respond_tools(request, &reply);
        } else if (request->arg[1] == GATE_TOKEN) {
            respond_gate(request, &reply);
        } else if (request->arg[1] == MENU_TOKEN) {
            respond_menu(request, &reply);
        } else {
            reply.result = FX_STALE;
        }
    } else {
        reply.result = FX_ARGUMENT;
    }
    exchange.reply = reply;
}

static FxServiceRequest next_request_ex(uint32_t event, uint32_t event_value)
{
    for (uint32_t attempt = 0u; attempt < 160u; ++attempt) {
        uint32_t previous = exchange.request.sequence;
        api.event = attempt == 0u ? event : 0u;
        api.event_value = attempt == 0u ? event_value : 0u;
        api.time_ms = current_time;
        if (fenestra_module_entry(&api.base) != FX_OK) {
            check(0, "module entry returns zero");
            FxServiceRequest empty;
            memset(&empty, 0, sizeof(empty));
            return empty;
        }
        if (exchange.request.sequence != previous) {
            FxServiceRequest submitted = exchange.request;
            respond(&submitted);
            return submitted;
        }
        if (attempt >= 3u)
            current_time += 1000u;
    }
    check(0, "module submits bounded request");
    FxServiceRequest empty;
    memset(&empty, 0, sizeof(empty));
    return empty;
}

static FxServiceRequest next_request(void)
{
    return next_request_ex(FX_EVENT_TICK, 0u);
}

static int is_open(const FxServiceRequest *request, const char *name,
                   uint32_t version)
{
    return request->operation == FX_S_PLATFORM &&
           request->arg[0] == FX_BIND_OPEN &&
           request->arg[1] == version && request->bytes == 64u &&
           text_eq((const char *)request->data, name);
}

static int is_call(const FxServiceRequest *request, uint64_t binding,
                   uint32_t op)
{
    return request->operation == FX_S_PLATFORM &&
           request->arg[0] == FX_BIND_CALL &&
           request->arg[1] == binding && request->arg[2] == op;
}

static int is_close(const FxServiceRequest *request, uint64_t binding)
{
    return request->operation == FX_S_PLATFORM &&
           request->arg[0] == FX_BIND_CLOSE &&
           request->arg[1] == binding && request->arg[2] == 0u &&
           request->arg[3] == 0u && request->bytes == 0u;
}

static FxServiceRequest advance_until(FxServiceRequest request,
                                      uint64_t binding, uint32_t op)
{
    for (uint32_t i = 0u; i < 8u && !is_call(&request, binding, op); ++i)
        request = next_request();
    return request;
}

static void bring_to_ready(uint32_t gate_on)
{
    FxServiceRequest request;
    gate_state = gate_on;
    request = next_request();
    check(is_open(&request, FX_Z63_PHOTO_TOOLS_BINDING, 2u),
          "startup opens camera.photo.tools v2 first");
    request = next_request();
    check(is_open(&request, FX_Z63_MENU_BINDING, 1u),
          "startup opens z63.menu v1");
    request = next_request();
    check(is_open(&request, FX_Z63_GATE_BINDING, 1u),
          "startup opens z63.gate v1");
    request = next_request();
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET) &&
              last_gate_get_id == PT_CATALOG_FEATURE_ID,
          "gate GET establishes APP_READY before policy work");
    request = next_request();
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_REGISTER) &&
              last_register_id == PT_CATALOG_FEATURE_ID,
          "registers catalog feature 21 through z63.menu");
    request = next_request();
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_SHOW) &&
              last_menu_visible == 1u,
          "shows registered photo tools row");
}

/* Drive the plugin until it publishes its REPORT and then re-reads STATUS. */
static FxServiceRequest drive_to_report(void)
{
    FxServiceRequest request = next_request();
    return advance_until(request, TOOLS_TOKEN, FX_Z63_PHOTO_TOOLS_REPORT);
}

static void test_capability_and_default_off(void)
{
    FxServiceRequest request;
    reset_module();
    api.capabilities = FX_SDK_QUERY | FX_SDK_BINDING;
    api.event = FX_EVENT_TICK;
    check(fenestra_module_entry(&api.base) == FX_CAPABILITY &&
              exchange.request.sequence == 0u,
          "missing menu capability is refused before any request");

    reset_module();
    bring_to_ready(0u);
    for (uint32_t i = 0u; i < 3u; ++i) {
        request = next_request();
        check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
              "default off polls only the gate");
    }
    check(bad_open_version == 0u, "all opens use copied versioned names");
    check(status_calls == 0u && tone_calls == 0u && area_calls == 0u &&
              restore_calls == 0u && report_calls == 0u &&
              routeb_calls == 0u && xmp_chunk_calls == 0u &&
              gate_set_calls == 0u && persist_calls == 0u &&
              card_io_calls == 0u && dispatch_calls == 0u,
          "default off performs no policy or card write");
}

static void test_enabled_sdr_area_and_menu(void)
{
    FxServiceRequest request;
    reset_module();
    bring_to_ready(1u);
    request = next_request();
    check(is_call(&request, TOOLS_TOKEN, FX_Z63_PHOTO_TOOLS_STATUS),
          "enabled session reads Port observations after menu setup");
    request = next_request();
    check(is_call(&request, TOOLS_TOKEN, FX_Z63_PHOTO_TOOLS_REPORT) &&
              last_report_flags == 0u && last_report_custom == 0u,
          "plugin publishes an all-stock REPORT before touching anything");

    /* HEIF: the plugin writes the stock tone key to SDR through the Port,
     * then owns the HEIF selection itself and republishes. */
    request = next_request_ex(FX_EVENT_ACTION, PT_ACTION_SDR_HEIF);
    request = advance_until(request, TOOLS_TOKEN,
                            FX_Z63_PHOTO_TOOLS_WRITE_TONE);
    check(is_call(&request, TOOLS_TOKEN, FX_Z63_PHOTO_TOOLS_WRITE_TONE) &&
              last_tone_mode == PT_TONE_MODE_SDR,
          "HEIF action reaches camera.photo.tools WRITE_TONE with SDR");
    request = next_request();
    check(is_call(&request, TOOLS_TOKEN, FX_Z63_PHOTO_TOOLS_STATUS),
          "successful tone write refreshes status before publishing");
    request = drive_to_report();
    check(is_call(&request, TOOLS_TOKEN, FX_Z63_PHOTO_TOOLS_REPORT) &&
              last_report_flags == (PT_REPORT_F_SDR_HEIF |
                                    PT_REPORT_F_SDR_READY),
          "HEIF selection is published as plugin REPORT flags");
    request = next_request();
    check(is_call(&request, TOOLS_TOKEN, FX_Z63_PHOTO_TOOLS_STATUS),
          "plugin re-reads status after publishing");
    request = advance_until(request, MENU_TOKEN, FX_Z63_MENU_DISPATCH);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_event == FX_INPUT_CHANGE &&
              last_dispatch_value ==
                  pt_protocol_menu_value(FX_Z63_PHOTO_TOOLS_AREA_FX, 1, 0, 0),
          "policy state is projected through z63.menu DISPATCH");

    /* DX: a stock identity, written by the Port with read-back. */
    request = next_request_ex(FX_EVENT_ACTION, PT_ACTION_AREA_DX);
    request = advance_until(request, TOOLS_TOKEN,
                            FX_Z63_PHOTO_TOOLS_WRITE_AREA);
    check(is_call(&request, TOOLS_TOKEN, FX_Z63_PHOTO_TOOLS_WRITE_AREA) &&
              last_area == FX_Z63_PHOTO_TOOLS_AREA_DX,
          "DX action reaches camera.photo.tools WRITE_AREA");
    request = drive_to_report();
    check(is_call(&request, TOOLS_TOKEN, FX_Z63_PHOTO_TOOLS_REPORT) &&
              last_report_area == FX_Z63_PHOTO_TOOLS_AREA_DX,
          "area write is republished with the new stock area");
    request = advance_until(request, MENU_TOKEN, FX_Z63_MENU_DISPATCH);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_value ==
                  pt_protocol_menu_value(FX_Z63_PHOTO_TOOLS_AREA_DX, 1, 0, 0),
          "menu summary follows the stock area change");

    /* RAW uncropped is a pure plugin decision: no stock write, only REPORT. */
    request = next_request_ex(FX_EVENT_ACTION, PT_ACTION_RAW_TOGGLE);
    request = advance_until(request, TOOLS_TOKEN, FX_Z63_PHOTO_TOOLS_REPORT);
    check(is_call(&request, TOOLS_TOKEN, FX_Z63_PHOTO_TOOLS_REPORT) &&
              last_report_flags == (PT_REPORT_F_RAW_UNCROPPED |
                                    PT_REPORT_F_SDR_HEIF),
          "RAW toggle publishes REPORT with RAW_UNCROPPED and no stock write");
    check(area_calls == 1u && tone_calls == 1u,
          "RAW toggle performed no additional stock write");
    request = advance_until(request, MENU_TOKEN, FX_Z63_MENU_DISPATCH);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_value ==
                  pt_protocol_menu_value(FX_Z63_PHOTO_TOOLS_AREA_DX, 1, 1, 0),
          "menu summary follows RAW policy change");

    /* Wide crop: published Route B geometry only; the stock key stays FX. */
    request = next_request_ex(FX_EVENT_ACTION, PT_ACTION_AREA_FX);
    request = advance_until(request, TOOLS_TOKEN,
                            FX_Z63_PHOTO_TOOLS_WRITE_AREA);
    check(is_call(&request, TOOLS_TOKEN, FX_Z63_PHOTO_TOOLS_WRITE_AREA),
          "wide selection needs the stock FX frame first");
    (void)drive_to_report();
    request = next_request_ex(FX_EVENT_ACTION, PT_ACTION_WIDE_239);
    request = advance_until(request, TOOLS_TOKEN,
                            FX_Z63_PHOTO_TOOLS_ROUTEB_CONFIG);
    check(is_call(&request, TOOLS_TOKEN, FX_Z63_PHOTO_TOOLS_ROUTEB_CONFIG) &&
              last_routeb.selector == FX_Z63_PHOTO_TOOLS_AREA_239 &&
              last_routeb.roi_y == 752u && last_routeb.roi_h == 2528u &&
              last_routeb.lv_num == 239u && last_routeb.lv_den == 100u &&
              last_routeb.af_y == 752u && last_routeb.af_h == 2528u,
          "wide 2.39 action publishes Route B geometry with AF == ROI");
    request = drive_to_report();
    check(is_call(&request, TOOLS_TOKEN, FX_Z63_PHOTO_TOOLS_REPORT) &&
              last_report_flags == (PT_REPORT_F_ROUTEB_ACTIVE |
                                    PT_REPORT_F_WIDE_DIRTY |
                                    PT_REPORT_F_RAW_UNCROPPED |
                                    PT_REPORT_F_SDR_HEIF),
          "wide selection is published as ROUTEB_ACTIVE");
    check(last_report_area == FX_Z63_PHOTO_TOOLS_AREA_FX &&
              last_report_custom == FX_Z63_PHOTO_TOOLS_AREA_239,
          "stock ImageFrame stays FX while the private selector is 2.39");
    request = advance_until(request, MENU_TOKEN, FX_Z63_MENU_DISPATCH);
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_DISPATCH) &&
              last_dispatch_value ==
                  pt_protocol_menu_value((uint32_t)PT_IMAGE_AREA_239, 1, 1, 1),
          "menu summary shows the private 2.39 selector");
    check(area_calls == 2u && tone_calls == 1u,
          "wide selection never writes a retired stock value");
    /* The published wide crop is followed by its Camera Raw centre crop as
     * XMP: contiguous 512-byte chunks, then one byte-exact COMMIT. */
    for (uint32_t i = 0u; i < 12u && xmp_commit_calls == 0u; ++i)
        (void)next_request();
    check(xmp_chunk_calls >= 1u && xmp_commit_calls == 1u && xmp_bad == 0u,
          "wide selection uploads its XMP packet then commits once");
    check(xmp_committed_aspect == XMP_META_ASPECT_239_100,
          "XMP COMMIT carries the 2.39:1 aspect of the private selector");
}

static void test_policy_and_service_fail_closed(void)
{
    FxServiceRequest request;
    reset_module();
    status_now.flags &= ~FX_Z63_PT_F_ORDINARY;
    bring_to_ready(1u);
    (void)drive_to_report();
    check(last_report_flags == 0u,
          "non-ordinary session publishes an all-stock REPORT");
    (void)next_request_ex(FX_EVENT_ACTION, PT_ACTION_SDR_HEIF);
    for (uint32_t i = 0u; i < 3u; ++i)
        (void)next_request();
    check(tone_calls == 0u && report_calls == 1u && last_report_flags == 0u,
          "policy refuses HEIF outside ordinary photo mode");

    reset_module();
    bring_to_ready(1u);
    (void)drive_to_report();
    (void)next_request_ex(FX_EVENT_ACTION, PT_ACTION_WIDE_239);
    request = advance_until(next_request(), TOOLS_TOKEN,
                            FX_Z63_PHOTO_TOOLS_ROUTEB_CONFIG);
    check(is_call(&request, TOOLS_TOKEN, FX_Z63_PHOTO_TOOLS_ROUTEB_CONFIG),
          "wide fixture selects 2.39 before the RAW attempt");
    (void)drive_to_report();
    request = next_request_ex(FX_EVENT_ACTION, PT_ACTION_RAW_TOGGLE);
    for (uint32_t i = 0u; i < 3u; ++i)
        request = next_request();
    check(report_calls == 2u && !is_call(&request, TOOLS_TOKEN,
                                          FX_Z63_PHOTO_TOOLS_REPORT),
          "policy refuses RAW uncropped while Route B is active");
    check(last_report_flags == (PT_REPORT_F_ROUTEB_ACTIVE |
                                PT_REPORT_F_WIDE_DIRTY),
          "refused RAW action leaves the published state unchanged");

    reset_module();
    status_now.stock_area = FX_Z63_PHOTO_TOOLS_AREA_DX;
    bring_to_ready(1u);
    (void)next_request();
    (void)next_request_ex(FX_EVENT_ACTION, PT_ACTION_WIDE_6524);
    check(routeb_calls == 0u,
          "wide crop action is refused off the stock FX frame");

    reset_module();
    area_result = FX_CAPABILITY;
    bring_to_ready(1u);
    (void)next_request();
    request = next_request_ex(FX_EVENT_ACTION, PT_ACTION_AREA_16_9);
    request = advance_until(request, TOOLS_TOKEN,
                            FX_Z63_PHOTO_TOOLS_WRITE_AREA);
    check(is_call(&request, TOOLS_TOKEN, FX_Z63_PHOTO_TOOLS_WRITE_AREA) &&
              last_area == FX_Z63_PHOTO_TOOLS_AREA_16_9,
          "supported area action is attempted even when service refuses");
    for (uint32_t i = 0u; i < 4u; ++i)
        (void)next_request();
    check(restore_calls == 0u && report_calls == 1u,
          "service refusal keeps stock without an unsolicited restore");

    reset_module();
    tools_status_result = FX_CAPABILITY;
    bring_to_ready(1u);
    request = next_request();
    check(is_call(&request, TOOLS_TOKEN, FX_Z63_PHOTO_TOOLS_STATUS),
          "status capability is observed without a fault");
    request = next_request();
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
          "status capability returns to the gate poll");
}

static void test_gate_disable_restores_stock(void)
{
    FxServiceRequest request;
    reset_module();
    bring_to_ready(1u);
    (void)next_request();
    request = next_request_ex(FX_EVENT_ACTION, PT_ACTION_AREA_DX);
    request = advance_until(request, TOOLS_TOKEN,
                            FX_Z63_PHOTO_TOOLS_WRITE_AREA);
    check(is_call(&request, TOOLS_TOKEN, FX_Z63_PHOTO_TOOLS_WRITE_AREA),
          "selection applied before gate disable");
    (void)drive_to_report();
    gate_state = 0u;
    request = next_request();
    for (uint32_t i = 0u; i < 8u &&
             !is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET); ++i)
        request = next_request();
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_GET),
          "enabled session polls gate for external disable");
    request = next_request();
    check(is_call(&request, TOOLS_TOKEN, FX_Z63_PHOTO_TOOLS_RESTORE),
          "gate disable restores Port state through RESTORE");
    check(gate_set_calls == 0u && persist_calls == 0u &&
              card_io_calls == 0u,
          "external disable does not rewrite gate or card");
}

static void test_menu_and_status_fail_closed(void)
{
    FxServiceRequest request;
    reset_module();
    register_result = FX_STATE;
    gate_state = 1u;
    (void)next_request();
    (void)next_request();
    (void)next_request();
    (void)next_request();
    (void)next_request();
    request = next_request();
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_SET) &&
              last_gate_set_value == 0u,
          "duplicate menu registration fails closed by clearing gate");
    check(tone_calls == 0u && area_calls == 0u && report_calls == 0u &&
              status_calls == 0u,
          "menu refusal performs no policy call");

    reset_module();
    status_now.reserved = 1u;
    bring_to_ready(1u);
    (void)next_request();
    request = next_request();
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_SET) &&
              last_gate_set_value == 0u,
          "malformed status fails closed by clearing gate");
    check(report_calls == 0u,
          "no REPORT is published from a malformed status");
}

static void test_stop_before_ready_and_full_unload(void)
{
    FxServiceRequest request;
    reset_module();
    (void)next_request();
    (void)next_request();
    (void)next_request();
    request = next_request_ex(FX_EVENT_STOP, 0u);
    check(is_close(&request, TOOLS_TOKEN),
          "pre-ready stop closes tools binding without APP_READY wait");
    check(gate_set_calls == 0u && persist_calls == 0u &&
              card_io_calls == 0u && restore_calls == 0u,
          "pre-ready stop performs no gate persist, restore, or card I/O");
    request = next_request();
    check(is_close(&request, MENU_TOKEN),
          "pre-ready stop closes menu binding");
    request = next_request();
    check(is_close(&request, GATE_TOKEN),
          "pre-ready stop closes gate binding");
    api.time_ms = current_time;
    api.event = FX_EVENT_STOP;
    check(fenestra_module_entry(&api.base) == FX_OK,
          "pre-ready stop settles after the final close");

    reset_module();
    bring_to_ready(1u);
    (void)next_request();
    request = next_request_ex(FX_EVENT_ACTION, PT_ACTION_AREA_DX);
    request = advance_until(request, TOOLS_TOKEN,
                            FX_Z63_PHOTO_TOOLS_WRITE_AREA);
    check(is_call(&request, TOOLS_TOKEN, FX_Z63_PHOTO_TOOLS_WRITE_AREA),
          "unload fixture applies an area before stop");
    (void)drive_to_report();
    request = next_request_ex(FX_EVENT_STOP, 0u);
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_SET) &&
              last_gate_set_id == PT_CATALOG_FEATURE_ID &&
              last_gate_set_value == 0u,
          "unload clears the enabled feature gate");
    request = next_request();
    check(is_call(&request, GATE_TOKEN, FX_Z63_GATE_PERSIST) &&
              card_io_calls == 1u,
          "unload persists disable only after proven APP_READY");
    request = next_request();
    check(is_call(&request, TOOLS_TOKEN, FX_Z63_PHOTO_TOOLS_RESTORE),
          "unload restores photo tools before menu removal");
    request = next_request();
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_SHOW) &&
              last_menu_visible == 0u,
          "unload hides the menu row");
    request = next_request();
    check(is_call(&request, MENU_TOKEN, FX_Z63_MENU_UNREGISTER),
          "unload unregisters the menu row");
    request = next_request();
    check(is_close(&request, TOOLS_TOKEN),
          "unload closes tools binding after restore");
    request = next_request();
    check(is_close(&request, MENU_TOKEN),
          "unload closes menu binding after unregister");
    request = next_request();
    check(is_close(&request, GATE_TOKEN),
          "unload closes gate binding last");
    uint32_t sequence = exchange.request.sequence;
    api.time_ms = current_time;
    api.event = FX_EVENT_STOP;
    check(fenestra_module_entry(&api.base) == FX_OK,
          "unload drains close reply and settles");
    for (uint32_t i = 0u; i < 4u; ++i) {
        api.event = FX_EVENT_STOP;
        check(fenestra_module_entry(&api.base) == FX_OK,
              "quiescent unload returns zero");
    }
    check(exchange.request.sequence == sequence,
          "unload quiesces without further requests");
    check(close_calls == 3u,
          "unload issues exactly three binding closes");
    check(close_tools_calls == 1u && close_menu_calls == 1u &&
              close_gate_calls == 1u,
          "unload closes each binding lease once");
}


int main(void)
{
    test_capability_and_default_off();
    test_enabled_sdr_area_and_menu();
    test_policy_and_service_fail_closed();
    test_gate_disable_restores_stock();
    test_menu_and_status_fail_closed();
    test_stop_before_ready_and_full_unload();
    check(bad_open_version == 0u, "all contract opens stayed versioned");
    printf("SUMMARY %u/%u passed\n", checks - failures, checks);
    return failures == 0u ? 0 : 1;
}
