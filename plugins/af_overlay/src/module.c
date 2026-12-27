#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "fenestra_z63_menu3.h"
#include "af_overlay_menu.h"
#include "af_overlay_policy.h"
#include "af_overlay_scene.h"
#include "af_text.h"
#include "port_subjects.h"
#include "port_scene_view.h"

#include <stdint.h>

#define AF_FEATURE_ID 22u
#define AF_IMENU_PAGE 0x266u
#define AF_POLL_MS 250u
#define AF_RETRY_MS 1000u
#define AF_OBSERVE_MS 200u
#define AF_OBSERVE_PIXELS 2048u
#define AF_DRAW_US 1000u

enum {
    OP_NONE = 0u,
    OP_OPEN_MENU, OP_OPEN_GATE, OP_GATE_GET, OP_MENU_REGISTER,
    OP_MENU_EVENT, OP_M3_EVENT, OP_M3_SET_VAL, OP_GATE_SET, OP_MENU_UPDATE, OP_M3_REG, OP_CLOSE_MENU, OP_CLOSE_GATE,
    OP_OPEN_SERVICE, OP_CONFIGURE, OP_TEXT_HANS, OP_TEXT_HANT,
    OP_QUERY, OP_NEXT_EVENT, OP_SELECT,
    /* Optional overlay pipeline: camera.af.subjects + camera.display.scene */
    OP_OPEN_SUBJECTS, OP_OPEN_SCENE, OP_SCENE_CAPS, OP_SCENE_VIEW,
    OP_SUBJECTS_LOOK, OP_SCENE_SUBMIT, OP_SCENE_HIDE, OP_ROLLBACK, OP_OBSERVE,
    OP_CLOSE_SCENE, OP_CLOSE_SUBJECTS, OP_CLOSE_SERVICE, OP_SCENE_STATUS
};

static FxSdkClient client;
static AfOverlayPolicy policy;
static AfOverlayMenuPlan plan;
static uint32_t owner, generation, op, setup_step;
static uint64_t service_binding, menu_binding, gate_binding;
static uint64_t subjects_binding, scene_binding;
static uint64_t menu_at, retry_opt_at, next_poll_at, next_observe_at, status_at, observed_at;
static uint32_t menu_handle, gate_val, requested_on, selected_mirror, stopping, rollback_pending;
static uint32_t m3_index, m3_handles[2], m3_poll_turn, m3_selected[2], m3_sync, legacy_menu;
static uint64_t rollback_at;
static uint32_t subjects_tried, subjects_refused;
static uint32_t scene_tried, scene_able, scene_refused, scene_max_cmds, scene_drawn, view_live;
static uint32_t status_valid;
static uint32_t observation_valid, need_view, need_look, last_frame, view_draws, rebind;
static uint64_t submitted_frame;
static FxZ63AfStatus last_status;
static uint16_t layer_w, layer_h;
static AfOverlayViewArea view_area;
static Subject subjects_buf[SUBJECTS_MAX];
static SubjectsLook subjects_look;
static FxSceneCommand scene_cmds[AF_OVERLAY_CORNER_RECTS + 1u];

static void submit_hide(const FxServiceModule *api);
static void submit_observation(const FxServiceModule *api);

static void reset_observation(void)
{
    observation_valid = need_view = need_look = view_live = last_frame = view_draws = 0u;
    observed_at = submitted_frame = 0u;
}

static void reset_runtime(void)
{
    client = (FxSdkClient){0u, 0u};
    af_overlay_policy_init(&policy);
    af_overlay_menu_plan(&plan);
    op = setup_step = menu_handle = gate_val = requested_on = 0u;
    m3_index = m3_poll_turn = m3_sync = legacy_menu = 0u;
    m3_handles[0] = m3_handles[1] = 0u;
    stopping = rollback_pending = 0u;
    rollback_at = 0u;
    selected_mirror = 0u;
    service_binding = menu_binding = gate_binding = subjects_binding = scene_binding = 0u;
    menu_at = retry_opt_at = next_poll_at = next_observe_at = status_at = observed_at = 0u;
    subjects_tried = subjects_refused = 0u;
    scene_tried = scene_able = scene_refused = scene_max_cmds = scene_drawn = 0u;
    status_valid = rebind = 0u;
    reset_observation();
    layer_w = layer_h = 0u;
    view_area = (AfOverlayViewArea){0u, 0u, 0u, 0u};
    last_status = (FxZ63AfStatus){0};
    subjects_look = (SubjectsLook){0};
}

static void copy_config(FxZ63AfConfig *out)
{
    out->setting_af_area_key = plan.setting_af_area_key;
    out->setting_subject_key = plan.setting_subject_key;
    /* Page IDs are only needed by the legacy Port menu projection. */
    out->stock_page_id = legacy_menu ? plan.stock_page_id : 0u;
    out->option_page_id = legacy_menu ? plan.option_page_id : 0u;
    out->row_text_base = plan.row_text_base;
    out->menu_row_id = plan.menu_row_id;
}

