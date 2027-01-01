/* Exercise the SDR selector and switch against the Port service contract.
 * The mock advertises legacy capabilities but rejects every crop request. */
#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "photo_tools_policy.h"
#include "photo_tools_protocol.h"
#include "fenestra_z63_menu3.h"
#include <stddef.h>

#include <stdio.h>
#include <string.h>

#define TOOLS_TOKEN UINT64_C(0x1111)
#define MENU_TOKEN UINT64_C(0x2222)
#define CONFIG_TOKEN UINT64_C(0x4444)
static FxZ63CardConfigRecord saved_cfg;
static uint32_t cfg_writes, cfg_busy;
#define GATE_TOKEN UINT64_C(0x3333)
#define ROW_COUNT 8u

extern int fenestra_module_entry(const FxModuleServices *);

/* The plugin REPORT flag values must match the SDK contract. */
_Static_assert(FX_Z63_PT_R_SDR_HEIF == PT_REPORT_F_SDR_HEIF &&
               FX_Z63_PT_R_RAW_UNCROPPED == PT_REPORT_F_RAW_UNCROPPED &&
               FX_Z63_PT_R_ROUTEB_ACTIVE == PT_REPORT_F_ROUTEB_ACTIVE &&
               FX_Z63_PT_R_WIDE_DIRTY == PT_REPORT_F_WIDE_DIRTY &&
               FX_Z63_PT_R_SDR_READY == PT_REPORT_F_SDR_READY &&
               FX_Z63_PT_R_SDR_ULTRA == PT_REPORT_F_SDR_ULTRA &&
               FX_Z63_PT_R_SDR_BURST == PT_REPORT_F_SDR_BURST &&
               FX_Z63_PT_F_SDR_BURST == 0x8000u && FX_Z63_PT_R_SDR_BURST == 0x40u,
               "plugin REPORT flag values match the SDK");

typedef struct {
    char id[FX_Z63_MENU2_ID_BYTES];
    uint32_t used, place, control, value, visible, event, event_value, option_count;
    uint16_t options[FX_Z63_MENU2_OPTIONS][FX_Z63_MENU2_OPTION_UTF16];
} Row;

static FxServiceModule api;
static FxServiceExchange exchange;
static FxZ63PhotoToolsStatus status_now;
static Row rows[ROW_COUNT];
static uint32_t generation = 1u;
static uint32_t current_time = 1000u, delay_ms = 20u, immediate;
static uint32_t failures, checks;

static uint32_t gate_state, gate_set_calls, persist_calls;
static uint32_t status_calls, tone_calls, restore_calls, report_calls, last_tone_mode;
static uint32_t forbidden_calls, sdr_unregister_busy;
static uint32_t last_report_flags, last_report_area, last_report_custom;
static uint32_t bad_requests, closed_tools, closed_menu, closed_gate;
static uint32_t sdr_update_busy;
static FxResult tools_status_result, tone_result, restore_result, report_result;

static void check(int condition, const char *name)
{
    ++checks;
    if (!condition)
        ++failures;
    printf("%s %s\n", condition ? "PASS" : "FAIL", name);
}

