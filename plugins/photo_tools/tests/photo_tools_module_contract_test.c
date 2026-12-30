/* Drives the plugin against a small model of the Port: the four camera menu
 * rows and the plugin switch (z63.menu v2), z63.gate and camera.photo.tools.
 * Tests press rows and look at what the Port would show and apply. */
#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "photo_tools_policy.h"
#include "photo_tools_protocol.h"
#include "xmp_meta_core.h"
#include "fenestra_z63_menu3.h"
#include <stddef.h>

#include <stdio.h>
#include <string.h>

#define TOOLS_TOKEN UINT64_C(0x1111)
#define MENU_TOKEN UINT64_C(0x2222)
#define GATE_TOKEN UINT64_C(0x3333)
#define ROW_COUNT 8u

extern int fenestra_module_entry(const FxModuleServices *);

/* The plugin REPORT flag values must match the SDK contract. */
_Static_assert(FX_Z63_PT_R_SDR_HEIF == PT_REPORT_F_SDR_HEIF &&
               FX_Z63_PT_R_RAW_UNCROPPED == PT_REPORT_F_RAW_UNCROPPED &&
               FX_Z63_PT_R_ROUTEB_ACTIVE == PT_REPORT_F_ROUTEB_ACTIVE &&
               FX_Z63_PT_R_WIDE_DIRTY == PT_REPORT_F_WIDE_DIRTY &&
               FX_Z63_PT_R_SDR_READY == PT_REPORT_F_SDR_READY,
               "plugin REPORT flag values match the SDK");

typedef struct {
    char id[FX_Z63_MENU2_ID_BYTES];
    uint32_t used, place, control, value, visible, event, event_value;
    uint16_t options[FX_Z63_MENU2_OPTIONS][FX_Z63_MENU2_OPTION_UTF16];
} Row;

static FxServiceModule api;
static FxServiceExchange exchange;
static FxZ63PhotoToolsStatus status_now;
static Row rows[ROW_COUNT];
static uint32_t generation = 1u;
static uint32_t current_time = 1000u;
static uint32_t failures, checks;

static uint32_t gate_state, gate_set_calls, persist_calls;
static uint32_t status_calls, tone_calls, area_calls, restore_calls;
static uint32_t report_calls, routeb_calls, xmp_chunk_calls, xmp_commit_calls;
static uint32_t last_tone_mode, last_area;
static uint32_t last_report_flags, last_report_area, last_report_custom;
static FxZ63PhotoToolsRouteB last_routeb;
static uint32_t xmp_received, xmp_committed_aspect, xmp_bad;
static char xmp_packet[4096];

/* What the Port does when no wide crop is in force any more. */
static void xmp_clear(void)
{
    xmp_received = 0u;
    xmp_committed_aspect = 0u;
}
static uint32_t bad_requests, closed_tools, closed_menu, closed_gate;
static uint32_t sdr_update_busy, unregister_busy;
static uint32_t m3_enabled, m3_next_h, m3_live, m3_mutex_regs, m3_badge_regs;
static uint32_t m3_unregs, m3_unreg_busy, m3_set_vals, m3_val[2], m3_h[3];
static FxZ63Menu3Event m3_ev;
static uint32_t m3_ev_ready, m3_overwrote_pick, m3_set_busy;
static FxResult tools_status_result, tone_result, area_result, restore_result;
static FxResult report_result, routeb_result, xmp_result;
static uint32_t test_started;
static uint32_t preserve_previous_session;

static void turn(uint32_t event, uint32_t value);

static void check(int condition, const char *name)
{
    ++checks;
    if (!condition)
        ++failures;
    printf("%s %s\n", condition ? "PASS" : "FAIL", name);
}

static void reset_module(uint32_t gate_on)
{
    if (test_started && !preserve_previous_session &&
        api.capabilities == FX_SDK_CAPS) {
        for (uint32_t i = 0u; i < 64u; ++i)
            turn(FX_EVENT_STOP, 0u);
    }
    memset(&api, 0, sizeof(api));
    memset(&exchange, 0, sizeof(exchange));
    memset(&status_now, 0, sizeof(status_now));
    memset(rows, 0, sizeof(rows));
    ++generation;
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.owner = 17u;
    api.generation = generation;
    api.capabilities = FX_SDK_CAPS;
    api.exchange = &exchange;
    status_now.flags = FX_Z63_PT_F_ADMITTED | FX_Z63_PT_F_PREIMAGE |
                      FX_Z63_PT_F_ORDINARY | FX_Z63_PT_F_SDR_WIRED |
                      FX_Z63_PT_F_RAW_WIRED | FX_Z63_PT_F_SDR_CONFIRMED |
                      FX_Z63_PT_F_SDR_PREIMAGE | FX_Z63_PT_F_ROUTEB_PREIMAGE;
    status_now.stock_area = FX_Z63_PHOTO_TOOLS_AREA_FX;
    status_now.tone_mode = PT_TONE_MODE_HLG;
    status_now.release_mode = 1u;
    gate_state = gate_on;
    gate_set_calls = persist_calls = 0u;
    status_calls = tone_calls = area_calls = restore_calls = 0u;
    report_calls = routeb_calls = xmp_chunk_calls = xmp_commit_calls = 0u;
    last_tone_mode = last_area = UINT32_MAX;
    last_report_flags = 0u;
    last_report_area = last_report_custom = UINT32_MAX;
    memset(&last_routeb, 0, sizeof(last_routeb));
    xmp_received = xmp_committed_aspect = xmp_bad = 0u;
    memset(xmp_packet, 0, sizeof(xmp_packet));
    closed_tools = closed_menu = closed_gate = 0u;
    sdr_update_busy = unregister_busy = 0u;
    m3_enabled = m3_live = m3_mutex_regs = m3_badge_regs = 0u;
    m3_unregs = m3_unreg_busy = m3_set_vals = m3_ev_ready = m3_overwrote_pick = m3_set_busy = 0u;
    m3_next_h = 0x80u;
    memset(m3_val, 0, sizeof(m3_val));
    memset(m3_h, 0, sizeof(m3_h));
    memset(&m3_ev, 0, sizeof(m3_ev));
    tools_status_result = tone_result = area_result = FX_OK;
    restore_result = report_result = routeb_result = xmp_result = FX_OK;
    test_started = 1u;
}