static int pack_text(uint32_t language, FxZ63FeatureTextBatch *out)
{
    uint32_t count = 0u, pos = 0u, i;
    const AfTextEntry *entries = af_text_entries(language, &count);
    if (!entries || count != FX_Z63_AF_TEXT_COUNT)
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

static uint64_t later_ms(const FxServiceModule *api, uint32_t delta)
{
    return api->time_ms > UINT64_MAX - delta ? UINT64_MAX : api->time_ms + delta;
}

static void schedule_menu(const FxServiceModule *api)
{
    /* OPEN returns the existing lease until CLOSE has been acknowledged. */
    menu_handle = 0u;
    menu_at = menu_binding || gate_binding ? api->time_ms : later_ms(api, AF_RETRY_MS);
}

static void af_m2_copy_id(char *dst, const char *src)
{
    uint32_t i = 0u;
    while (i + 1u < FX_Z63_MENU2_ID_BYTES && src && src[i]) { dst[i] = src[i]; ++i; }
    while (i < FX_Z63_MENU2_ID_BYTES) dst[i++] = '\0';
}

static void af_m2_copy_u16(uint16_t *dst, uint32_t cap, const uint16_t *src)
{
    uint32_t i = 0u;
    while (i + 1u < cap && src && src[i]) { dst[i] = src[i]; ++i; }
    while (i < cap) dst[i++] = 0u;
}

static void af_m2_build_gate(FxZ63Menu2Row *row)
{
    for (uint32_t i = 0u; i < (uint32_t)sizeof(*row); ++i)
        ((uint8_t *)row)[i] = 0u;
    row->size = (uint32_t)sizeof(*row);
    row->version = FX_Z63_MENU2_VERSION;
    af_m2_copy_id(row->id, FX_Z63_AF_OVERLAY_FEATURE_ID);
    row->place = FX_Z63_MENU_PLACE_CAT_FOCUS;
    row->control = FX_Z63_MENU2_CONTROL_TOGGLE;
    row->order = 20;
    af_m2_copy_u16(row->title_zh, FX_Z63_MENU2_TEXT_UTF16, u"单点 AF 主体叠加");
    af_m2_copy_u16(row->title_en, FX_Z63_MENU2_TEXT_UTF16, u"AF subject box");
    af_m2_copy_u16(row->help_zh, FX_Z63_MENU2_HELP_UTF16, u"单点对焦时显示主体识别框，看清认出的目标。");
    af_m2_copy_u16(row->help_en, FX_Z63_MENU2_HELP_UTF16, u"Show AF subject boxes.");
    row->value = gate_val ? 1u : 0u;
    row->visible = 1u;
    row->enabled = 1u;
}

static void schedule_poll(const FxServiceModule *api)
{
    next_poll_at = later_ms(api, AF_POLL_MS);
}

static void schedule_retry(const FxServiceModule *api)
{
    next_poll_at = later_ms(api, AF_RETRY_MS);
}

/* No box has been admitted yet. Release partially opened readers while the
 * camera is in a menu or other users have exhausted the available slots. */
static void defer_readers(const FxServiceModule *api)
{
    reset_observation();
    af_overlay_policy_selected(&policy, 1, selected_mirror);
    retry_opt_at = later_ms(api, AF_RETRY_MS);
}

static int status_eligible(const FxZ63AfStatus *status)
{
    return status->configured == 1u && status->allowed == 1u && status->observation_generation &&
           status->subject >= 1u && status->subject <= 6u &&
           (status->focus_mode == 1u || status->focus_mode == 2u) &&
           status->af_area == 1u;
}

static void clear_status(void)
{
    if (selected_mirror) {
        /* The gate may have been revoked externally. Refresh Extensions first. */
        menu_at = 0u;
        m3_poll_turn = 0u;
    }
    if (service_binding && (stopping || selected_mirror || scene_drawn || policy.gate.custom_active))
        rollback_pending = 1u;
    status_valid = selected_mirror = 0u;
    reset_observation();
    last_status = (FxZ63AfStatus){0};
    af_overlay_policy_rollback(&policy);
}

static int overlay_admitted(void)
{
    return observation_valid && status_valid && status_eligible(&last_status) &&
           last_status.selected == 1u && policy.gate.master_enabled && !policy.gate.custom_active &&
           policy.stock_context == last_status.observation_generation;
}

static int draw_wanted(void)
{
    return overlay_admitted() && subjects_binding && !subjects_refused &&
           scene_binding && scene_able && !scene_refused;
}

static void handle_status(const FxServiceModule *api,
                          const FxServiceReply *reply)
{
    if (reply->result != FX_OK ||
        reply->bytes != (uint32_t)sizeof(FxZ63AfStatus)) {
        clear_status();
        op = OP_NONE;
        schedule_retry(api);
        return;
    }
    FxZ63AfStatus s;
    for (uint32_t i = 0u; i < (uint32_t)sizeof(s); ++i)
        ((uint8_t *)&s)[i] = reply->data[i];
    if (s.reserved || s.selected > 1u || s.allowed > 1u || s.configured > 1u) {
        clear_status();
        op = OP_NONE;
        schedule_retry(api);
        return;
    }
    if ((selected_mirror && (!s.allowed || !s.selected)) ||
        (policy.stock_context && (!status_eligible(&s) ||
         s.observation_generation != last_status.observation_generation))) {
        clear_status();
        op = OP_NONE;
        schedule_poll(api);
        return;
    }
    last_status = s;
    status_valid = 1u;
    if (!s.allowed || !s.selected) {
        if (selected_mirror || policy.gate.custom_active)
            af_overlay_policy_selected(&policy, 0, 0);
        selected_mirror = 0u;
    } else if (selected_mirror != 1u) {
        selected_mirror = 1u;
        af_overlay_policy_selected(&policy, 1, 1u);
    }
    if (fx_sdk_z63_af_next_event(&client, api, service_binding) == FX_OK)
        op = OP_NEXT_EVENT;
    else {
        clear_status();
        op = OP_NONE;
        schedule_poll(api);
    }
}

static void submit_hide(const FxServiceModule *api)
{
    if (scene_binding && scene_drawn &&
        fx_sdk_platform(&client, api, FX_BIND_CALL, scene_binding,
                        FX_SCENE_HIDE, 0u, 0, 0u) == FX_OK)
        op = OP_SCENE_HIDE;
}

static void handle_subjects_reply(const FxServiceModule *api, const FxServiceReply *r)
{
    need_look = 0u;
    if (r->result != FX_OK || r->bytes != (uint32_t)sizeof(SubjectsLook)) {
        last_frame = 0u;
        subjects_look.written = 0u;
        op = OP_NONE;
        if (scene_drawn) submit_hide(api);
        return;
    }
    for (uint32_t i = 0u; i < (uint32_t)sizeof(subjects_look); ++i)
        ((uint8_t *)&subjects_look)[i] = r->data[i];
    const uint32_t previous = last_frame;
    last_frame = subjects_look.frame;
    if (subjects_look.reserved || !last_frame || subjects_look.af_ready != 1u ||
        !subjects_look.total || subjects_look.total > SUBJECTS_MAX ||
        subjects_look.written != subjects_look.total || subjects_look.width < 16 ||
        subjects_look.width > 1024 || subjects_look.height < 16 || subjects_look.height > 1024)
        last_frame = 0u;
    if (!last_frame || !previous || last_frame == previous || last_frame - previous > INT32_MAX)
        subjects_look.written = 0u;
    if (!draw_wanted() || !view_live || api->time_ms - observed_at >= AF_POLL_MS ||
        !af_overlay_policy_fresh(&policy, last_status.observation_generation, api->time_ms)) {
        op = OP_NONE;
        clear_status();
        return;
    }
    AfOverlayRect rects[AF_OVERLAY_CORNER_RECTS];
    AfOverlayDrawStats stats;
    const uint32_t n = af_overlay_build_stock_box(subjects_buf, subjects_look.written,
                                              subjects_look.width, subjects_look.height,
                                              subjects_look.af_id, &view_area,
                                              scene_max_cmds - 1u, AF_OBSERVE_PIXELS,
                                              rects, &stats);
    if (!n) {
        op = OP_NONE;
        if (scene_drawn) submit_hide(api);
        return;
    }
    scene_cmds[0] = (FxSceneCommand){FX_SCENE_CLEAR, 0u, 0u, 0u, FX_SCENE_CLEAR_TRANSPARENT, 0u};
    for (uint32_t i = 0u; i < n; ++i)
        scene_cmds[i + 1u] = fx_scene_rectangle(rects[i].x, rects[i].y, rects[i].w, rects[i].h, rects[i].rgb);
    if (fx_sdk_scene_submit_global(&client, api, scene_binding, layer_w, layer_h,
                                   scene_cmds, n + 1u) == FX_OK)
        op = OP_SCENE_SUBMIT;
    else {
        op = OP_NONE;
        clear_status();
    }
}

static void submit_selection(const FxServiceModule *api, uint32_t on)
{
    requested_on = on;
    if (fx_sdk_z63_af_select(&client, api, service_binding, on) == FX_OK)
        op = OP_SELECT;
    else
        clear_status();
}

static void handle_menu_reply(const FxServiceModule *api, const FxServiceReply *r)
{
    const uint32_t pending = op;
    op = OP_NONE;
    if (pending == OP_CLOSE_MENU || pending == OP_CLOSE_GATE) {
        if (r->result == FX_OK || r->result == FX_STALE) {
            if (pending == OP_CLOSE_MENU) menu_binding = 0u;
            else gate_binding = 0u;
            schedule_menu(api);
        } else menu_at = later_ms(api, AF_RETRY_MS);
        return;
    }
    if (r->result == FX_STALE || r->result == FX_INTERRUPTED) {
        schedule_menu(api);
        return;
    }
    menu_at = later_ms(api, AF_POLL_MS);
    switch (pending) {
    case OP_OPEN_MENU:
        if (r->result != FX_OK || !r->value[0]) break;
        menu_binding = r->value[0];
        if (fx_sdk_open(&client, api, FX_Z63_GATE_BINDING, FX_Z63_GATE_VERSION) == FX_OK)
            op = OP_OPEN_GATE;
        break;
    case OP_OPEN_GATE:
        if (r->result != FX_OK || !r->value[0]) break;
        gate_binding = r->value[0];
        if (fx_sdk_z63_gate_get(&client, api, gate_binding, AF_FEATURE_ID) == FX_OK)
            op = OP_GATE_GET;
        break;
    case OP_GATE_GET:
        if (r->result != FX_OK || r->bytes || r->value[0] > 1u) break;
        if (menu_handle && gate_val == r->value[0]) return;
        gate_val = (uint32_t)r->value[0];
        if (!menu_handle) {
            FxZ63Menu2Row row;
            af_m2_build_gate(&row);
            if (fx_sdk_z63_menu2_register(&client, api, menu_binding, &row) == FX_OK)
                op = OP_MENU_REGISTER;
        } else {
            const FxZ63Menu2Update upd = {.handle = menu_handle, .value = gate_val,
                                          .visible = 1u, .enabled = 1u};
            if (fx_sdk_z63_menu2_update(&client, api, menu_binding, &upd) == FX_OK)
                op = OP_MENU_UPDATE;
        }
        break;
    case OP_MENU_REGISTER:
        if (r->result != FX_OK || !r->value[0] || r->value[0] > UINT32_MAX) break;
        menu_handle = (uint32_t)r->value[0];
        m3_handles[0] = m3_handles[1] = m3_poll_turn = 0u;
        m3_index = legacy_menu ? 1u : 0u;
        menu_at = api->time_ms;
        return;
    case OP_M3_REG:
        if (r->result == FX_BUSY) return;
        if (r->result == FX_OK && r->value[0] && r->value[0] <= UINT32_MAX) {
            m3_handles[m3_index] = (uint32_t)r->value[0];
            m3_selected[m3_index] = selected_mirror;
        } else if (!m3_index) {
            /* A full menu3 registry can still use the Port's validated photo row. */
            legacy_menu = setup_step = 1u;
            clear_status();
        }
        ++m3_index;
        menu_at = api->time_ms;
        return;
    case OP_M3_SET_VAL:
        if (r->result == FX_BUSY) return;
        if (r->result == FX_OK) m3_selected[m3_sync] = selected_mirror;
        else { schedule_menu(api); return; }
        menu_at = api->time_ms;
        return;
    case OP_M3_EVENT:
        if (r->result == FX_BUSY) return;
        if (r->result == FX_OK && r->bytes == sizeof(FxZ63Menu3Event)) {
            FxZ63Menu3Event ev;
            for (uint32_t i = 0u; i < sizeof(ev); ++i)
                ((uint8_t *)&ev)[i] = r->data[i];
            const uint32_t i = ev.page_id == AF_IMENU_PAGE ? 1u : 0u;
            if (ev.handle && ev.handle == m3_handles[i] && ev.group == 2u &&
                (i || ev.page_id == plan.stock_page_id) &&
                ev.kind == FX_Z63_M3_EV_TOGGLE && !ev.reserved && !ev.flags && ev.value <= 1u) {
                /* The stock row flips optimistically. Reconcile against SELECT, never gate 22. */
                m3_selected[i] = ev.value;
                submit_selection(api, ev.value);
                return;
            }
        }
        menu_at = api->time_ms;
        return;
    case OP_MENU_EVENT:
        if (r->result == FX_BUSY) return;
        if (r->result == FX_OK && r->bytes == sizeof(FxZ63Menu2Event)) {
            FxZ63Menu2Event ev;
            for (uint32_t i = 0u; i < sizeof(ev); ++i)
                ((uint8_t *)&ev)[i] = r->data[i];
            if (ev.handle != menu_handle || ev.event != 1u || ev.value > 1u || ev.reserved) break;
            /* Menu2 already flipped the row. Read back even a refused SET. */
            gate_val = UINT32_MAX;
            if (fx_sdk_z63_gate_set(&client, api, gate_binding, AF_FEATURE_ID, ev.value) == FX_OK)
                op = OP_GATE_SET;
            break;
        }
        if (r->result != FX_EMPTY || r->bytes) break;
        /* An allowed observation already proves that gate 22 is on. */
        if (gate_val == 1u && status_valid && last_status.selected && last_status.allowed) return;
        /* fall through: refresh changes made outside this menu */
    case OP_GATE_SET:
        if (fx_sdk_z63_gate_get(&client, api, gate_binding, AF_FEATURE_ID) == FX_OK)
            op = OP_GATE_GET;
        break;
    case OP_MENU_UPDATE:
        if (r->result == FX_OK) return;
        if (r->result == FX_BUSY) {
            gate_val = UINT32_MAX;
            return;
        }
        break;
    }
    if (op == OP_NONE) schedule_menu(api);
}

static void handle_reply(const FxServiceModule *api, const FxServiceReply *r)
{
    if (op >= OP_OPEN_MENU && op <= OP_CLOSE_GATE) {
        handle_menu_reply(api, r);
        return;
    }
    /* Master-off revokes service leases. Reopening an unclosed stale handle
     * would just return that same handle from the Core's binding store. */
    if ((r->result == FX_INTERRUPTED || r->result == FX_STALE) &&
        op != OP_CLOSE_SCENE && op != OP_CLOSE_SUBJECTS && op != OP_CLOSE_SERVICE) {
        clear_status();
        rollback_pending = 0u;
        rebind = 1u;
        op = OP_NONE;
        schedule_retry(api);
        return;
    }
    switch (op) {
    case OP_OPEN_SERVICE:
        if (r->result == FX_OK && r->value[0]) {
            service_binding = r->value[0];
            setup_step = 1u;
            op = OP_NONE;
        } else {
            op = OP_NONE;
            schedule_retry(api);
        }
        break;
    case OP_CONFIGURE:
        if (r->result == FX_ARGUMENT && !legacy_menu) {
            legacy_menu = 1u;
            op = OP_NONE;
            break;
        }
        setup_step = r->result == FX_OK ? 2u : setup_step;
        op = OP_NONE;
        if (r->result != FX_OK) schedule_retry(api);
        break;
    case OP_TEXT_HANS:
        setup_step = r->result == FX_OK ? 3u : setup_step;
        op = OP_NONE;
        if (r->result != FX_OK) schedule_retry(api);
        break;
    case OP_TEXT_HANT:
        setup_step = r->result == FX_OK ? 4u : setup_step;
        op = OP_NONE;
        if (r->result != FX_OK) schedule_retry(api);
        break;
    case OP_QUERY:
        handle_status(api, r);
        break;
    case OP_NEXT_EVENT:
        op = OP_NONE;
        schedule_poll(api);
        if (r->result == FX_EMPTY && !r->bytes) {
            if (status_valid && last_status.selected && status_eligible(&last_status) &&
                !scene_refused && !subjects_refused) {
                if (fx_sdk_z63_af_observe(&client, api, service_binding) == FX_OK) {
                    /* Port timestamps OBSERVE at dispatch. Count the reply delay,
                     * but not the preceding status and event round trips. */
                    observed_at = api->time_ms;
                    next_poll_at = next_observe_at = later_ms(api, AF_OBSERVE_MS);
                    op = OP_OBSERVE;
                } else clear_status();
            }
            break;
        }
        if (r->result == FX_OK &&
            r->bytes == (uint32_t)sizeof(FxZ63FeatureEvent)) {
            FxZ63FeatureEvent event;
            for (uint32_t i = 0u; i < (uint32_t)sizeof(event); ++i)
                ((uint8_t *)&event)[i] = r->data[i];
            if (event.kind == FX_Z63_AF_EVENT_SELECT && event.value <= 1u) {
                submit_selection(api, event.value);
                break;
            }
        }
        clear_status();
        break;
    case OP_OBSERVE: {
        FxZ63AfObservation obs;
        op = OP_NONE;
        if (r->result != FX_OK || r->bytes != sizeof obs ||
            api->time_ms - status_at >= AF_POLL_MS || api->time_ms - observed_at >= AF_POLL_MS) {
            if (policy.stock_context || observation_valid) clear_status();
            else schedule_retry(api);
            break;
        }
        for (uint32_t i = 0; i < sizeof obs; ++i) ((uint8_t *)&obs)[i] = r->data[i];
        if (obs.observation_generation != last_status.observation_generation) {
            clear_status();
            break;
        }
        if (!af_overlay_policy_observe(&policy, obs.observation_generation, obs.cursor, observed_at) ||
            !af_overlay_policy_fresh(&policy, obs.observation_generation, api->time_ms)) {
            if (observation_valid) clear_status();
            break;
        }
        /* Reader contention must not stall the independent thermal observation clock. */
        observation_valid = 1u;
        need_view = api->time_ms >= retry_opt_at;
        break;
    }
    case OP_SELECT:
        if (r->result == FX_OK && r->value[0] && requested_on) {
            selected_mirror = requested_on;
            /* A new selection may arrive while an earlier scene is retiring.
             * Never compare its first frame to a frame from the old lease. */
            status_valid = 0u;
            reset_observation();
            af_overlay_policy_selected(&policy, 1, requested_on);
            /* Query immediately unless a recent observation is still rate limited. */
            next_poll_at = next_observe_at;
        } else {
            clear_status();
            schedule_poll(api);
        }
        op = OP_NONE;
        break;
    case OP_OPEN_SUBJECTS:
        subjects_tried = 1u;
        if (r->result == FX_OK && r->value[0]) {
            subjects_binding = r->value[0];
            /* Setup can consume most of the observation window. Take the
             * first frame on a fresh OBSERVE / VIEW pair after attach. */
            need_look = 0u;
        } else if (r->result == FX_CAPABILITY || r->result == FX_ARGUMENT) {
            subjects_refused = 1u;   /* optional: degrade gracefully to gate/status mode */
        } else {
            subjects_tried = 0u;
            defer_readers(api);
        }
        op = OP_NONE;
        break;
    case OP_OPEN_SCENE:
        scene_tried = 1u;
        if (r->result == FX_OK && r->value[0]) {
            scene_binding = r->value[0];
        } else if (r->result == FX_CAPABILITY || r->result == FX_ARGUMENT) {
            scene_refused = 1u;      /* optional: degrade gracefully to gate/status mode */
        } else {
            scene_tried = 0u;
            defer_readers(api);
        }
        op = OP_NONE;
        break;
    case OP_SCENE_CAPS: {
        const uint32_t need = FX_SCENE_CAP_GLOBAL | FX_SCENE_CAP_ALPHA | FX_SCENE_CAP_VIEW;
        FxSceneInfo info;
        op = OP_NONE;
        if (r->result == FX_BUSY) {
            defer_readers(api);
            break;
        }
        if (r->result != FX_OK || r->bytes != (uint32_t)sizeof(info)) {
            scene_refused = 1u;
            break;
        }
        for (uint32_t i = 0u; i < (uint32_t)sizeof(info); ++i)
            ((uint8_t *)&info)[i] = r->data[i];
        if (info.abi != FX_SCENE_ABI || info.bytes != sizeof(info)) {
            scene_refused = 1u;
            break;
        }
        const uint32_t commands = (1u << FX_SCENE_CLEAR) | (1u << FX_SCENE_RECT);
        scene_able = (info.capabilities & need) == need && info.max_commands >= 5u &&
                     (info.commands & commands) == commands && info.contexts && info.max_extent >= 1024u;
        if (scene_able) {
            scene_max_cmds = info.max_commands < AF_OVERLAY_DS_COMMANDS
                             ? info.max_commands : AF_OVERLAY_DS_COMMANDS;
        } else {
            scene_refused = 1u;
        }
        break;
    }
    case OP_SCENE_VIEW: {
        FxSceneView v;
        need_view = 0u;
        op = OP_NONE;
        if (fx_sdk_scene_take_view(r, &v) == FX_OK && v.flags == FX_SCENE_VIEW_LIVE &&
            v.width && v.height && v.width <= FX_SCENE_EXTENT && v.height <= FX_SCENE_EXTENT &&
            v.w && v.h && v.x + v.w <= v.width && v.y + v.h <= v.height) {
            /* Cold start permits one bounded box. Further submissions need
             * measured display progress with no refusal, miss or overrun. */
            if (v.refused || v.missed || v.max_us > AF_DRAW_US || v.last_us > v.max_us ||
                (v.draws && !v.last_us) ||
                (scene_drawn && (!v.last_us || v.draws == view_draws || v.draws - view_draws > INT32_MAX)) ||
                (view_live && (layer_w != v.width || layer_h != v.height ||
                 view_area.x != v.x || view_area.y != v.y || view_area.w != v.w || view_area.h != v.h))) {
                clear_status();
                break;
            }
            view_draws = v.draws;
            need_look = 1u;
            view_live = 1u;
            layer_w = v.width;
            layer_h = v.height;
            view_area = (AfOverlayViewArea){v.x, v.y, v.w, v.h};
        } else if (view_live || scene_drawn) {
            clear_status();
        } else {
            defer_readers(api);
        }
        break;
    }
    case OP_SUBJECTS_LOOK:
        handle_subjects_reply(api, r);
        break;
    case OP_SCENE_SUBMIT:
        op = OP_NONE;
        if (r->result == FX_OK) {
            scene_drawn = 1u;
            submitted_frame = r->value[0];
            /* VIEW timing includes other clients. Check this slot separately. */
            if (submitted_frame && fx_sdk_platform(&client, api, FX_BIND_CALL, scene_binding,
                                                    FX_SCENE_STATUS, 0u, 0, 0u) == FX_OK) {
                op = OP_SCENE_STATUS;
                break;
            }
        }
        clear_status();
        break;
    case OP_SCENE_STATUS:
        op = OP_NONE;
        if (r->result != FX_OK || r->bytes || r->value[0] != submitted_frame ||
            r->value[1] != 1u || r->value[2] != 1u || r->value[3] ||
            api->time_ms - observed_at >= AF_POLL_MS) clear_status();
        break;
    case OP_CLOSE_SCENE:
        if (r->result == FX_OK || r->result == FX_STALE) {
            scene_binding = 0u;
            scene_drawn = scene_tried = scene_able = view_live = 0u;
        }
        op = OP_NONE;
        break;
    case OP_CLOSE_SUBJECTS:
        if (r->result == FX_OK || r->result == FX_STALE) {
            subjects_binding = 0u;
            subjects_tried = 0u;
        }
        op = OP_NONE;
        break;
    case OP_CLOSE_SERVICE:
        if (r->result == FX_OK || r->result == FX_STALE) {
            service_binding = 0u;
            setup_step = rebind = rollback_pending = 0u;
            rollback_at = 0u;
        }
        op = OP_NONE;
        break;
    case OP_ROLLBACK:
        op = OP_NONE;
        rollback_pending = r->result != FX_OK;
        rollback_at = rollback_pending ? later_ms(api, stopping ? 1u : AF_RETRY_MS) : 0u;
        break;
    case OP_SCENE_HIDE:
        op = OP_NONE;
        if (r->result == FX_OK) scene_drawn = 0u;
        else if (!stopping) {
            clear_status();
            rebind = 1u; /* Detach also clears a scene when HIDE failed. */
        }
        /* Stop has a bounded number of calls. Alternate even if both services are busy. */
        if (stopping && rollback_pending) rollback_at = 0u;
        break;
    default:
        op = OP_NONE;
        break;
    }
}

static void submit_next(const FxServiceModule *api)
{
    if (rollback_pending && api->time_ms >= rollback_at && !(rollback_at && stopping && scene_drawn)) {
        if (fx_sdk_z63_af_rollback(&client, api, service_binding) == FX_OK)
            op = OP_ROLLBACK;
        return;
    }
    if (!rebind && scene_drawn && !draw_wanted()) {
        submit_hide(api);
        return;
    }
    if (rebind || !observation_valid || subjects_refused || scene_refused || api->time_ms < retry_opt_at) {
        const uint64_t binding = scene_binding ? scene_binding : subjects_binding ? subjects_binding :
                                 rebind ? service_binding : 0u;
        if (binding) {
            if (fx_sdk_platform(&client, api, FX_BIND_CLOSE, binding, 0u, 0u, 0, 0u) == FX_OK)
                op = scene_binding ? OP_CLOSE_SCENE : subjects_binding ? OP_CLOSE_SUBJECTS : OP_CLOSE_SERVICE;
            return;
        }
        rebind = 0u;
    }
    if (stopping || rollback_pending) return;
    if (!service_binding) {
        if (api->time_ms < next_poll_at)
            return;
        if (fx_sdk_open(&client, api, FX_Z63_AF_OVERLAY_BINDING,
                        FX_Z63_AF_OVERLAY_VERSION) == FX_OK)
            op = OP_OPEN_SERVICE;
        return;
    }
    if (setup_step == 1u) {
        if (api->time_ms < next_poll_at)
            return;
        FxZ63AfConfig config;
        copy_config(&config);
        if (fx_sdk_z63_af_configure(&client, api, service_binding,
                                    &config) == FX_OK)
            op = OP_CONFIGURE;
        return;
    }
    if (setup_step == 2u || setup_step == 3u) {
        if (api->time_ms < next_poll_at)
            return;
        FxZ63FeatureTextBatch batch;
        const uint32_t language = setup_step == 2u ? 0u : 1u;
        if (pack_text(language, &batch) &&
            fx_sdk_z63_af_text(&client, api, service_binding,
                               &batch) == FX_OK)
            op = setup_step == 2u ? OP_TEXT_HANS : OP_TEXT_HANT;
        return;
    }
    if (op != OP_NONE)
        return;

    const uint64_t now = api->time_ms;
    /* Prefer due observations, but leave a turn for the menu on saturated workers. */
    if (now >= menu_at && !need_view && !need_look &&
        (now < next_poll_at || !selected_mirror || now - menu_at >= AF_POLL_MS)) {
        if (menu_handle) {
            if (m3_index < 2u) {
                FxZ63Menu3Insert ins;
                for (uint32_t b = 0u; b < (uint32_t)sizeof(ins); ++b) ((uint8_t *)&ins)[b] = 0u;
                ins.size = (uint32_t)sizeof(ins);
                ins.version = FX_Z63_MENU3_VERSION;
                ins.group = 2u;
                ins.page_id = m3_index ? AF_IMENU_PAGE : plan.stock_page_id;
                ins.position = FX_Z63_M3_POS_APPEND;
                ins.control = 1u; /* TOGGLE */
                ins.order = 40;
                ins.value = selected_mirror;
                af_m2_copy_id(ins.id, m3_index ? "af_ovl.p266" : "af_ovl.p92");
                af_m2_copy_u16(ins.title_zh, FX_Z63_MENU3_TITLE_UTF16, u"单点 AF 主体叠加");
                af_m2_copy_u16(ins.title_en, FX_Z63_MENU3_TITLE_UTF16, u"AF subject box");
                af_m2_copy_u16(ins.help_zh, FX_Z63_MENU3_HELP_UTF16, u"单点对焦时显示主体识别框。");
                af_m2_copy_u16(ins.help_en, FX_Z63_MENU3_HELP_UTF16, u"Show AF subject boxes.");
                ins.cond[0].kind = FX_Z63_M3_COND_FEATURE_GATE_ON;
                ins.cond[0].target = AF_FEATURE_ID;
                if (fx_sdk_platform(&client, api, FX_BIND_CALL, menu_binding,
                                    FX_Z63_M3_CMD(FX_Z63_MENU3_INSERT_ROW), 0u,
                                    &ins, (uint32_t)sizeof(ins)) == FX_OK)
                    op = OP_M3_REG;
                else schedule_menu(api);
            } else if ((!m3_handles[0] && !m3_handles[1]) || (++m3_poll_turn & 1u)) {
                if (fx_sdk_z63_menu2_event(&client, api, menu_binding, menu_handle) == FX_OK)
                    op = OP_MENU_EVENT;
            } else if ((m3_handles[0] && m3_selected[0] != selected_mirror) ||
                       (m3_handles[1] && m3_selected[1] != selected_mirror)) {
                m3_sync = m3_handles[0] && m3_selected[0] != selected_mirror ? 0u : 1u;
                FxZ63Menu3SetValue sv = {m3_handles[m3_sync], (int32_t)selected_mirror};
                if (fx_sdk_platform(&client, api, FX_BIND_CALL, menu_binding,
                                    FX_Z63_M3_CMD(FX_Z63_MENU3_SET_VALUE), 0u,
                                    &sv, (uint32_t)sizeof(sv)) == FX_OK)
                    op = OP_M3_SET_VAL;
            } else {
                if (fx_sdk_platform(&client, api, FX_BIND_CALL, menu_binding,
                                    FX_Z63_M3_CMD(FX_Z63_MENU3_POLL_EVENT), 0u,
                                    0, 0u) == FX_OK)
                    op = OP_M3_EVENT;
            }
        } else if (menu_binding || gate_binding) {
            const uint64_t binding = menu_binding ? menu_binding : gate_binding;
            if (fx_sdk_platform(&client, api, FX_BIND_CLOSE, binding, 0u, 0u, 0, 0u) == FX_OK)
                op = menu_binding ? OP_CLOSE_MENU : OP_CLOSE_GATE;
        } else if (fx_sdk_open(&client, api, FX_Z63_MENU_BINDING, FX_Z63_MENU_VERSION) == FX_OK)
            op = OP_OPEN_MENU;
        return;
    }
    if (now >= next_poll_at) {
        status_at = now;
        need_view = need_look = 0u;
        if (fx_sdk_z63_af_status(&client, api, service_binding) == FX_OK)
            op = OP_QUERY;
        return;
    }
    if (need_view || need_look) submit_observation(api);
}

static void submit_observation(const FxServiceModule *api)
{
    const uint64_t now = api->time_ms;
    /* Do not lease the optional readers on selection alone. */
    if (!overlay_admitted() || scene_refused || subjects_refused || now < retry_opt_at ||
        now - observed_at >= AF_POLL_MS) return;
    if (!scene_binding && !scene_refused && !scene_tried && now >= retry_opt_at) {
        if (fx_sdk_open(&client, api, "camera.display.scene", 1u) == FX_OK)
            op = OP_OPEN_SCENE;
        return;
    }
    if (scene_binding && !scene_able && !scene_refused) {
        if (fx_sdk_platform(&client, api, FX_BIND_CALL, scene_binding,
                            FX_SCENE_QUERY, 0u, 0, 0u) == FX_OK)
            op = OP_SCENE_CAPS;
        return;
    }
    if (scene_able && need_view) {
        if (fx_sdk_scene_view(&client, api, scene_binding) == FX_OK)
            op = OP_SCENE_VIEW;
        return;
    }
    if (!view_live || !need_look) return;
    if (!subjects_binding && !subjects_tried) {
        if (fx_sdk_open(&client, api, SUBJECTS_NAME, SUBJECTS_VERSION) == FX_OK)
            op = OP_OPEN_SUBJECTS;
        return;
    }
    if (draw_wanted()) {
        const SubjectsBuffer q = {(uintptr_t)subjects_buf, (uint32_t)sizeof(subjects_buf), 0u};
        if (fx_sdk_platform(&client, api, FX_BIND_CALL, subjects_binding,
                            SUBJECTS_LOOK, 0u, &q, (uint32_t)sizeof(q)) == FX_OK)
            op = OP_SUBJECTS_LOOK;
    }
}

int fenestra_module_entry(const FxModuleServices *base)
{
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (!base || base->abi != FX_ABI ||
        base->bytes < (uint32_t)sizeof(FxServiceModule) ||
        api->service_abi != FX_SERVICE_ABI || !api->exchange)
        return FX_ARGUMENT;
    const uint32_t required = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    if ((api->capabilities & required) != required)
        return FX_CAPABILITY;
    if (api->owner != owner || api->generation != generation) {
        owner = api->owner;
        generation = api->generation;
        reset_runtime();
    }
    if (api->event == FX_EVENT_STOP && !stopping) {
        stopping = 1u;
        if (op == OP_SCENE_SUBMIT) scene_drawn = 1u;
        clear_status();
        rollback_at = 0u;
        client.pending = 0u;
        op = OP_NONE;
    }
    if (client.pending) {
        FxServiceReply reply;
        const FxResult taken = fx_sdk_take(&client, api, &reply);
        if (taken == FX_BUSY)
            return 0;
        if (taken != FX_OK) {
            if (op == OP_SCENE_SUBMIT) scene_drawn = 1u;
            client.pending = 0u;
            if (op >= OP_OPEN_MENU && op <= OP_CLOSE_GATE) {
                schedule_menu(api);
                op = OP_NONE;
                return 0;
            }
            op = OP_NONE;
            clear_status();
            schedule_retry(api);
            return 0;
        }
        handle_reply(api, &reply);
        if (op != OP_NONE || stopping) return 0;
    }
    submit_next(api);
    return 0;
}
