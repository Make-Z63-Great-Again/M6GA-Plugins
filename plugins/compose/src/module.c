/* Composition lines over live view: the page, the settings on the card and the scene. Where the lines go is in
 * compose_policy.c; the Port draws them (camera.display.scene). One request to the Port at a time. */
#include "compose_policy.h"
#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "port_orientation.h"
#include "port_scene_view.h"

#define FEATURE_ID "compose"
enum { RETRY_MS = 1000u, VIEW_MS = 200u, PRESS_MS = 50u, GATE_MS = 1000u, ORIENT_MS = 500u, ORIENT_RETRY_MS = 5000u };
enum { ROW_MENU, ROW_ON, ROW_FRAME, ROW_CROSS, ROW_AUTO_VERT, ROW_GATE, ROWS };
enum {
    OP_NONE, OP_OPEN_MENU, OP_OPEN_GATE, OP_OPEN_CONFIG, OP_OPEN_SCENE, OP_OPEN_ORIENT, OP_CLOSE_ORIENT,
    OP_LOOKUP, OP_GATE_GET, OP_LOAD, OP_REGISTER, OP_LIST, OP_PRESS, OP_GATE_SET, OP_GATE_KEEP,
    OP_SAVE, OP_UPDATE, OP_UPDATE_GATE, OP_UPDATE_MENU, OP_CAPS, OP_VIEW, OP_ORIENT, OP_SUBMIT, OP_HIDE
};

typedef struct {
    FxSdkClient client;
    uint32_t owner, generation, op;
    uint64_t menu, gate, config, scene, orient;
    uint64_t retry_at, view_at, press_at, gate_at, save_at, orient_at, orient_retry_at, scene_retry_at;
    uint32_t feature, gate_known, on, want_on, set_gate, keep_gate;
    uint32_t loaded, save, listed, rows, handle[ROWS], press, show_on, show_gate, show_menu;
    uint32_t able, refused;             /* the scene service can do what this needs; or it said no for good */
    uint32_t posture;                   /* POSTURE_... from optional camera.video.orientation (read-only) */
    ComposeSettings set;
    ComposeArea area, drawn_area;
    uint16_t layer_w, layer_h;
    uint32_t live, drawn, redraw, stock_grid;
    FxSceneCommand command[COMPOSE_RECTS + 1u];    /* the Port reads it from here */
} Compose;
static Compose s;

/* ---- the page ---- */
static void copy16(uint16_t *to, uint32_t room, const uint16_t *from)
{
    uint32_t i = 0u;
    while (i + 1u < room && from[i]) { to[i] = from[i]; ++i; }
    while (i < room) to[i++] = 0u;
}
static const uint16_t *const frame_name[COMPOSE_FRAMES] = {u"关闭", u"2.39:1", u"1.85:1", u"4:3", u"1:1", u"9:16"};
static const struct {
    const char *id;
    uint32_t place, control;
    const uint16_t *zh, *en, *help_zh, *help_en;
} row_text[ROWS] = {
    /* the first one's id is also in plugin.json: the Port shows a switch in its place while the plugin is not loaded */
    {"compose.menu", FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST, FX_Z63_MENU2_CONTROL_SUBPAGE, u"构图辅助", u"Frame guide",
     u"在取景画面显示比例框线，方便构图与裁剪。", u"Show frame guides on view."},
    {"compose.on", FX_Z63_MENU_PLACE_OWN_PAGE, FX_Z63_MENU2_CONTROL_TOGGLE, u"显示构图线", u"Show guide",
     u"开启或关闭画面构图框线。", u"Show or hide guide lines."},
    {"compose.frame", FX_Z63_MENU_PLACE_OWN_PAGE, FX_Z63_MENU2_CONTROL_LIST, u"框线", u"Frame lines",
     u"选择电影或社交媒体画幅比例。", u"Pick aspect ratio guide."},
    {"compose.cross", FX_Z63_MENU_PLACE_OWN_PAGE, FX_Z63_MENU2_CONTROL_TOGGLE, u"中心准星", u"Centre cross",
     u"在画面正中显示中心准星。", u"Show center cross mark."},
    {"compose.auto_v", FX_Z63_MENU_PLACE_OWN_PAGE, FX_Z63_MENU2_CONTROL_TOGGLE, u"自动竖屏", u"Auto vertical",
     u"竖拍时自动显示 9:16 框线与参考线。", u"Auto 9:16 guide in vertical."},
    {"compose.gate", FX_Z63_MENU_PLACE_CAT_ASSIST, FX_Z63_MENU2_CONTROL_TOGGLE, u"构图辅助", u"Frame guide",
     u"开关取景画面构图框线功能。", u"Toggle frame guide feature."},
};
static uint32_t row_value(uint32_t row)
{
    return (row == ROW_ON || row == ROW_GATE) ? s.on
         : row == ROW_FRAME ? s.set.frame
         : row == ROW_CROSS ? s.set.cross
         : row == ROW_AUTO_VERT ? s.set.auto_vertical
         : 0u;
}
/* next() submits the list only after the row registrations complete. */
static union {
    FxZ63Menu2Row row;
    FxZ63Menu2ListChunk list;
} menu_req;