static void respond_tools(const FxServiceRequest *request,
                          FxServiceReply *reply)
{
    uint32_t op = (uint32_t)request->arg[2];
    FxZ63PhotoToolsRequest item;
    reply->result = FX_ARGUMENT;
    if (op == FX_Z63_PHOTO_TOOLS_STATUS) {
        ++status_calls;
        reply->result = (uint32_t)tools_status_result;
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
        reply->result = (uint32_t)area_result;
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
        reply->result = (uint32_t)tone_result;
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
        if (report.sdr_ack != ((report.flags & FX_Z63_PT_R_SDR_HEIF) ? FX_Z63_PT_F_SDR_CONFIRMED : 0u) ||
            (report.flags & ~(FX_Z63_PT_R_SDR_HEIF | FX_Z63_PT_R_RAW_UNCROPPED |
                              FX_Z63_PT_R_ROUTEB_ACTIVE | FX_Z63_PT_R_WIDE_DIRTY |
                              FX_Z63_PT_R_SDR_READY)) ||
            (report.selected_custom != 0u &&
             report.selected_custom != FX_Z63_PHOTO_TOOLS_AREA_239 &&
             report.selected_custom != FX_Z63_PHOTO_TOOLS_AREA_6524))
            return;
        if (report_result != FX_OK) {
            reply->result = (uint32_t)report_result;
            return;
        }
        last_report_flags = report.flags;
        last_report_area = report.image_area;
        last_report_custom = report.selected_custom;
        if (!(report.flags & FX_Z63_PT_R_RAW_UNCROPPED) || !report.selected_custom)
            xmp_clear();
        reply->result = (uint32_t)report_result;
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
            reply->result = (uint32_t)routeb_result;
            if (routeb_result == FX_OK) {
                last_routeb = config;
                xmp_clear();
            }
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
        if (routeb_result == FX_OK) {
            last_routeb = config;
            xmp_clear();
        }
        reply->result = (uint32_t)routeb_result;
        return;
    }
    if (op == FX_Z63_PHOTO_TOOLS_RESTORE) {
        ++restore_calls;
        reply->result = (uint32_t)restore_result;
        if (reply->result == FX_OK) {
            /* Same exit path as the Port: the stock key is restored and the
             * published selection is dropped. */
            status_now.stock_area = FX_Z63_PHOTO_TOOLS_AREA_FX;
            last_report_flags = 0u;
            last_report_custom = 0u;
            memset(&last_routeb, 0, sizeof(last_routeb));
            xmp_clear();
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
        if (xmp_result != FX_OK) {
            reply->result = (uint32_t)xmp_result;
            return;
        }
        /* Port bridge: contiguous, byte-exact, bounded by 4096. */
        if (chunk.total == 0u || chunk.total > sizeof(xmp_packet) ||
            xmp_received > chunk.total ||
            chunk.offset != xmp_received || bytes > chunk.total - xmp_received)
            ++xmp_bad;
        else {
            memcpy(xmp_packet + xmp_received, request->data +
                   offsetof(FxZ63PhotoToolsXmpChunk, data), bytes);
            xmp_received += bytes;
        }
        reply->result = (uint32_t)xmp_result;
        return;
    }
    if (op == FX_Z63_PHOTO_TOOLS_XMP_COMMIT) {
        FxZ63PhotoToolsXmpChunk commit;
        memcpy(&commit, request->data,
               (size_t)offsetof(FxZ63PhotoToolsXmpChunk, data));
        ++xmp_commit_calls;
        if (xmp_received == 0u || xmp_bad ||
            strncmp(xmp_packet, "<?xpacket begin=", 16u) != 0)
            return;
        xmp_committed_aspect = commit.aspect;
        reply->result = (uint32_t)xmp_result;
        return;
    }
}

static void respond_gate(const FxServiceRequest *request, FxServiceReply *reply)
{
    uint32_t op = (uint32_t)request->arg[2];
    FxZ63GateRequest item;
    memset(&item, 0, sizeof(item));
    if (op == FX_Z63_GATE_LOOKUP) {
        reply->result = strcmp((const char *)request->data, "photo_tools")
                            ? FX_ARGUMENT : FX_OK;
        reply->value[0] = PT_CATALOG_FEATURE_ID;
        return;
    }
    if (op == FX_Z63_GATE_PERSIST) {
        ++persist_calls;
        reply->result = FX_OK;
        return;
    }
    if (request->bytes == sizeof(item))
        memcpy(&item, request->data, sizeof(item));
    if (item.id_code != PT_CATALOG_FEATURE_ID ||
        (op != FX_Z63_GATE_GET && op != FX_Z63_GATE_SET)) {
        reply->result = FX_ARGUMENT;
        ++bad_requests;
        return;
    }
    if (op == FX_Z63_GATE_SET) {
        ++gate_set_calls;
        gate_state = item.value;
    }
    reply->result = FX_OK;
    reply->value[0] = gate_state;
}

static void respond_menu(const FxServiceRequest *request, FxServiceReply *reply)
{
    uint32_t cmd = (uint32_t)request->arg[2];
    if ((cmd >> 8) == FX_Z63_MENU3_VERSION) {
        uint32_t op3 = cmd & 0xffu;
        if (!m3_enabled) {
            reply->result = FX_ARGUMENT;
            return;
        }
        if (op3 == FX_Z63_MENU3_MUTEX_OPTION && request->bytes == sizeof(FxZ63Menu3Mutex)) {
            uint32_t h = m3_next_h++;
            FxZ63Menu3Mutex mx;
            memcpy(&mx, request->data, sizeof(mx));
            int slot = !m3_h[0] ? 0 : (!m3_h[1] ? 1 : -1);
            if (mx.page_id == FX_Z63_M3_PAGE_PHOTO_AREA &&
                mx.anchor_row_id == FX_Z63_M3_ROW_PHOTO_AREA_169 &&
                slot >= 0) {
                m3_h[slot] = h;
                m3_mutex_regs++;
                m3_live++;
                reply->value[0] = h;
                reply->result = FX_OK;
                return;
            }
            reply->result = FX_ARGUMENT;
            ++bad_requests;
            return;
        }
        if (op3 == FX_Z63_MENU3_BADGE_BIND && request->bytes == sizeof(FxZ63Menu3Badge)) {
            uint32_t h = m3_next_h++;
            FxZ63Menu3Badge bd;
            memcpy(&bd, request->data, sizeof(bd));
            if (bd.page_id == FX_Z63_M3_PAGE_PHOTO_AREA_ROOT &&
                bd.row_id == FX_Z63_M3_ROW_PHOTO_AREA_ENTRY &&
                bd.handle == m3_h[0]) {
                m3_h[2] = h;
                m3_badge_regs++;
                m3_live++;
                reply->value[0] = h;
                reply->result = FX_OK;
                return;
            }
            reply->result = FX_ARGUMENT;
            ++bad_requests;
            return;
        }
        if (op3 == FX_Z63_MENU3_UNREGISTER && request->bytes == 4u) {
            uint32_t h = 0u;
            memcpy(&h, request->data, 4u);
            if (m3_unreg_busy) {
                --m3_unreg_busy;
                reply->result = FX_BUSY;
                return;
            }
            reply->result = FX_EMPTY;
            for (uint32_t i = 0u; i < 3u; ++i) {
                if (m3_h[i] != h) continue;
                m3_h[i] = 0u;
                if (i < 2u) m3_val[i] = 0u;
                m3_live--;
                m3_unregs++;
                reply->result = FX_OK;
                break;
            }
            return;
        }
        if (op3 == FX_Z63_MENU3_SET_VALUE && request->bytes == sizeof(FxZ63Menu3SetValue)) {
            FxZ63Menu3SetValue sv;
            memcpy(&sv, request->data, sizeof(sv));
            m3_set_vals++;
            if (m3_set_busy) {
                --m3_set_busy;
                reply->result = FX_BUSY;
                return;
            }
            if (m3_ev_ready) ++m3_overwrote_pick;
            if (sv.handle == m3_h[0]) m3_val[0] = (uint32_t)sv.value;
            else if (sv.handle == m3_h[1]) m3_val[1] = (uint32_t)sv.value;
            reply->result = FX_OK;
            return;
        }
        if (op3 == FX_Z63_MENU3_POLL_EVENT) {
            if (m3_ev_ready) {
                memcpy(reply->data, &m3_ev, sizeof(m3_ev));
                reply->bytes = (uint32_t)sizeof(m3_ev);
                m3_ev_ready = 0u;
                reply->result = FX_OK;
            } else {
                reply->result = FX_EMPTY;
            }
            return;
        }
        reply->result = FX_ARGUMENT;
        ++bad_requests;
        return;
    }
    /* The low byte is the operation, the rest marks the v2 interface. */
    uint32_t op = cmd & 0xffu;
    uint32_t handle = 0u;
    if (op == FX_Z63_MENU2_REGISTER) {
        FxZ63Menu2Row item;
        memcpy(&item, request->data, sizeof(item));
        for (uint32_t i = 0u; i < ROW_COUNT; ++i) {
            if (rows[i].used)
                continue;
            memcpy(rows[i].id, item.id, sizeof(rows[i].id));
            rows[i].used = 1u;
            rows[i].place = item.place;
            rows[i].control = item.control;
            rows[i].value = item.value;
            rows[i].visible = item.visible;
            memcpy(rows[i].options, item.options, sizeof(rows[i].options));
            reply->result = FX_OK;
            reply->value[0] = i + 1u;
            return;
        }
        reply->result = FX_BUDGET;
        return;
    }
    memcpy(&handle, request->data, sizeof(handle));
    if (handle == 0u || handle > ROW_COUNT || !rows[handle - 1u].used) {
        reply->result = FX_STALE;
        return;
    }
    Row *row = &rows[handle - 1u];
    reply->result = FX_OK;
    if (op == FX_Z63_MENU2_UPDATE) {
        FxZ63Menu2Update item;
        if (sdr_update_busy && !strcmp(row->id, "phototls.sdr")) {
            --sdr_update_busy;
            reply->result = FX_BUSY;
            return;
        }
        memcpy(&item, request->data, sizeof(item));
        if (!item.visible && !strcmp(row->id, "phototls.sdr")) row->event = 0u;
        row->value = item.value;
        row->visible = item.visible;
        if (item.options[1][0]) memcpy(row->options, item.options, sizeof(row->options));
    } else if (op == FX_Z63_MENU2_UNREGISTER) {
        if (unregister_busy) {
            --unregister_busy;
            reply->result = FX_BUSY;
            return;
        }
        memset(row, 0, sizeof(*row));
    } else if (op == FX_Z63_MENU2_EVENT) {
        if (!row->event) {
            reply->result = FX_EMPTY;
            return;
        }
        FxZ63Menu2Event event = {handle, row->event, row->event_value, 0u};
        row->event = 0u;
        memcpy(reply->data, &event, sizeof(event));
        reply->bytes = (uint32_t)sizeof(event);
    } else {
        reply->result = FX_ARGUMENT;
        ++bad_requests;
    }
}

static void respond(const FxServiceRequest *request)
{
    FxServiceReply reply;
    memset(&reply, 0, sizeof(reply));
    reply.sequence = request->sequence;
    reply.result = FX_ARGUMENT;
    if (request->operation != FX_S_PLATFORM) {
        ++bad_requests;
    } else if (request->arg[0] == FX_BIND_OPEN) {
        const char *name = (const char *)request->data;
        uint64_t version = request->arg[1];
        uint64_t token = 0u;
        if (!strcmp(name, FX_Z63_PHOTO_TOOLS_BINDING) &&
            version == FX_Z63_PHOTO_TOOLS_VERSION)
            token = TOOLS_TOKEN;
        else if (!strcmp(name, FX_Z63_MENU_BINDING) &&
                 version == FX_Z63_MENU_VERSION)
            token = MENU_TOKEN;
        else if (!strcmp(name, FX_Z63_GATE_BINDING) &&
                 version == FX_Z63_GATE_VERSION)
            token = GATE_TOKEN;
        else
            ++bad_requests;
        reply.result = token ? FX_OK : FX_CAPABILITY;
        reply.value[0] = token;
        reply.value[1] = FX_BIND_DEVICE;
        reply.value[2] = FX_CALL_DEVICE;
    } else if (request->arg[0] == FX_BIND_CLOSE) {
        closed_tools += request->arg[1] == TOOLS_TOKEN;
        closed_menu += request->arg[1] == MENU_TOKEN;
        closed_gate += request->arg[1] == GATE_TOKEN;
        reply.result = FX_OK;
    } else if (request->arg[0] == FX_BIND_CALL) {
        if (request->arg[1] == TOOLS_TOKEN)
            respond_tools(request, &reply);
        else if (request->arg[1] == GATE_TOKEN)
            respond_gate(request, &reply);
        else if (request->arg[1] == MENU_TOKEN)
            respond_menu(request, &reply);
        else
            ++bad_requests;
    }
    exchange.reply = reply;
}

/* One worker turn; the reply of a request is there on the next turn. */
static void turn(uint32_t event, uint32_t value)
{
    uint32_t previous = exchange.request.sequence;
    api.event = event;
    api.event_value = value;
    api.time_ms = current_time;
    if (fenestra_module_entry(&api.base) != FX_OK)
        ++bad_requests;
    if (exchange.request.sequence != previous) {
        FxServiceRequest submitted = exchange.request;
        if (submitted.sequence != previous + 1u)
            ++bad_requests;     /* Core wants one gapless series */
        respond(&submitted);
    }
    current_time += 20u;
}

static void run_ms(uint32_t ms)
{
    for (uint32_t end = current_time + ms; current_time < end;)
        turn(FX_EVENT_TICK, 0u);
}

static Row *row_of(const char *id)
{
    static Row none;
    for (uint32_t i = 0u; i < ROW_COUNT; ++i)
        if (rows[i].used && !strcmp(rows[i].id, id))
            return &rows[i];
    memset(&none, 0, sizeof(none));
    return &none;
}

static uint32_t shown(const char *id) { return row_of(id)->visible; }
static uint32_t value_of(const char *id) { return row_of(id)->value; }

/* Production dispatch changes only the activated row. */
static void press(const char *id, uint32_t value)
{
    Row *row = row_of(id);
    row->value = value;
    row->event = 1u; /* C2.01 uses activation for every control. */
    row->event_value = value;
    run_ms(4000u);
}

static void test_capability_and_default_off(void)
{
    reset_module(0u);
    api.capabilities = FX_SDK_QUERY | FX_SDK_BINDING;
    api.event = FX_EVENT_TICK;
    check(fenestra_module_entry(&api.base) == FX_CAPABILITY &&
              exchange.request.sequence == 0u,
          "missing menu capability is refused before any request");

    reset_module(0u);
    run_ms(4000u);
    check(shown("phototls.gate") && value_of("phototls.gate") == 0u &&
              row_of("phototls.gate")->place == FX_Z63_MENU_PLACE_CAT_PHOTO,
          "default off shows the switch as off");
    check(!shown("phototls.raw") && !shown("phototls.sdr") &&
              !shown("phototls.239") && !shown("phototls.xpan"),
          "default off adds no row to the camera pages");
    check(tone_calls == 0u && area_calls == 0u && restore_calls == 0u &&
              report_calls == 0u && routeb_calls == 0u &&
              gate_set_calls == 0u && persist_calls == 0u,
          "default off performs no policy or card write");

    press("phototls.gate", 1u);
    check(gate_state == 1u && persist_calls == 1u,
          "the switch turns the feature on and saves it once");
    check(shown("phototls.raw") && shown("phototls.239"),
          "the camera page rows appear after switching on");
}

static void test_rows_and_raw(void)
{
    reset_module(1u);
    run_ms(4000u);
    check(shown("phototls.raw") && shown("phototls.sdr") &&
              shown("phototls.239") && shown("phototls.xpan"),
          "enabled plugin adds its four rows");
    check(row_of("phototls.raw")->place == FX_Z63_MENU_PLACE_NATIVE_PHOTO_IMAGE &&
              row_of("phototls.sdr")->place == FX_Z63_MENU_PLACE_NATIVE_PHOTO_TONE &&
              row_of("phototls.239")->place == FX_Z63_MENU_PLACE_NATIVE_PHOTO_AREA &&
              row_of("phototls.xpan")->place == FX_Z63_MENU_PLACE_NATIVE_PHOTO_AREA,
          "every row sits on its camera page");
    check(report_calls == 1u && last_report_flags == 0u &&
              last_report_custom == 0u &&
              last_report_area == FX_Z63_PHOTO_TOOLS_AREA_FX,
          "an all-stock REPORT is published once");

    press("phototls.raw", 1u);
    check(last_report_flags == PT_REPORT_F_RAW_UNCROPPED &&
              value_of("phototls.raw") == 1u,
          "RAW row publishes RAW_UNCROPPED and stays on");
    press("phototls.raw", 0u);
    check(last_report_flags == 0u && value_of("phototls.raw") == 0u,
          "RAW row switches off again");
    press("phototls.239", 1u);
    press("phototls.raw", 1u);
    check((last_report_flags & PT_REPORT_F_RAW_UNCROPPED) &&
              last_report_custom == FX_Z63_PHOTO_TOOLS_AREA_239 &&
              !xmp_bad && xmp_chunk_calls == 1u && xmp_commit_calls == 1u &&
              xmp_committed_aspect == XMP_META_ASPECT_239_100,
          "enabling RAW keeps the current wide packet without uploading it twice");
    press("phototls.raw", 0u);
    check(!(last_report_flags & PT_REPORT_F_RAW_UNCROPPED) &&
              last_report_custom == FX_Z63_PHOTO_TOOLS_AREA_239 &&
              !xmp_bad && xmp_chunk_calls == 2u && xmp_commit_calls == 2u,
          "disabling RAW replaces the packet cleared by the Port");
    check(area_calls == 0u && tone_calls == 0u,
          "RAW choice writes no camera setting");
}

/* the text of the HEIF choice, given in UTF-8 */
static int option_is(const char *text)
{
    const uint16_t *o = row_of("phototls.sdr")->options[1];
    const unsigned char *t = (const unsigned char *)text;
    for (; *t; ++o) {
        uint32_t c = *t++;
        if (c >= 0xe0u) { c = (c & 15u) << 12 | (t[0] & 63u) << 6 | (t[1] & 63u); t += 2; }
        if (*o != c) return 0;
    }
    return !*o;
}

static void test_sdr_ack(void)
{
    reset_module(1u);
    run_ms(4000u);
    Row *row = row_of("phototls.sdr");
    /* Simulate an event whose optimistic label has already been reset by an
     * earlier UPDATE. The event itself does not acknowledge the row value. */
    row->event = 1u;
    row->event_value = 1u;
    run_ms(3000u);
    check(last_report_flags == (PT_REPORT_F_SDR_HEIF | PT_REPORT_F_SDR_READY) &&
              row->value == 1u, "publish the confirmed HEIF value after the event");
    row->event = 1u;
    row->event_value = 0u;
    run_ms(3000u);
    check(!last_report_flags && !row->value, "publish the confirmed JPEG value too");

    press("phototls.239", 1u);
    report_result = FX_INTERRUPTED;
    row->event = 1u;
    row->event_value = 1u;
    uint32_t before = report_calls;
    for (unsigned i = 0u; i < 120u && report_calls == before; ++i)
        turn(FX_EVENT_TICK, 0u);
    report_result = FX_OK;
    run_ms(3000u);
    check(report_calls >= before + 2u && !(last_report_flags & PT_REPORT_F_SDR_HEIF) &&
              !row->value && !restore_calls && last_report_custom == FX_Z63_PHOTO_TOOLS_AREA_239,
          "a superseded HEIF report preserves the current crop");
}

static void test_sdr_busy_hide(void)
{
    for (unsigned gate = 0; gate < 2; ++gate) {
        reset_module(1u);
        status_now.tone_mode = PT_TONE_MODE_SDR;
        run_ms(4000u);
        Row *row = row_of("phototls.sdr");
        sdr_update_busy = 32u;
        if (gate) gate_state = 0u;
        else status_now.flags &= ~FX_Z63_PT_F_SDR_CONFIRMED;
        run_ms(1800u);
        check(sdr_update_busy < 31u && row->visible, "SDR hide is repeatedly busy");
        row->event = row->event_value = row->value = 1u;
        gate_state = 1u;
        status_now.flags |= FX_Z63_PT_F_SDR_CONFIRMED;
        run_ms(1600u);
        check(sdr_update_busy && row->event && !tone_calls, "no poll before hide acknowledgement");
        sdr_update_busy = 0u;
        run_ms(3500u);
        check(row->visible && !row->event && !row->value && !tone_calls && !last_report_flags,
              "restored gate or quality cannot replay a queued HEIF click");
        press("phototls.sdr", 1u);
        check(tone_calls == 1u && (last_report_flags & PT_REPORT_F_SDR_READY), "fresh HEIF after hide");
    }
    reset_module(1u);
    status_now.flags = (status_now.flags & ~FX_Z63_PT_F_SDR_CONFIRMED) | 1024u | 4096u;
    run_ms(4000u);
    turn(FX_EVENT_ACTION, PT_ACTION_SDR_HEIF);
    run_ms(2000u);
    check(!shown("phototls.sdr") && shown("phototls.raw") && !tone_calls && !last_report_flags,
          "neither legacy compressed output nor the appended choice authorizes native SDR");
}

static void test_sdr(void)
{
    reset_module(1u);
    run_ms(4000u);
    press("phototls.sdr", 1u);
    check(tone_calls == 1u && last_tone_mode == PT_TONE_MODE_SDR &&
              last_report_flags == (PT_REPORT_F_SDR_HEIF | PT_REPORT_F_SDR_READY) &&
              value_of("phototls.sdr") == 1u,
          "HEIF sets tone mode SDR and publishes the choice");
    press("phototls.sdr", 0u);
    check(tone_calls == 2u && last_tone_mode == PT_TONE_MODE_SDR &&
              last_report_flags == 0u && value_of("phototls.sdr") == 0u,
          "JPEG drops HEIF and stays in tone mode SDR");

    /* The camera's state changes after the choice: a new REPORT, and the row says why HEIF rests. */
    press("phototls.sdr", 1u);
    const uint32_t chosen = PT_REPORT_F_SDR_HEIF, ready = chosen | PT_REPORT_F_SDR_READY;
    check(last_report_flags == ready && option_is("HEIF"), "HEIF is ready");
    status_now.flags |= FX_Z63_PT_F_SDR_FAILED;
    run_ms(2500u);
    check(!last_report_flags && shown("phototls.sdr") && !value_of("phototls.sdr"),
          "a failed synchronous shot withdraws HEIF without touching the stock tone");
    status_now.flags &= ~FX_Z63_PT_F_SDR_FAILED;
    run_ms(2500u);
    check(!last_report_flags && tone_calls == 3u, "a failed shot cannot rearm itself");
    press("phototls.sdr", 1u);
    status_now.flags &= ~FX_Z63_PT_F_SDR_CONFIRMED;
    run_ms(2500u);
    turn(FX_EVENT_ACTION, PT_ACTION_SDR_HEIF);
    run_ms(2500u);
    check(!shown("phototls.sdr") && !last_report_flags && tone_calls == 4u,
          "RAW-only or an older Port withdraws HEIF and rejects direct selection");
    status_now.flags |= FX_Z63_PT_F_SDR_CONFIRMED;
    run_ms(2500u);
    check(shown("phototls.sdr") && !value_of("phototls.sdr"), "returning to compressed starts on JPEG");
    press("phototls.sdr", 1u);
    sdr_update_busy = 1u;
    status_now.flags &= ~FX_Z63_PT_F_SDR_PREIMAGE;
    run_ms(2500u);
    check(!sdr_update_busy && !shown("phototls.sdr") && last_report_flags == 0u,
          "losing the SDR preimage withdraws HEIF and retries a busy row update");
    status_now.flags |= FX_Z63_PT_F_SDR_PREIMAGE;
    run_ms(2500u);
    check(shown("phototls.sdr") && last_report_flags == 0u && !value_of("phototls.sdr"),
          "a failed preimage requires an explicit new HEIF choice");
    press("phototls.sdr", 1u);
    status_now.tone_mode = PT_TONE_MODE_HLG;
    run_ms(2500u);
    check(!last_report_flags && !value_of("phototls.sdr") && status_now.tone_mode == PT_TONE_MODE_HLG,
          "stock HLG withdraws the SDR choice without overwriting the new tone");
    status_now.tone_mode = PT_TONE_MODE_SDR;
    run_ms(2500u);
    check(!last_report_flags, "returning from HLG does not silently select HEIF");
    press("phototls.sdr", 1u);
    status_now.flags &= ~FX_Z63_PT_F_ORDINARY;
    run_ms(2500u);
    check(last_report_flags == chosen && option_is("HEIF停:高速帧"), "high-speed frame capture");
    status_now.flags |= FX_Z63_PT_F_ORDINARY | FX_Z63_PT_F_RECORD_BUSY;
    run_ms(2500u);
    check(last_report_flags == chosen && option_is("HEIF停:录像中"), "recording");
    status_now.flags &= ~FX_Z63_PT_F_RECORD_BUSY;
    press("phototls.raw", 1u);
    run_ms(2500u);
    check(last_report_flags == (chosen | PT_REPORT_F_RAW_UNCROPPED) && option_is("HEIF停:RAW完整"), "RAW uncropped");
    press("phototls.raw", 0u);
    run_ms(2500u);
    check(last_report_flags == ready && option_is("HEIF"), "HEIF is back by itself");
    const uint32_t reports = report_calls;
    run_ms(5000u);
    check(report_calls == reports, "nothing changed: no further REPORT");

    status_now.flags |= FX_Z63_PT_F_RECORD_BUSY;
    run_ms(2000u);
    press("phototls.sdr", 0u);
    status_now.flags &= ~FX_Z63_PT_F_RECORD_BUSY;
    run_ms(2000u);
    check(!last_report_flags && !value_of("phototls.sdr"),
          "a JPEG click during recording cannot resume the previous HEIF selection");

    /* After a restart the row already shows JPEG while the camera is in HLG:
     * choosing JPEG again must still leave HLG. */
    reset_module(1u);
    run_ms(4000u);
    press("phototls.sdr", 0u);
    check(tone_calls == 1u && last_tone_mode == PT_TONE_MODE_SDR &&
              value_of("phototls.sdr") == 0u,
          "JPEG leaves HLG");

    reset_module(1u);
    status_now.flags &= ~FX_Z63_PT_F_SDR_PREIMAGE;
    run_ms(4000u);
    check(!shown("phototls.sdr") && shown("phototls.raw"),
          "without the encode chain the HEIF row stays hidden");
    status_now.flags &= ~FX_Z63_PT_F_RAW_WIRED;
    run_ms(4000u);
    check(!shown("phototls.raw"),
          "without FX_Z63_PT_F_RAW_WIRED the RAW row stays hidden");
    status_now.flags |= FX_Z63_PT_F_RAW_WIRED | FX_Z63_PT_F_ROUTEB_PREIMAGE;
    status_now.flags &= ~FX_Z63_PT_F_PREIMAGE;
    run_ms(2500u);
    check(!shown("phototls.raw") && !shown("phototls.239") && !shown("phototls.xpan"),
          "without FX_Z63_PT_F_PREIMAGE RAW and both wide rows stay hidden");
    status_now.flags |= FX_Z63_PT_F_PREIMAGE;
    run_ms(2500u);
    check(shown("phototls.raw") && shown("phototls.239") && shown("phototls.xpan"),
          "restoring FX_Z63_PT_F_PREIMAGE restores RAW and wide rows");
    turn(FX_EVENT_ACTION, PT_ACTION_SDR_HEIF);
    run_ms(2500u);
    check(tone_calls == 0u, "direct HEIF action also needs the SDR preimage");

    reset_module(1u);
    run_ms(4000u);
    tone_result = FX_IO;
    press("phototls.sdr", 1u);
    check(last_report_flags == 0u && value_of("phototls.sdr") == 0u,
          "a refused tone write puts the row back to JPEG");
    tone_result = FX_OK;
    press("phototls.sdr", 1u);
    tone_result = FX_IO;
    press("phototls.sdr", 0u);
    check(!last_report_flags && !value_of("phototls.sdr") && restore_calls == 1u,
          "a failed JPEG transition cannot leave the old HEIF arm active");

    reset_module(1u);
    run_ms(4000u);
    tone_result = FX_INTEGRITY;
    press("phototls.sdr", 1u);
    check(restore_calls == 1u && !last_report_flags && !value_of("phototls.sdr"),
          "an unconfirmed first tone write requests recovery of any partial change");
}

static int routeb_is(uint32_t selector, uint32_t y, uint32_t h,
                     uint32_t num, uint32_t den)
{
    return last_routeb.selector == selector && last_routeb.roi_y == y &&
           last_routeb.roi_h == h && last_routeb.lv_num == num &&
           last_routeb.lv_den == den;
}

static void test_wide(void)
{
    reset_module(1u);
    run_ms(4000u);
    press("phototls.239", 1u);
    check(routeb_is(FX_Z63_PHOTO_TOOLS_AREA_239, 752u, 2528u, 239u, 100u) &&
              last_report_custom == FX_Z63_PHOTO_TOOLS_AREA_239 &&
              last_report_flags == (PT_REPORT_F_ROUTEB_ACTIVE |
                                    PT_REPORT_F_WIDE_DIRTY),
          "2.39:1 publishes its crop and selector");
    check(xmp_commit_calls == 1u && xmp_chunk_calls == 1u && xmp_bad == 0u &&
              xmp_committed_aspect == XMP_META_ASPECT_239_100,
          "2.39:1 uploads one complete XMP packet");
    check(xmp_received && xmp_packet[xmp_received - 1u] == '\0' &&
              strlen(xmp_packet) + 1u == xmp_received &&
              !strstr(xmp_packet, "<?xml ") &&
              strstr(xmp_packet, "</x:xmpmeta>\n<?xpacket end=\"w\"?>"),
          "XMP has one terminator after its trailer and no nested XML declaration");
    press("phototls.sdr", 1u);
    check(xmp_committed_aspect == XMP_META_ASPECT_239_100 && xmp_bad == 0u,
          "tone REPORT clearing the non-RAW packet republishes the crop");
    press("phototls.sdr", 0u);
    check(value_of("phototls.239") == 1u && value_of("phototls.xpan") == 0u,
          "only the 2.39:1 row is on");

    press("phototls.xpan", 1u);
    check(routeb_is(FX_Z63_PHOTO_TOOLS_AREA_6524, 900u, 2232u, 65u, 24u) &&
              last_report_custom == FX_Z63_PHOTO_TOOLS_AREA_6524 &&
              xmp_committed_aspect == XMP_META_ASPECT_65_24,
          "65:24 replaces 2.39:1");
    check(value_of("phototls.239") == 0u && value_of("phototls.xpan") == 1u,
          "only the 65:24 row is on");

    press("phototls.xpan", 0u);
    check(last_routeb.selector == 0u && last_report_custom == 0u &&
              last_report_flags == 0u,
          "switching 65:24 off withdraws the crop from the Port");
    check(value_of("phototls.239") == 0u && value_of("phototls.xpan") == 0u,
          "both wide rows are off");
    check(area_calls == 0u, "wide rows never write the stock image area");

    press("phototls.239", 1u);
    status_now.stock_area = FX_Z63_PHOTO_TOOLS_AREA_DX;
    run_ms(4000u);
    check(last_routeb.selector == 0u && last_report_custom == 0u &&
              value_of("phototls.239") == 0u,
          "choosing DX on the camera page cancels the wide crop");
    press("phototls.239", 1u);
    check(last_routeb.selector == 0u && value_of("phototls.239") == 0u,
          "a wide crop is refused on DX and the row goes back to off");

    reset_module(1u);
    run_ms(4000u);
    press("phototls.239", 1u);
    turn(FX_EVENT_ACTION, PT_ACTION_AREA_DX);
    run_ms(4000u);
    check(last_area == FX_Z63_PHOTO_TOOLS_AREA_DX && !last_routeb.selector &&
              !last_report_custom && !value_of("phototls.239"),
          "direct stock area change withdraws the independent crop");

    reset_module(1u);
    run_ms(4000u);
    report_result = FX_IO;
    press("phototls.239", 1u);
    check(routeb_calls && restore_calls == 1u && !last_routeb.selector &&
              !value_of("phototls.239"),
          "failed REPORT rolls back an already accepted crop once");

    reset_module(1u);
    run_ms(4000u);
    routeb_result = FX_CAPABILITY;
    press("phototls.239", 1u);
    check(last_report_custom == 0u && value_of("phototls.239") == 0u &&
              xmp_chunk_calls == 0u,
          "a crop the Port refuses leaves the row off");
    routeb_result = FX_OK;
    xmp_result = FX_BUSY;
    press("phototls.239", 1u);
    check(xmp_chunk_calls == 1u && !xmp_commit_calls && !xmp_committed_aspect,
          "a refused chunk is never committed");
    routeb_result = FX_CAPABILITY;
    press("phototls.239", 0u);
    check(last_report_custom == FX_Z63_PHOTO_TOOLS_AREA_239 &&
              value_of("phototls.239") == 1u,
          "a crop that could not be withdrawn is still shown as on");
}

/* With RAW uncropped on, the Port keeps the packet over a REPORT. */
static void test_wide_switch_with_raw(void)
{
    reset_module(1u);
    run_ms(4000u);
    press("phototls.raw", 1u);
    press("phototls.239", 1u);
    check((last_report_flags & PT_REPORT_F_RAW_UNCROPPED) &&
              xmp_committed_aspect == XMP_META_ASPECT_239_100,
          "RAW uncropped and 2.39:1 together upload the 2.39:1 packet");
    press("phototls.xpan", 1u);
    check(last_routeb.selector == FX_Z63_PHOTO_TOOLS_AREA_6524 && xmp_bad == 0u &&
              xmp_chunk_calls == 2u && xmp_commit_calls == 2u &&
              xmp_received <= FX_Z63_PHOTO_TOOLS_XMP_CHUNK &&
              xmp_committed_aspect == XMP_META_ASPECT_65_24,
          "changing to 65:24 replaces the packet as well");
    check(value_of("phototls.239") == 0u && value_of("phototls.xpan") == 1u,
          "only the new row is on");
}

static void test_refusals(void)
{
    reset_module(1u);
    status_now.flags &= ~(FX_Z63_PT_F_RAW_WIRED | FX_Z63_PT_F_ROUTEB_PREIMAGE);
    run_ms(4000u);
    turn(FX_EVENT_ACTION, PT_ACTION_RAW_TOGGLE);
    run_ms(2000u);
    turn(FX_EVENT_ACTION, PT_ACTION_WIDE_239);
    run_ms(2000u);
    check(!last_report_flags && !routeb_calls && !xmp_chunk_calls,
          "missing capture paths refuse direct RAW and wide actions");

    reset_module(1u);
    run_ms(4000u);
    turn(FX_EVENT_ACTION, PT_ACTION_RAW_TOGGLE);
    run_ms(2000u);
    check(last_report_flags == PT_REPORT_F_RAW_UNCROPPED, "wired RAW accepted");
    status_now.flags &= ~FX_Z63_PT_F_RAW_WIRED;
    run_ms(2500u);
    check(!last_report_flags, "losing full-frame capture withdraws RAW");

    reset_module(1u);
    run_ms(4000u);
    turn(FX_EVENT_ACTION, PT_ACTION_WIDE_239);
    run_ms(2000u);
    status_now.flags &= ~FX_Z63_PT_F_ROUTEB_PREIMAGE;
    run_ms(2500u);
    check(!last_routeb.selector && !last_report_custom, "losing wide capture withdraws the ROI");

    reset_module(1u);
    run_ms(4000u);
    report_result = FX_IO;
    turn(FX_EVENT_ACTION, PT_ACTION_SDR_JPEG);
    run_ms(3000u);
    check(tone_calls == 1u && restore_calls == 1u, "report failure after SDR requests RESTORE");

    reset_module(1u);
    status_now.tone_mode = UINT32_MAX;
    run_ms(4000u);
    check(!report_calls && !tone_calls, "unknown stock tone is never coerced to HLG");

    reset_module(1u);
    run_ms(4000u);
    status_now.stock_area = FX_Z63_PHOTO_TOOLS_AREA_DX;
    run_ms(2500u);
    press("phototls.raw", 1u);
    check(!(last_report_flags & PT_REPORT_F_RAW_UNCROPPED) &&
              value_of("phototls.raw") == 0u,
          "a stale RAW capability cannot expand a DX capture");

    reset_module(1u);
    status_now.flags &= ~FX_Z63_PT_F_ORDINARY;
    run_ms(4000u);
    press("phototls.sdr", 1u);
    check(tone_calls == 0u && last_report_flags == 0u &&
              value_of("phototls.sdr") == 0u,
          "HEIF is refused outside ordinary photo mode");

    reset_module(1u);
    tools_status_result = FX_CAPABILITY;
    run_ms(4000u);
    check(status_calls >= 1u && report_calls == 0u && gate_state == 1u &&
              !shown("phototls.raw"),
          "without STATUS nothing is published and the switch stays");

    reset_module(1u);
    status_now.flags &= ~FX_Z63_PT_F_ADMITTED;
    const uint32_t before = bad_requests;
    run_ms(4000u);
    check(bad_requests == before && !report_calls && !shown("phototls.raw"),
          "a valid but unadmitted STATUS waits without a module error");
    status_now.flags |= FX_Z63_PT_F_ADMITTED;
    run_ms(4000u);
    check(report_calls == 1u && shown("phototls.raw"), "admission restores the rows");

    reset_module(1u);
    status_now.reserved = 1u;
    run_ms(4000u);
    check(gate_state == 0u && report_calls == 0u,
          "a malformed STATUS switches the feature off");
}

static void test_switch_off(void)
{
    reset_module(1u);
    run_ms(4000u);
    press("phototls.239", 1u);
    press("phototls.gate", 0u);
    check(gate_state == 0u && restore_calls >= 1u &&
              last_routeb.selector == 0u && last_report_custom == 0u,
          "switching off restores the Port state");
    check(!shown("phototls.raw") && !shown("phototls.sdr") &&
              !shown("phototls.239") && !shown("phototls.xpan") &&
              shown("phototls.gate"),
          "switching off hides the camera page rows, not the switch");
    press("phototls.gate", 1u);
    check(shown("phototls.239") && value_of("phototls.239") == 0u &&
              last_routeb.selector == 0u,
          "switching on again starts from stock");
}

static void test_generation_restart_clears_staged_crop(void)
{
    reset_module(1u);
    run_ms(4000u);
    press("phototls.239", 1u);
    check(last_routeb.selector == FX_Z63_PHOTO_TOOLS_AREA_239 &&
              last_report_custom == FX_Z63_PHOTO_TOOLS_AREA_239,
          "a wide selection reaches the capture service before restart");

    /* Keep the Port's staged crop while replacing the plugin generation. */
    FxZ63PhotoToolsRouteB stale_routeb = last_routeb;
    uint32_t stale_custom = last_report_custom;
    preserve_previous_session = 1u;
    reset_module(1u);
    preserve_previous_session = 0u;
    last_routeb = stale_routeb;
    last_report_custom = stale_custom;
    run_ms(4000u);
    check(restore_calls >= 1u && !last_routeb.selector &&
              !last_report_custom && shown("phototls.239") &&
              shown("phototls.xpan") && !value_of("phototls.239") &&
              !value_of("phototls.xpan"),
          "a new generation clears the old crop before remounting rows");
    press("phototls.xpan", 1u);
    check(last_routeb.selector == FX_Z63_PHOTO_TOOLS_AREA_6524 &&
              last_report_custom == FX_Z63_PHOTO_TOOLS_AREA_6524,
          "wide selection works again after generation restart");
}

static void test_direct_wide_off_action(void)
{
    reset_module(1u);
    run_ms(4000u);
    turn(FX_EVENT_ACTION, PT_ACTION_WIDE_239);
    run_ms(2500u);
    check(last_routeb.selector == FX_Z63_PHOTO_TOOLS_AREA_239,
          "direct wide action arms the crop");
    turn(FX_EVENT_ACTION, PT_ACTION_WIDE_OFF);
    run_ms(2500u);
    check(!last_routeb.selector && !last_report_custom,
          "direct wide-off action withdraws the crop");
}

static void test_queued_off(void)
{
    reset_module(1u);
    run_ms(4000u);
    Row *raw = row_of("phototls.raw"), *wide = row_of("phototls.xpan");
    raw->event = wide->event = FX_Z63_MENU2_CONTROL_TOGGLE;
    raw->event_value = wide->event_value = 1u;
    unregister_busy = 10u;
    gate_state = 0u;
    run_ms(700u);
    check(unregister_busy && unregister_busy < 10u, "menu busy while retiring old rows");
    gate_state = 1u;
    run_ms(4000u);
    check(shown("phototls.raw") && shown("phototls.xpan") && !last_report_flags &&
              !last_routeb.selector && !value_of("phototls.raw") &&
              !value_of("phototls.xpan"), "unread RAW and wide clicks expire when disabled");
}

static void stop_now(void)
{
    for (uint32_t i = 0u; i < 60u; ++i)
        turn(FX_EVENT_STOP, 0u);
}

static void test_stop(void)
{
    reset_module(0u);
    for (uint32_t i = 0u; i < 3u; ++i)
        turn(FX_EVENT_TICK, 0u);
    stop_now();
    check(gate_set_calls == 0u && persist_calls == 0u && restore_calls == 0u,
          "stop during start-up writes nothing");

    reset_module(1u);
    run_ms(4000u);
    press("phototls.xpan", 1u);
    uint32_t gate_sets = gate_set_calls, persists = persist_calls;
    stop_now();
    check(restore_calls == 1u && last_routeb.selector == 0u,
          "stop restores the Port state");
    check(gate_set_calls == gate_sets && persist_calls == persists,
          "stop leaves the user's switch alone and does not save it as off");
    check(!row_of("phototls.raw")->used && !row_of("phototls.sdr")->used &&
              !row_of("phototls.239")->used && !row_of("phototls.xpan")->used,
          "stop removes the camera page rows");
    check(closed_tools == 1u && closed_menu == 1u && closed_gate == 1u,
          "stop closes each binding once");
    uint32_t sequence = exchange.request.sequence;
    stop_now();
    check(exchange.request.sequence == sequence, "a stopped plugin is silent");
}

static void test_stop_busy_unregister(void)
{
    reset_module(1u);
    m3_enabled = 1u;
    run_ms(4000u);
    m3_unreg_busy = 1u;
    unregister_busy = 1u;
    stop_now();
    check(m3_unreg_busy == 0u && m3_live == 0u,
          "STOP retries a busy v3 crop unregister");
    check(!row_of("phototls.raw")->used && !row_of("phototls.sdr")->used &&
              !row_of("phototls.239")->used && !row_of("phototls.xpan")->used,
          "STOP retries a busy native row unregister");
}

/* The Port checks the selected radio immediately, before the worker sees the event. */
static void native_pick(uint32_t slot, int stock_fx)
{
    m3_val[0] = !stock_fx && slot == 0u;
    m3_val[1] = !stock_fx && slot == 1u;
    m3_ev = (FxZ63Menu3Event){m3_h[slot], stock_fx ? FX_Z63_M3_EV_STOCK_SELECT : FX_Z63_M3_EV_MUTEX_SELECT,
                              2u, FX_Z63_M3_PAGE_PHOTO_AREA,
                              stock_fx ? 0x2c5bu : slot ? FX_Z63_M3_ROW_PHOTO_AREA_6524
                                                       : FX_Z63_M3_ROW_PHOTO_AREA_239,
                              1u, 0u, 0u};
    m3_ev_ready = 1u;
}

static void test_menu3_wide(void)
{
    reset_module(1u);
    m3_enabled = 1u;
    run_ms(4000u);
    check(m3_mutex_regs == 2u && m3_badge_regs == 1u && m3_live == 3u,
          "menu v3 registers 2 wide mutex options and 1 badge bind");
    check(!shown("phototls.239") && !shown("phototls.xpan") &&
              shown("phototls.sdr") && shown("phototls.raw"),
          "v2 wide rows hide while v3 is active and v2 SDR/RAW stay intact");
    uint32_t sv0 = m3_set_vals;
    run_ms(1000u);
    check(m3_set_vals == sv0 && m3_val[0] == 0u && m3_val[1] == 0u,
          "v3 SET_VALUE sync is idempotent when selection is unchanged");
    native_pick(0u, 0);
    run_ms(3000u);
    check(last_report_custom == FX_Z63_PHOTO_TOOLS_AREA_239 &&
              routeb_is(FX_Z63_PHOTO_TOOLS_AREA_239, 752u, 2528u, 239u, 100u) &&
              m3_val[0] == 1u && m3_val[1] == 0u && m3_set_vals > sv0,
          "v3 mutex select activates 2.39:1 and syncs checked state");
    press("phototls.raw", 1u);
    native_pick(1u, 0);
    run_ms(2000u);
    check(last_report_custom == FX_Z63_PHOTO_TOOLS_AREA_6524 &&
              routeb_is(FX_Z63_PHOTO_TOOLS_AREA_6524, 900u, 2232u, 65u, 24u) &&
              (last_report_flags & PT_REPORT_F_RAW_UNCROPPED) && !area_calls &&
              !m3_val[0] && m3_val[1],
          "v3 switch to 65:24 preserves full RAW and leaves the stock area alone");
    const uint32_t before_cancel = routeb_calls;
    routeb_result = FX_BUSY;
    native_pick(1u, 1);
    run_ms(1800u);
    check(routeb_calls >= before_cancel + 3u && last_routeb.selector && !m3_val[1],
          "a busy crop lock must not recheck 65:24 after a stock FX click");
    routeb_result = FX_OK;
    run_ms(2000u);
    check(!last_routeb.selector && !last_report_custom && !m3_val[0] && !m3_val[1] &&
              gate_state && !area_calls && (last_report_flags & PT_REPORT_F_RAW_UNCROPPED),
          "v3 stock select withdraws wide crop and clears checked state");

    native_pick(1u, 0);
    routeb_result = FX_CAPABILITY;
    run_ms(2000u);
    check(!m3_ev_ready && !last_routeb.selector && !last_report_custom &&
              !m3_val[0] && !m3_val[1] && gate_state,
          "a refused wide selection restores the stock checkmark without disabling the gate");
    routeb_result = FX_OK;
    uint32_t old_handle = m3_h[0];
    press("phototls.gate", 0u);
    run_ms(1500u);
    check(m3_live == 0u && m3_unregs == 3u,
          "switching off unregisters all 3 v3 bindings");
    /* UNREGISTER retires the handle, but only DETACH discards the token's queue. */
    m3_ev = (FxZ63Menu3Event){old_handle, FX_Z63_M3_EV_MUTEX_SELECT, 2u,
                              FX_Z63_M3_PAGE_PHOTO_AREA,
                              FX_Z63_M3_ROW_PHOTO_AREA_239, 1u, 0u, 0u};
    m3_ev_ready = 1u;
    uint32_t calls = routeb_calls;
    press("phototls.gate", 1u);
    run_ms(2000u);
    check(m3_live == 3u, "switching back on restores v3 bindings");
    check(!m3_overwrote_pick && !m3_ev_ready, "drain native clicks before writing checkmarks");
    check(routeb_calls == calls && !last_report_custom && !m3_val[0] && !m3_val[1],
          "a retired handle cannot restore a crop after a gate cycle");

    /* FX was picked while the first reply was still on its way to the worker. */
    m3_overwrote_pick = 0u;
    native_pick(0u, 0);
    for (unsigned i = 0; i < 50u && m3_ev_ready; ++i) turn(FX_EVENT_TICK, 0u);
    check(!m3_ev_ready, "the first native pick has been delivered");
    native_pick(0u, 1);
    uint32_t chunks = xmp_chunk_calls;
    run_ms(2000u);
    check(!m3_ev_ready && !m3_overwrote_pick && xmp_chunk_calls == chunks &&
              !last_report_custom && !m3_val[0] && !m3_val[1] && gate_state,
          "a queued stock pick supersedes the wide click before publishing a crop");

    m3_set_busy = 1u;
    native_pick(0u, 0);
    for (unsigned i = 0; i < 100u && m3_set_busy; ++i) turn(FX_EVENT_TICK, 0u);
    check(!m3_set_busy, "v3 checkmark update hit the busy menu");
    native_pick(1u, 0);
    run_ms(2000u);
    check(!m3_overwrote_pick && !m3_ev_ready && !m3_val[0] && m3_val[1] &&
              last_report_custom == FX_Z63_PHOTO_TOOLS_AREA_6524 && !area_calls,
          "busy checkmark retries consume any newer pick first");

    m3_overwrote_pick = 0u;
    sv0 = m3_set_vals;
    native_pick(1u, 1);
    for (unsigned i = 0; i < 100u && m3_set_vals == sv0; ++i) turn(FX_EVENT_TICK, 0u);
    check(m3_set_vals == sv0 + 1u && !m3_ev_ready, "only the first checkmark has been sent");
    native_pick(1u, 0);
    run_ms(2000u);
    check(!m3_overwrote_pick && !m3_ev_ready && m3_val[1] &&
              last_report_custom == FX_Z63_PHOTO_TOOLS_AREA_6524,
          "a click between the two checkmark writes takes precedence");

    /* The Port may already have removed the badge when UNREGISTER reaches it. */
    m3_h[2] = 0u;
    --m3_live;
    status_now.stock_area = FX_Z63_PHOTO_TOOLS_AREA_DX;
    run_ms(2500u);
    check(!m3_live && !last_routeb.selector && !last_report_custom && !area_calls,
          "DX retires both wide rows even if the badge is already gone");
    status_now.stock_area = FX_Z63_PHOTO_TOOLS_AREA_FX;
    run_ms(2500u);
    check(m3_live == 3u && !m3_val[0] && !m3_val[1] && !last_report_custom,
          "returning to FX restores the choices without restoring a crop");
    stop_now();
    check(m3_live == 0u, "stop unregisters all 3 v3 bindings");
}

static void test_interrupted_wide(void)
{
    reset_module(1u);
    m3_enabled = 1u;
    run_ms(4000u);
    press("phototls.raw", 1u);
    native_pick(1u, 0);
    run_ms(2500u);
    check(m3_val[1] && last_routeb.selector && last_report_custom, "65:24 active before revocation");
    /* A gate cycle between polls revokes the Port crop and admission. */
    last_routeb.selector = last_report_custom = last_report_flags = 0u;
    xmp_clear();
    status_now.flags &= ~(FX_Z63_PT_F_ADMITTED | FX_Z63_PT_F_SDR_CONFIRMED);
    uint32_t calls = status_calls;
    for (unsigned i = 0; i < 100u && calls == status_calls; ++i) turn(FX_EVENT_TICK, 0u);
    status_now.flags |= FX_Z63_PT_F_ADMITTED | FX_Z63_PT_F_SDR_CONFIRMED;
    run_ms(4000u);
    check(status_calls > calls && m3_live == 3u && !m3_val[1] && !m3_val[0] &&
              gate_state && !gate_set_calls && !persist_calls && !area_calls && !tone_calls &&
              !value_of("phototls.raw") && !last_report_custom && !last_report_flags && !last_routeb.selector,
          "revoked admission cannot leave a phantom 65:24 or RAW checkmark");
    native_pick(1u, 0);
    run_ms(2500u);
    check(m3_val[1] && last_report_custom == FX_Z63_PHOTO_TOOLS_AREA_6524 &&
              last_routeb.selector == last_report_custom, "a fresh choice after re-enable works");
}

int main(void)
{
    test_capability_and_default_off();
    test_rows_and_raw();
    test_sdr_ack();
    test_sdr_busy_hide();
    test_sdr();
    test_wide();
    test_wide_switch_with_raw();
    test_refusals();
    test_switch_off();
    test_generation_restart_clears_staged_crop();
    test_direct_wide_off_action();
    test_queued_off();
    test_interrupted_wide();
    test_stop();
    test_stop_busy_unregister();
    test_menu3_wide();
    check(bad_requests == 0u, "every request was well formed and in sequence");
    printf("SUMMARY %u/%u passed\n", checks - failures, checks);
    return failures == 0u ? 0 : 1;
}