static void reset_module(uint32_t gate_on)
{
    memset(&api, 0, sizeof(api));
    memset(&exchange, 0, sizeof(exchange));
    memset(&status_now, 0, sizeof(status_now));
    memset(rows, 0, sizeof(rows));
    memset(&saved_cfg, 0, sizeof(saved_cfg));
    cfg_writes = cfg_busy = 0u;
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
    status_calls = tone_calls = restore_calls = report_calls = sdr_unregister_busy = 0u;
    last_tone_mode = UINT32_MAX;
    last_report_flags = 0u;
    last_report_area = last_report_custom = UINT32_MAX;
    closed_tools = closed_menu = closed_gate = 0u;
    sdr_update_busy = 0u;
    tools_status_result = tone_result = restore_result = report_result = FX_OK;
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
        if (report.sdr_ack != ((report.flags & FX_Z63_PT_R_SDR_HEIF) ? FX_Z63_PT_F_SDR_CONFIRMED : 0u) ||
            (report.flags & ~(FX_Z63_PT_R_SDR_HEIF | FX_Z63_PT_R_SDR_READY |
                              FX_Z63_PT_R_SDR_ULTRA | FX_Z63_PT_R_SDR_BURST)) ||
            ((report.flags & FX_Z63_PT_R_SDR_BURST) &&
                (!(status_now.flags & FX_Z63_PT_F_SDR_BURST) ||
                 (status_now.flags & (FX_Z63_PT_F_ORDINARY | FX_Z63_PT_F_RECORD_BUSY)) ||
                 status_now.release_mode < 3u || status_now.release_mode > 6u ||
                 (report.flags & 0x11u) != 0x11u)) ||
            ((report.flags & FX_Z63_PT_R_SDR_ULTRA) && (!(status_now.flags & FX_Z63_PT_F_SDR_ULTRA) ||
                !(report.flags & FX_Z63_PT_R_SDR_HEIF))) ||
            report.selected_custom || report.wide_stage || report.wide_failed_stage) {
            ++forbidden_calls;
            return;
        }
        if (report_result != FX_OK) {
            reply->result = (uint32_t)report_result;
            return;
        }
        last_report_flags = report.flags;
        last_report_area = report.image_area;
        last_report_custom = report.selected_custom;
        reply->result = (uint32_t)report_result;
        return;
    }
    if (op == FX_Z63_PHOTO_TOOLS_RESTORE) {
        ++restore_calls;
        reply->result = (uint32_t)restore_result;
        if (reply->result == FX_OK) {
            last_report_flags = 0u;
            last_report_custom = 0u;
        }
        return;
    }
    /* Includes WRITE_AREA, ROUTEB_CONFIG and both XMP operations. */
    ++forbidden_calls;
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
        ++forbidden_calls;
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
        if (!strcmp(item.id, "phototls.gate")) {
            if (item.place != FX_Z63_MENU_PLACE_CAT_PHOTO ||
                memcmp(item.title_zh, u"SDR HEIF", sizeof(u"SDR HEIF")) ||
                memcmp(item.title_en, u"SDR HEIF", sizeof(u"SDR HEIF")))
                ++bad_requests;
        } else if (strcmp(item.id, "phototls.sdr") ||
                   item.place != FX_Z63_MENU_PLACE_NATIVE_PHOTO_TONE ||
                   item.control != FX_Z63_MENU2_CONTROL_CHOICE ||
                   item.option_count != ((status_now.flags & FX_Z63_PT_F_SDR_ULTRA) ? 3u : 2u)) {
            ++forbidden_calls;
        }
        for (uint32_t i = 0u; i < ROW_COUNT; ++i) {
            if (rows[i].used)
                continue;
            memcpy(rows[i].id, item.id, sizeof(rows[i].id));
            rows[i].used = 1u;
            rows[i].place = item.place;
            rows[i].control = item.control;
            rows[i].option_count = item.option_count;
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
        if (sdr_unregister_busy && !strcmp(row->id, "phototls.sdr")) {
            --sdr_unregister_busy;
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
        else if (!strcmp(name, FX_Z63_CARD_CONFIG_BINDING) && version == FX_Z63_CARD_CONFIG_VERSION)
            token = CONFIG_TOKEN;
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
        if (request->arg[1] == CONFIG_TOKEN) {
            if (request->bytes != sizeof(saved_cfg)) ++bad_requests;
            if (request->arg[2] == FX_Z63_CARD_CONFIG_WRITE) {
                if (cfg_busy) {
                    --cfg_busy;
                    reply.result = FX_INTERRUPTED;
                } else {
                    memcpy(&saved_cfg, request->data, sizeof(saved_cfg));
                    ++cfg_writes;
                    reply.result = FX_OK;
                }
            } else if (request->arg[2] == FX_Z63_CARD_CONFIG_READ) {
                reply.result = saved_cfg.bytes ? FX_OK : FX_EMPTY;
                memcpy(reply.data, &saved_cfg, sizeof(saved_cfg));
                reply.bytes = sizeof(saved_cfg);
            } else ++bad_requests;
        } else if (request->arg[1] == TOOLS_TOKEN)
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
    if (!immediate || exchange.request.sequence == previous || exchange.reply.result != FX_OK)
        current_time += delay_ms;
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
    check(tone_calls == 0u && !restore_calls && !report_calls && !forbidden_calls &&
              gate_set_calls == 0u && persist_calls == 0u,
          "default off performs no policy or card write");

    press("phototls.gate", 1u);
    check(gate_state == 1u && persist_calls == 1u,
          "the switch turns the feature on and saves it once");
    check(shown("phototls.sdr") && !forbidden_calls,
          "switching on adds only the SDR selector");
}

static void test_sdr_only(void)
{
    static const uint32_t legacy[] = {
        PT_ACTION_AREA_FX, PT_ACTION_AREA_DX, PT_ACTION_AREA_16_9, PT_ACTION_AREA_1_1,
        PT_ACTION_RAW_TOGGLE, PT_ACTION_WIDE_239, PT_ACTION_WIDE_6524,
        PT_ACTION_AREA_ENTER, PT_ACTION_WIDE_OFF
    };
    reset_module(1u);
    run_ms(4000u);
    uint32_t live = 0u;
    for (uint32_t i = 0u; i < ROW_COUNT; ++i) live += rows[i].used;
    check(live == 2u && shown("phototls.sdr") && shown("phototls.gate") &&
          !row_of("phototls.raw")->used && !row_of("phototls.239")->used &&
          !row_of("phototls.xpan")->used && !forbidden_calls,
          "a saved gate with full legacy capabilities registers just SDR and its switch");
    check(report_calls == 1u && !last_report_flags && !last_report_custom &&
          last_report_area == FX_Z63_PHOTO_TOOLS_AREA_FX, "initial REPORT uses stock FX");
    press("phototls.sdr", 1u);
    const uint32_t reports = report_calls;
    for (size_t i = 0u; i < sizeof(legacy) / sizeof(legacy[0]); ++i) {
        turn(FX_EVENT_ACTION, legacy[i]);
        run_ms(2000u);
        check(!forbidden_calls && !restore_calls && tone_calls == 1u && cfg_writes == 1u &&
              reports == report_calls && !last_report_custom &&
              last_report_flags == (PT_REPORT_F_SDR_HEIF | PT_REPORT_F_SDR_READY),
              "a retired direct action leaves the chosen HEIF and stock area alone");
    }
    status_now.stock_area = FX_Z63_PHOTO_TOOLS_AREA_DX;
    run_ms(2500u);
    check(last_report_area == FX_Z63_PHOTO_TOOLS_AREA_DX &&
          (last_report_flags & PT_REPORT_F_SDR_READY) && !forbidden_calls,
          "stock DX is mirrored without requesting an area change");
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

static void test_sdr_pick_during_high_speed(void)
{
    const uint32_t chosen = PT_REPORT_F_SDR_HEIF;
    for (uint32_t release = 3u; release <= 6u; ++release) {
        reset_module(1u);
        status_now.tone_mode = PT_TONE_MODE_SDR;
        status_now.release_mode = release;
        status_now.flags &= ~FX_Z63_PT_F_ORDINARY;
        run_ms(4000u);
        press("phototls.sdr", 1u);
        check(value_of("phototls.sdr") == 1u && last_report_flags == chosen &&
              option_is("HEIF停:高速帧") && !tone_calls,
              "high-speed pick keeps HEIF paused, without touching stock tone or arming");
        status_now.release_mode = 0u;
        status_now.flags |= FX_Z63_PT_F_ORDINARY;
        run_ms(3000u);
        check(last_report_flags == (chosen | PT_REPORT_F_SDR_READY) && option_is("HEIF"),
              "ordinary release resumes a paused choice");
        status_now.release_mode = release;
        status_now.flags &= ~FX_Z63_PT_F_ORDINARY;
        run_ms(3000u);
        press("phototls.sdr", 0u);
        status_now.release_mode = 0u;
        status_now.flags |= FX_Z63_PT_F_ORDINARY;
        run_ms(3000u);
        check(!value_of("phototls.sdr") && !last_report_flags,
              "JPEG reverses a paused choice before leaving the burst mode");
    }
}

static void test_sdr_burst(void)
{
    for (uint32_t speed = 3u; speed <= 6u; ++speed) {
        reset_module(1u);
        status_now.flags &= ~FX_Z63_PT_F_ORDINARY;
        status_now.flags |= FX_Z63_PT_F_SDR_BURST | FX_Z63_PT_F_SDR_ULTRA;
        status_now.release_mode = speed;
        status_now.tone_mode = PT_TONE_MODE_SDR;
        run_ms(4000u);
        check(!last_report_flags && !cfg_writes, "burst support alone never arms HEIF");
        press("phototls.sdr", 1u);
        check(last_report_flags == 0x51u && option_is("HEIF") && !tone_calls &&
              saved_cfg.record[4] == 1u, "burst HEIF requires explicit READY and BURST");
        press("phototls.sdr", 2u);
        Row *row = row_of("phototls.sdr");
        check(last_report_flags == 0x71u && row->value == 2u && !tone_calls &&
              !memcmp(row->options[2], u"HEIF 超精细", sizeof(u"HEIF 超精细")) &&
              saved_cfg.record[4] == 2u && cfg_writes == 2u, "burst Ultra keeps its card preference");
        FxZ63CardConfigRecord kept = saved_cfg;
        status_now.flags |= FX_Z63_PT_F_RECORD_BUSY;
        run_ms(2000u);
        check(last_report_flags == 0x21u && row->value == 2u && option_is("HEIF停:录像中") &&
              !memcmp(row->options[2], u"超精细停:录像中", sizeof(u"超精细停:录像中")),
              "recording drops both READY and BURST");
        status_now.flags &= ~(FX_Z63_PT_F_RECORD_BUSY | FX_Z63_PT_F_SDR_BURST);
        run_ms(2000u);
        check(last_report_flags == 0x21u && option_is("HEIF停:高速帧") &&
              !memcmp(row->options[2], u"超精细停:高速帧", sizeof(u"超精细停:高速帧")),
              "lost burst support pauses both HEIF options");
        status_now.flags |= FX_Z63_PT_F_SDR_BURST;
        run_ms(2000u);
        check(last_report_flags == 0x71u && option_is("HEIF") && cfg_writes == 2u,
              "temporary pause ends without another pick or card write");
        status_now.flags |= FX_Z63_PT_F_ORDINARY;
        status_now.release_mode = 2u;
        run_ms(2000u);
        check(last_report_flags == 0x31u && row->value == 2u && !tone_calls && cfg_writes == 2u,
              "ordinary release clears BURST but retains Ultra");
        status_now.release_mode = speed;
        status_now.flags &= ~FX_Z63_PT_F_ORDINARY;
        run_ms(2000u);
        check(last_report_flags == 0x71u && row->value == 2u, "returning to burst reauthorizes it");
        press("phototls.sdr", 1u);
        press("phototls.sdr", 0u);
        check(!last_report_flags && !row->value && !tone_calls && cfg_writes == 4u &&
              !saved_cfg.record[4], "burst JPEG cancels the choice without a tone write");

        reset_module(1u);
        saved_cfg = kept;
        status_now.flags &= ~FX_Z63_PT_F_ORDINARY;
        status_now.flags |= FX_Z63_PT_F_SDR_BURST | FX_Z63_PT_F_SDR_ULTRA;
        status_now.release_mode = speed;
        status_now.tone_mode = PT_TONE_MODE_SDR;
        run_ms(4000u);
        check(last_report_flags == 0x71u && !tone_calls && !cfg_writes,
              "cold boot in burst restores a confirmed Ultra choice");
        status_now.flags &= ~FX_Z63_PT_F_SDR_CONFIRMED;
        run_ms(2000u);
        check(!last_report_flags && !shown("phototls.sdr") && !tone_calls,
              "BURST cannot bypass RAW-only or a missing route");
        status_now.flags |= FX_Z63_PT_F_SDR_CONFIRMED;
        run_ms(2000u);
        check(!last_report_flags && !value_of("phototls.sdr"), "a revoked route stays disarmed");
    }
}

static void test_burst_report_retry(void)
{
    reset_module(1u);
    status_now.tone_mode = PT_TONE_MODE_SDR;
    status_now.flags |= FX_Z63_PT_F_SDR_BURST | FX_Z63_PT_F_SDR_ULTRA;
    status_now.flags &= ~FX_Z63_PT_F_ORDINARY;
    status_now.release_mode = 6u;
    run_ms(4000u);
    Row *row = row_of("phototls.sdr");
    row->event = 1u;
    row->event_value = 2u;
    uint32_t before = report_calls;
    report_result = FX_BUSY;
    for (unsigned i = 0u; i < 120u && report_calls == before; ++i)
        turn(FX_EVENT_TICK, 0u);
    check(report_calls == before + 1u && !cfg_writes, "no saved choice on a busy burst report");
    status_now.flags |= FX_Z63_PT_F_ORDINARY;
    status_now.release_mode = 1u;
    report_result = FX_OK;
    run_ms(3000u);
    check(last_report_flags == 0x31u && cfg_writes == 1u && saved_cfg.record[4] == 2u &&
          row->value == 2u && !tone_calls && !restore_calls,
          "a busy burst report retries against the current ordinary mode");
    status_now.flags &= ~FX_Z63_PT_F_ORDINARY;
    status_now.release_mode = 3u;
    run_ms(2000u);
    report_result = FX_BUSY;
    before = report_calls;
    for (unsigned i = 0u; i < 180u && !restore_calls; ++i)
        turn(i ? FX_EVENT_TICK : FX_EVENT_ACTION, i ? 0u : PT_ACTION_SDR_HEIF);
    check(report_calls == before + 3u && restore_calls == 1u && cfg_writes == 1u,
          "persistent busy stops after three REPORT attempts without committing the new choice");
    report_result = FX_OK;
    run_ms(2000u);
    check(!last_report_flags && !row->value, "exhausted REPORT retries revert to JPEG");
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

    status_now.stock_area = FX_Z63_PHOTO_TOOLS_AREA_DX;
    run_ms(2500u);
    report_result = FX_INTERRUPTED;
    row->event = 1u;
    row->event_value = 1u;
    uint32_t before = report_calls;
    for (unsigned i = 0u; i < 120u && report_calls == before; ++i)
        turn(FX_EVENT_TICK, 0u);
    report_result = FX_OK;
    run_ms(3000u);
    check(report_calls >= before + 2u && !(last_report_flags & PT_REPORT_F_SDR_HEIF) &&
              !row->value && !restore_calls && !last_report_custom &&
              last_report_area == FX_Z63_PHOTO_TOOLS_AREA_DX,
          "a superseded HEIF report leaves stock DX intact");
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
    check(!shown("phototls.sdr") && !shown("phototls.raw") && !tone_calls && !last_report_flags,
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
    check(!shown("phototls.sdr") && !shown("phototls.raw"),
          "without the encode chain the HEIF row stays hidden");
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

static void test_refusals(void)
{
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
    check(last_report_area == FX_Z63_PHOTO_TOOLS_AREA_DX && !last_report_flags,
          "stock DX remains unchanged without a format selection");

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
              !shown("phototls.sdr"),
          "without STATUS nothing is published and the switch stays");

    reset_module(1u);
    status_now.flags &= ~FX_Z63_PT_F_ADMITTED;
    const uint32_t before = bad_requests;
    run_ms(4000u);
    check(bad_requests == before && !report_calls && !shown("phototls.sdr"),
          "a valid but unadmitted STATUS waits without a module error");
    status_now.flags |= FX_Z63_PT_F_ADMITTED;
    run_ms(4000u);
    check(report_calls == 1u && shown("phototls.sdr"), "admission restores the rows");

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
    press("phototls.sdr", 1u);
    press("phototls.gate", 0u);
    check(gate_state == 0u && restore_calls >= 1u &&
              last_report_flags == 0u && last_report_custom == 0u,
          "switching off restores the Port state");
    check(!shown("phototls.raw") && !shown("phototls.sdr") &&
              !shown("phototls.239") && !shown("phototls.xpan") &&
              shown("phototls.gate"),
          "switching off hides the camera page rows, not the switch");
    press("phototls.gate", 1u);
    check(shown("phototls.sdr") && !value_of("phototls.sdr") && !last_report_flags &&
          !forbidden_calls, "switching on again starts from stock without crop requests");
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
    for (uint32_t i = 0u; i < 100u && !row_of("phototls.sdr")->used; ++i)
        turn(FX_EVENT_TICK, 0u);
    check(row_of("phototls.sdr")->used != 0u, "SDR register reply in flight");
    sdr_unregister_busy = 1u;
    stop_now();
    check(!sdr_unregister_busy && !row_of("phototls.sdr")->used && closed_menu == 1u,
          "stop absorbs an in-flight SDR registration and retries a busy unregister");

    reset_module(1u);
    run_ms(4000u);
    press("phototls.sdr", 1u);
    uint32_t gate_sets = gate_set_calls, persists = persist_calls;
    stop_now();
    check(restore_calls == 1u && last_report_flags == 0u,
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

/* Once MENU2 delivers an SDR activation, preserve all five exchanges while
 * allowing the worker to use its existing successful-reply burst. */
static void test_sdr_continuation(uint32_t delay, uint32_t burst)
{
    static const uint32_t ops[] = {
        FX_Z63_GATE_GET, FX_Z63_PHOTO_TOOLS_STATUS, FX_Z63_PHOTO_TOOLS_WRITE_TONE,
        FX_Z63_PHOTO_TOOLS_STATUS, FX_Z63_PHOTO_TOOLS_REPORT,
    };
    reset_module(1u);
    status_now.tone_mode = PT_TONE_MODE_SDR;
    run_ms(4000u);
    delay_ms = delay;
    immediate = burst;
    Row *row = row_of("phototls.sdr");
    row->event = row->event_value = 1u;
    for (unsigned i = 0; i < 96u && row->event; ++i)
        turn(FX_EVENT_TICK, 0u);
    int ordered = !row->event && row->visible && !tone_calls;
    for (unsigned i = 0; i < 5u; ++i) {
        uint32_t seq = exchange.request.sequence;
        turn(FX_EVENT_TICK, 0u);
        ordered &= exchange.request.sequence == seq + 1u &&
                   exchange.request.arg[1] == (i ? TOOLS_TOKEN : GATE_TOKEN) &&
                   exchange.request.arg[2] == ops[i] && exchange.reply.result == FX_OK &&
                   !!(last_report_flags & PT_REPORT_F_SDR_READY) == (i == 4u);
    }
    check(ordered && tone_calls == 1u, "SDR click advances gate/status/tone/status/report without an idle turn");
    stop_now();
    immediate = 0u;
    delay_ms = 20u;
}

static void test_slow_poll(uint32_t delay, uint32_t burst)
{
    reset_module(1u);
    status_now.tone_mode = PT_TONE_MODE_SDR;
    run_ms(4000u);
    delay_ms = delay;
    immediate = burst;
    Row *sdr = row_of("phototls.sdr");
    sdr->event = sdr->event_value = 1u;
    uint32_t start = current_time, seq = exchange.request.sequence;
    unsigned i = 0u;
    while (i < 96u && !(last_report_flags & PT_REPORT_F_SDR_READY)) {
        turn(FX_EVENT_TICK, 0u);
        ++i;
    }
    printf("POLL delay=%u immediate=%u turns=%u requests=%u elapsed=%u ready=%u\n",
           delay, burst, i, exchange.request.sequence - seq, current_time - start,
           !!(last_report_flags & PT_REPORT_F_SDR_READY));
    check(!sdr->event && tone_calls == 1u && (last_report_flags & PT_REPORT_F_SDR_READY),
          "HEIF is applied once under delayed scheduling");
    uint32_t before = status_calls;
    for (i = 0u; i < 96u; ++i) turn(FX_EVENT_TICK, 0u);
    check(!forbidden_calls && status_calls > before + 1u, "status advances without area events");
    before = status_calls;
    status_now.flags &= ~FX_Z63_PT_F_SDR_CONFIRMED;
    sdr_update_busy = 100u;
    for (i = 0u; i < 96u; ++i) turn(FX_EVENT_TICK, 0u);
    check(sdr_update_busy < 99u && status_calls > before + 2u,
          "a busy menu cannot block periodic status checks");
    sdr_update_busy = 0u;
    gate_state = 0u;
    sdr->event = sdr->event_value = 1u;
    before = tone_calls;
    for (i = 0u; i < 96u; ++i) turn(FX_EVENT_TICK, 0u);
    check(tone_calls == before && !shown("phototls.sdr") && !value_of("phototls.gate"),
          "closed gate prevents queued writes and hides the selector");
    stop_now();
    check(closed_tools == 1u && closed_gate == 1u && closed_menu == 1u,
          "delayed stop closes each service once");
    immediate = 0u;
    delay_ms = 20u;
}

static void boot_ultra(const FxZ63CardConfigRecord *cfg, int supported)
{
    reset_module(1u);
    if (cfg) saved_cfg = *cfg;
    if (supported) status_now.flags |= FX_Z63_PT_F_SDR_ULTRA;
    status_now.tone_mode = PT_TONE_MODE_SDR;
    run_ms(4000u);
}

static void test_sdr_ultra(void)
{
    const uint32_t regular = PT_REPORT_F_SDR_HEIF | PT_REPORT_F_SDR_READY;
    const uint32_t ultra = regular | PT_REPORT_F_SDR_ULTRA;
    boot_ultra(0, 1);
    Row *row = row_of("phototls.sdr");
    check(row->option_count == 3u && !row->value && !last_report_flags &&
          !memcmp(row->options[2], u"HEIF 超精细", sizeof(u"HEIF 超精细")), "three SDR choices, JPEG by default");
    cfg_busy = 1u;
    press("phototls.sdr", 2u);
    check(!forbidden_calls && !bad_requests && row->value == 2u && last_report_flags == ultra &&
          cfg_writes == 1u && !memcmp(saved_cfg.record, "SDR1", 4u) && saved_cfg.record[4] == 2u &&
          saved_cfg.record[5] == 253u, "Ultra is committed and saved after a card retry");
    FxZ63CardConfigRecord kept = saved_cfg;
    boot_ultra(&kept, 1);
    check(value_of("phototls.sdr") == 2u && last_report_flags == ultra && !tone_calls && !cfg_writes,
          "cold boot restores Ultra through REPORT without rewriting the stock tone");
    status_now.flags |= FX_Z63_PT_F_RECORD_BUSY;
    run_ms(1500u);
    check(last_report_flags == (ultra & ~PT_REPORT_F_SDR_READY) && !cfg_writes, "recording pauses Ultra");
    status_now.flags &= ~FX_Z63_PT_F_RECORD_BUSY;
    run_ms(1500u);
    check(last_report_flags == ultra, "Ultra resumes after recording");
    press("phototls.sdr", 1u);
    check(last_report_flags == regular && saved_cfg.record[4] == 1u && saved_cfg.record[5] == 254u,
          "return to ordinary HEIF clears Ultra and keeps the old record format");
    FxZ63CardConfigRecord ordinary = saved_cfg;
    boot_ultra(&ordinary, 1);
    check(last_report_flags == regular && !tone_calls && !cfg_writes, "read old HEIF on a new Port");
    status_now.flags &= ~FX_Z63_PT_F_ORDINARY;
    status_now.release_mode = 4u;
    press("phototls.sdr", 2u);
    check(last_report_flags == (ultra & ~PT_REPORT_F_SDR_READY) && saved_cfg.record[4] == 2u &&
          !tone_calls, "burst selection saves Ultra without arming it");
    status_now.flags |= FX_Z63_PT_F_ORDINARY;
    status_now.release_mode = 1u;
    run_ms(1500u);
    check(last_report_flags == ultra, "Ultra resumes after burst");
    press("phototls.sdr", 0u);
    check(!last_report_flags && !saved_cfg.record[4] && saved_cfg.record[5] == 255u, "JPEG clears Ultra");
    boot_ultra(&kept, 0);
    row = row_of("phototls.sdr");
    check(row->option_count == 2u && !row->options[2][0] && !row->value && !last_report_flags &&
          !cfg_writes && !tone_calls && !forbidden_calls, "old Port ignores Ultra, leaves saved record intact");
    row->event = 1u; row->event_value = 2u;
    run_ms(1500u);
    check(!tone_calls && !last_report_flags && !cfg_writes, "old Port rejects a stale third choice");
    press("phototls.sdr", 1u);
    check(last_report_flags == regular && saved_cfg.record[4] == 1u, "old Port still accepts ordinary HEIF");
    kept.record[5] ^= 1u;
    boot_ultra(&kept, 1);
    check(!cfg_writes && !tone_calls && !last_report_flags && !value_of("phototls.sdr"), "torn Ultra rejected");
    kept.record[4] = 3u; kept.record[5] = 252u;
    boot_ultra(&kept, 1);
    check(!cfg_writes && !tone_calls && !last_report_flags && !value_of("phototls.sdr"), "unknown pick rejected");
    report_result = FX_INTERRUPTED;
    press("phototls.sdr", 2u);
    check(!cfg_writes && !last_report_flags && !value_of("phototls.sdr"), "obsolete Ultra REPORT not saved");
    report_result = FX_OK;
}

static void test_sdr_persistence(void)
{
    reset_module(1u);
    status_now.tone_mode = PT_TONE_MODE_SDR;
    run_ms(4000u);
    cfg_busy = 1u;
    press("phototls.sdr", 1u);
    check(cfg_writes == 1u && saved_cfg.record[4] == 1u &&
          saved_cfg.path == FX_Z63_CARD_CONFIG_PATH_PLUGIN,
          "confirmed HEIF persists once after card retry");
    FxZ63CardConfigRecord kept = saved_cfg;
    reset_module(1u);
    saved_cfg = kept;
    status_now.tone_mode = PT_TONE_MODE_SDR;
    run_ms(4000u);
    check(!forbidden_calls && !last_report_custom && !row_of("phototls.raw")->used &&
          !row_of("phototls.239")->used && !row_of("phototls.xpan")->used,
          "the previous configuration cannot restore retired features");
    check(value_of("phototls.sdr") == 1u && (last_report_flags & PT_REPORT_F_SDR_READY) &&
          !tone_calls && !cfg_writes, "cold boot restores HEIF without writing stock tone");
    press("phototls.sdr", 0u);
    check(cfg_writes == 1u && !saved_cfg.record[4] && !(last_report_flags & PT_REPORT_F_SDR_HEIF),
          "confirmed JPEG replaces persisted HEIF");
    reset_module(0u);
    saved_cfg = kept;
    status_now.tone_mode = PT_TONE_MODE_SDR;
    run_ms(4000u);
    check(!row_of("phototls.sdr")->used && !forbidden_calls && !report_calls &&
          !tone_calls && !cfg_writes, "a saved HEIF preference cannot enable a closed switch");
    reset_module(1u);
    saved_cfg = kept;
    run_ms(4000u);
    check(!(last_report_flags & PT_REPORT_F_SDR_HEIF) && !tone_calls, "HEIF preference never changes HLG");
    reset_module(1u);
    saved_cfg = kept;
    status_now.tone_mode = PT_TONE_MODE_SDR;
    status_now.flags &= ~FX_Z63_PT_F_SDR_CONFIRMED;
    run_ms(4000u);
    check(!(last_report_flags & PT_REPORT_F_SDR_HEIF) && !tone_calls, "saved HEIF cannot bypass RAW-only status");
    reset_module(1u);
    saved_cfg = kept;
    saved_cfg.record[5] = 0u;
    status_now.tone_mode = PT_TONE_MODE_SDR;
    run_ms(4000u);
    check(!(last_report_flags & PT_REPORT_F_SDR_HEIF) && !cfg_writes, "damaged preference defaults to JPEG");
}

int main(void)
{
    test_capability_and_default_off();
    test_sdr_only();
    test_sdr_ack();
    test_sdr_persistence();
    test_sdr_ultra();
    test_sdr_pick_during_high_speed();
    test_sdr_burst();
    test_burst_report_retry();
    test_sdr_busy_hide();
    test_sdr();
    test_refusals();
    test_switch_off();
    test_stop();
    for (uint32_t burst = 0u; burst <= 1u; ++burst) {
        test_sdr_continuation(33u, burst);
        test_sdr_continuation(125u, burst);
        test_sdr_continuation(250u, burst);
        test_slow_poll(33u, burst);
        test_slow_poll(125u, burst);
        test_slow_poll(250u, burst);
    }
    check(!forbidden_calls, "no area, RAW, crop, menu v3 or XMP requests in any session");
    check(bad_requests == 0u, "every request was well formed and in sequence");
    printf("SUMMARY %u/%u passed\n", checks - failures, checks);
    return failures == 0u ? 0 : 1;
}