static FxResult register_row(const FxServiceModule *api, uint32_t i)
{
    for (uint32_t k = 0u; k < sizeof menu_req.row; ++k) ((uint8_t *)&menu_req.row)[k] = 0u;
    menu_req.row.size = (uint32_t)sizeof menu_req.row;
    menu_req.row.version = FX_Z63_MENU2_VERSION;
    for (uint32_t k = 0u; k + 1u < FX_Z63_MENU2_ID_BYTES && row_text[i].id[k]; ++k) menu_req.row.id[k] = row_text[i].id[k];
    menu_req.row.place = row_text[i].place;
    menu_req.row.control = row_text[i].control;
    menu_req.row.order = i == ROW_GATE ? 10 : i ? (int32_t)(10u * i) : 25;
    copy16(menu_req.row.title_zh, FX_Z63_MENU2_TEXT_UTF16, row_text[i].zh);
    copy16(menu_req.row.title_en, FX_Z63_MENU2_TEXT_UTF16, row_text[i].en);
    copy16(menu_req.row.help_zh, FX_Z63_MENU2_HELP_UTF16, row_text[i].help_zh);
    copy16(menu_req.row.help_en, FX_Z63_MENU2_HELP_UTF16, row_text[i].help_en);
    menu_req.row.value = row_value(i);
    menu_req.row.visible = i == ROW_MENU ? (s.on ? 1u : 0u) : 1u;
    menu_req.row.enabled = 1u;
    return fx_sdk_z63_menu2_register(&s.client, api, s.menu, &menu_req.row);
}
static FxResult set_list(const FxServiceModule *api)
{
    for (uint32_t k = 0u; k < sizeof menu_req.list; ++k) ((uint8_t *)&menu_req.list)[k] = 0u;
    menu_req.list.handle = s.handle[ROW_FRAME];
    menu_req.list.total = menu_req.list.count = COMPOSE_FRAMES;
    menu_req.list.selected = s.set.frame;
    for (uint32_t i = 0u; i < COMPOSE_FRAMES; ++i) copy16(menu_req.list.labels[i], FX_Z63_MENU2_LIST_LABEL_UTF16, frame_name[i]);
    return fx_sdk_z63_menu2_list_set(&s.client, api, s.menu, &menu_req.list);
}
static void pressed(const FxZ63Menu2Event *e)
{
    if (s.press == ROW_ON || s.press == ROW_GATE) {
        s.want_on = e->value ? 1u : 0u;
        s.set_gate = 1u;
        return;
    }
    if (s.press == ROW_FRAME && e->value < COMPOSE_FRAMES) s.set.frame = e->value;
    else if (s.press == ROW_CROSS) s.set.cross = e->value ? 1u : 0u;
    else if (s.press == ROW_AUTO_VERT) {
        s.set.auto_vertical = e->value ? 1u : 0u;
        s.orient_at = 0u;
        s.orient_retry_at = 0u;
        if (!s.set.auto_vertical) s.posture = POSTURE_UNKNOWN;
    } else return;
    s.save = s.redraw = 1u;
}

/* ---- the scene ---- */
static FxResult submit(const FxServiceModule *api)
{
    static ComposeRect rect[COMPOSE_RECTS];
    /* Keep the user's choice for when DISP hides the native grid again. */
    const ComposeSettings cross_only = {COMPOSE_FRAME_OFF, s.set.cross, 0u};
    const uint32_t n = compose_rects_for_posture(s.stock_grid ? &cross_only : &s.set, s.posture, &s.area, rect);
    s.command[0] = (FxSceneCommand){FX_SCENE_CLEAR, 0u, 0u, 0u, FX_SCENE_CLEAR_TRANSPARENT, 0u};
    for (uint32_t i = 0u; i < n; ++i)
        s.command[i + 1u] = fx_scene_rectangle((uint16_t)rect[i].at.x, (uint16_t)rect[i].at.y, (uint16_t)rect[i].at.w, rect[i].at.h, rect[i].rgb);
    s.drawn_area = s.area;
    return fx_sdk_scene_submit_global(&s.client, api, s.scene, s.layer_w, s.layer_h, s.command, n + 1u);
}
static int same(const ComposeArea *a, const ComposeArea *b) { return a->x == b->x && a->y == b->y && a->w == b->w && a->h == b->h; }

/* ---- requests ---- */
static void ask(uint32_t op, FxResult sent) { s.op = sent == FX_OK ? op : OP_NONE; }
static void next(const FxServiceModule *api)
{
    static FxZ63CardConfigRecord record; /* One pending read or write per client. */
    const uint64_t now = api->time_ms;
    /* A slow tick can miss every view deadline. Give older menu and gate polls a turn. */
    const uint64_t input_at = s.press_at < s.gate_at ? s.press_at : s.gate_at;
    if (now < s.retry_at) return;
    if (!s.menu) ask(OP_OPEN_MENU, fx_sdk_open(&s.client, api, FX_Z63_MENU_BINDING, FX_Z63_MENU_VERSION));
    else if (!s.gate) ask(OP_OPEN_GATE, fx_sdk_open(&s.client, api, FX_Z63_GATE_BINDING, FX_Z63_GATE_VERSION));
    else if (!s.config) ask(OP_OPEN_CONFIG, fx_sdk_open(&s.client, api, FX_Z63_CARD_CONFIG_BINDING, FX_Z63_CARD_CONFIG_VERSION));
    else if (!s.feature) ask(OP_LOOKUP, fx_sdk_z63_gate_lookup(&s.client, api, s.gate, FEATURE_ID));
    else if (!s.gate_known) ask(OP_GATE_GET, fx_sdk_z63_gate_get(&s.client, api, s.gate, s.feature));
    else if (!s.loaded) {
        ask(OP_LOAD, fx_sdk_z63_plugin_config_read(&s.client, api, s.config, &record));
    } else if (s.rows < ROWS) ask(OP_REGISTER, register_row(api, s.rows));
    else if (!s.listed) ask(OP_LIST, set_list(api));
    else if (s.set_gate) ask(OP_GATE_SET, fx_sdk_z63_gate_set(&s.client, api, s.gate, s.feature, s.want_on));
    /* The Port retains a hidden scene and would paint it again on the first live frame. */
    else if (s.drawn && (!s.on || !s.live)) ask(OP_HIDE, fx_sdk_platform(&s.client, api, FX_BIND_CALL, s.scene, FX_SCENE_HIDE, 0u, 0, 0u));
    else if (s.show_on) {
        FxZ63Menu2Update u = {0};
        u.handle = s.handle[ROW_ON]; u.value = s.on && !s.refused; u.visible = 1u;
        u.enabled = !s.refused;         /* a Port that cannot draw: no switch that does nothing */
        ask(OP_UPDATE, fx_sdk_z63_menu2_update(&s.client, api, s.menu, &u));
    } else if (s.show_gate) {
        FxZ63Menu2Update u = {0};
        u.handle = s.handle[ROW_GATE]; u.value = s.on ? 1u : 0u; u.visible = 1u; u.enabled = 1u;
        ask(OP_UPDATE_GATE, fx_sdk_z63_menu2_update(&s.client, api, s.menu, &u));
    } else if (s.show_menu) {
        FxZ63Menu2Update u = {0};
        u.handle = s.handle[ROW_MENU]; u.visible = s.on ? 1u : 0u; u.enabled = 1u;
        ask(OP_UPDATE_MENU, fx_sdk_z63_menu2_update(&s.client, api, s.menu, &u));
    } else if (s.keep_gate) ask(OP_GATE_KEEP, fx_sdk_z63_gate_persist(&s.client, api, s.gate));
    else if ((!s.on || !s.set.auto_vertical) && s.orient)
        ask(OP_CLOSE_ORIENT, fx_sdk_platform(&s.client, api, FX_BIND_CLOSE, s.orient, 0u, 0u, 0, 0u));
    else if (s.on && !s.scene && !s.refused && now >= s.scene_retry_at) ask(OP_OPEN_SCENE, fx_sdk_open(&s.client, api, "camera.display.scene", 1u));
    else if (s.on && s.scene && !s.able && !s.refused && now >= s.scene_retry_at)
        ask(OP_CAPS, fx_sdk_platform(&s.client, api, FX_BIND_CALL, s.scene, FX_SCENE_QUERY, 0u, 0, 0u));
    else if (s.on && s.set.auto_vertical && !s.orient && now >= s.orient_retry_at)
        ask(OP_OPEN_ORIENT, fx_sdk_open(&s.client, api, ORIENTATION_NAME, ORIENTATION_VERSION));
    else if (s.on && s.set.auto_vertical && s.orient && now >= s.orient_at && s.orient_at <= input_at)
        ask(OP_ORIENT, fx_sdk_platform(&s.client, api, FX_BIND_CALL, s.orient, ORIENTATION_STATUS, 0u, 0, 0u));
    else if (s.on && s.able && s.live && (s.redraw || !s.drawn || !same(&s.area, &s.drawn_area))) ask(OP_SUBMIT, submit(api));
    else if (s.on && s.able && now >= s.view_at && s.view_at <= input_at) ask(OP_VIEW, fx_sdk_scene_view(&s.client, api, s.scene));
    else if (s.save && now >= s.save_at) {
        for (uint32_t i = 0u; i < sizeof record; ++i) ((uint8_t *)&record)[i] = 0u;
        record.path = FX_Z63_CARD_CONFIG_PATH_PLUGIN;
        record.bytes = FX_Z63_CARD_CONFIG_RECORD_BYTES;
        compose_encode(&s.set, record.record);
        ask(OP_SAVE, fx_sdk_z63_plugin_config_write(&s.client, api, s.config, &record));
    } else if (now >= s.gate_at && s.gate_at <= s.press_at) ask(OP_GATE_GET, fx_sdk_z63_gate_get(&s.client, api, s.gate, s.feature));
    else if (now >= s.press_at) {
        s.press = s.press + 1u < ROWS ? s.press + 1u : ROW_ON;
        s.press_at = now + (s.press == ROW_ON ? PRESS_MS : 0u);
        ask(OP_PRESS, fx_sdk_z63_menu2_event(&s.client, api, s.menu, s.handle[s.press]));
    }
}

static void answered(const FxServiceModule *api, FxServiceReply *r)
{
    const uint32_t op = s.op;
    const FxResult e = (FxResult)r->result;
    const uint64_t later = api->time_ms + RETRY_MS;
    s.op = OP_NONE;
    switch (op) {
    case OP_OPEN_MENU: case OP_OPEN_GATE: case OP_OPEN_CONFIG: case OP_OPEN_SCENE: {
        uint64_t *const binding = op == OP_OPEN_MENU ? &s.menu : op == OP_OPEN_GATE ? &s.gate : op == OP_OPEN_CONFIG ? &s.config : &s.scene;
        if (e == FX_OK) *binding = r->value[0];
        if (*binding) break;
        if (op == OP_OPEN_SCENE && e == FX_CAPABILITY && s.on) s.refused = s.show_on = 1u;
        else if (op == OP_OPEN_SCENE) s.scene_retry_at = later;
        else s.retry_at = later;
        break;
    }
    case OP_OPEN_ORIENT:
        if (e == FX_OK && r->value[0]) {
            s.orient = r->value[0];
            s.orient_at = 0u;
        } else {
            /* Optional service absent or leased by another plugin (e.g. vorient): degrade to manual frame lines. */
            if (compose_is_vertical(s.posture)) s.redraw = 1u;
            s.posture = POSTURE_UNKNOWN;
            s.orient_retry_at = api->time_ms + ORIENT_RETRY_MS;
        }
        break;
    case OP_CLOSE_ORIENT:
        if (e == FX_BUSY) break;
        s.orient = 0u;
        s.orient_at = 0u;
        s.orient_retry_at = 0u;
        break;
    case OP_ORIENT: {
        s.orient_at = api->time_ms + ORIENT_MS;
        if (e == FX_OK && r->bytes == sizeof(OrientationStatus)) {
            OrientationStatus st;
            for (uint32_t i = 0u; i < sizeof st; ++i) ((uint8_t *)&st)[i] = r->data[i];
            const uint32_t next_p = !st.reserved && st.posture < POSTURE_UNKNOWN ? st.posture : POSTURE_UNKNOWN;
            const int was_v = compose_is_vertical(s.posture);
            const int now_v = compose_is_vertical(next_p);
            if (was_v != now_v || (was_v && now_v && s.posture != next_p)) s.redraw = 1u;
            s.posture = next_p;
        } else if (e != FX_BUSY) {
            if (compose_is_vertical(s.posture)) s.redraw = 1u;
            if (e == FX_STALE) s.orient = 0u;
            s.posture = POSTURE_UNKNOWN;
            s.orient_retry_at = api->time_ms + ORIENT_RETRY_MS;
        }
        break;
    }
    case OP_LOOKUP:
        if (fx_sdk_z63_gate_take_lookup(r, &s.feature) != FX_OK || !s.feature) s.retry_at = later;
        break;
    case OP_GATE_GET:
        s.gate_at = later;
        if (e != FX_OK) { if (!s.gate_known) s.retry_at = later; break; }
        s.gate_known = 1u;
        if (s.on != (r->value[0] == 1u)) {
            s.on = r->value[0] == 1u;
            s.show_on = s.show_gate = s.show_menu = s.rows == ROWS;
            s.live = s.refused = 0u;
            if (!s.on) s.posture = POSTURE_UNKNOWN;
        }
        break;
    case OP_LOAD: {
        FxZ63CardConfigRecord record;
        if (e == FX_OK && r->bytes == sizeof record) {
            for (uint32_t i = 0u; i < sizeof record; ++i) ((uint8_t *)&record)[i] = r->data[i];
            if (record.path == FX_Z63_CARD_CONFIG_PATH_PLUGIN && !record.rc && !record.step &&
                (record.bytes == COMPOSE_RECORD || record.bytes == sizeof record.record))
                (void)compose_decode(record.record, &s.set);
        } else if (e == FX_INTERRUPTED || e == FX_BUSY) { s.retry_at = later; break; }        /* card or camera not ready */
        s.loaded = 1u;                  /* no file yet, or a damaged one: the defaults */
        break;
    }
    case OP_REGISTER:
        if (fx_sdk_z63_menu2_take_register(r, &s.handle[s.rows]) == FX_OK) ++s.rows;
        else s.retry_at = later;
        break;
    case OP_LIST:
        if (e == FX_OK) s.listed = 1u; else s.retry_at = later;
        break;
    case OP_PRESS: {
        FxZ63Menu2Event event;
        if (fx_sdk_z63_menu2_take_event(r, &event) == FX_OK &&
            event.handle == s.handle[s.press] && !event.reserved &&
            (event.event == 1u || event.event == row_text[s.press].control) &&
            (s.press == ROW_FRAME ? event.value < COMPOSE_FRAMES : event.value <= 1u))
            pressed(&event);
        break;
    }
    case OP_GATE_SET:
        s.set_gate = 0u;
        s.show_on = s.show_gate = s.show_menu = 1u;   /* the rows show what is in effect, also after a refusal */
        if (e == FX_OK) {
            s.on = s.want_on;
            s.keep_gate = 1u;
            s.live = 0u;
            s.view_at = 0u;
            if (!s.on) s.posture = POSTURE_UNKNOWN;
        }
        break;
    case OP_UPDATE: s.show_on = 0u; break;
    case OP_UPDATE_GATE: s.show_gate = 0u; break;
    case OP_UPDATE_MENU: s.show_menu = 0u; break;
    case OP_GATE_KEEP: s.keep_gate = 0u; break;
    case OP_SAVE:                       /* refused while a video is recorded: again until it is on the card */
        if (e == FX_OK) s.save = 0u; else s.save_at = later;
        break;
    case OP_HIDE: if (e != FX_BUSY) s.drawn = 0u; break; /* master off already hides the scene */
    case OP_CAPS: {
        const uint32_t need = FX_SCENE_CAP_GLOBAL | FX_SCENE_CAP_ALPHA | FX_SCENE_CAP_VIEW;
        FxSceneInfo info;
        if (e != FX_OK || r->bytes != sizeof info) { s.scene_retry_at = later; break; }
        for (uint32_t i = 0u; i < sizeof info; ++i) ((uint8_t *)&info)[i] = r->data[i];
        s.able = info.abi == FX_SCENE_ABI && info.bytes == sizeof info &&
                 (info.capabilities & need) == need && info.max_commands > COMPOSE_RECTS;
        s.refused = s.show_on = !s.able;
        break;
    }
    case OP_VIEW: {
        FxSceneView v;
        s.view_at = api->time_ms + VIEW_MS;
        if (e == FX_BUSY) break;
        s.live = fx_sdk_scene_take_view(r, &v) == FX_OK && (v.flags & FX_SCENE_VIEW_LIVE) &&
                 v.w && v.h && v.width <= FX_SCENE_EXTENT && v.height <= FX_SCENE_EXTENT &&
                 v.x + v.w <= v.width && v.y + v.h <= v.height;
        if (!s.live) { s.redraw = 1u; break; }
        /* C2.01 reports the visible grid in VIEW value[0]. Older Ports return zero. */
        const uint32_t grid = r->value[0] == 1u;
        if (grid != s.stock_grid) s.redraw = 1u;
        s.stock_grid = grid;
        s.area = (ComposeArea){v.x, v.y, v.w, v.h};
        s.layer_w = v.width; s.layer_h = v.height;
        break;
    }
    case OP_SUBMIT:
        if (e == FX_OK) { s.drawn = 1u; s.redraw = 0u; }
        else { s.redraw = 1u; s.live = 0u; s.view_at = api->time_ms + VIEW_MS; }
        break;
    default: break;
    }
}

int fenestra_module_entry(const FxModuleServices *base)
{
    if (!base || base->abi != FX_ABI || base->bytes < (uint32_t)sizeof(FxServiceModule)) return FX_ARGUMENT;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange) return FX_ARGUMENT;
    if (s.owner != api->owner || s.generation != api->generation) {
        s = (Compose){0};
        s.owner = api->owner;
        s.generation = api->generation;
        s.posture = POSTURE_UNKNOWN;
        compose_defaults(&s.set);
    }
    if (api->event == FX_EVENT_STOP) return 0;          /* the Port takes the lines and the page away */
    if (s.client.pending) {
        FxServiceReply reply;
        const FxResult taken = fx_sdk_take(&s.client, api, &reply);
        if (taken == FX_BUSY) return 0;
        if (taken == FX_OK) answered(api, &reply);
        else { s.client.pending = 0u; s.op = OP_NONE; s.retry_at = api->time_ms + RETRY_MS; }
        return 0;
    }
    next(api);
    return 0;
}
