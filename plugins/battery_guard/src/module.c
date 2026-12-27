/* battery_guard: with a low battery, no new files from Fenestra and its plugins.
 *
 * The camera's Port knows the battery and does the holding back (camera.power.status); this plugin has the choice,
 * the texts and the saved setting. The camera's own photos and movies are never touched. */
#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "port_power_status.h"
#include "battery_guard_policy.h"

enum { RETRY_MS = 1000, EVENT_MS = 250, READ_MS = 2000, SAVE_RETRY_MS = 5000 };
enum { NOTHING, OPEN_POWER, OPEN_CONFIG, OPEN_MENU, LOAD, FLOOR, ADD_CHOICE, ADD_STATUS, ADD_EXT, SHOW_CHOICE, SHOW_STATUS,
       PRESSED, EXT_PRESSED, READ, SAVE };

static struct {
    FxSdkClient client;
    uint32_t owner, generation, started, waiting;
    uint64_t power, config, menu;               /* bindings */
    uint32_t row_choice, row_status, row_ext;   /* menu rows */
    uint32_t choice, wanted;                    /* in force, and what the user asked for */
    uint32_t sent;                              /* the choice whose floor is on its way */
    uint8_t loaded, floor_due, choice_due, save_due, unsaved, known;
    uint8_t ext_on, ext_done, ext_poll_turn;
    PortPowerInfo info;
    uint16_t shown[BG_TEXT], text[BG_TEXT];
    uint64_t retry_at, event_at, read_at, save_at;
} g;

static void clear(void *at, uint32_t bytes)
{
    uint8_t *p = (uint8_t *)at;
    for (uint32_t i = 0u; i < bytes; ++i) p[i] = 0u;
}
static void bytes_copy(void *to, const void *from, uint32_t bytes)
{
    uint8_t *d = (uint8_t *)to;
    const uint8_t *s = (const uint8_t *)from;
    for (uint32_t i = 0u; i < bytes; ++i) d[i] = s[i];
}
static void text_copy(uint16_t *to, uint32_t cap, const uint16_t *from)
{
    for (uint32_t i = 0u; i + 1u < cap && from[i]; ++i) to[i] = from[i];
}
static int same_text(const uint16_t *a, const uint16_t *b)
{
    for (uint32_t i = 0u; i < (uint32_t)BG_TEXT; ++i)
        if (a[i] != b[i]) return 0;
    return 1;
}

static const uint16_t options[BG_CHOICES][FX_Z63_MENU2_OPTION_UTF16] = {
    u"关闭", u"低于10%", u"低于20%", u"低于30%",
};

static void compose(void)
{
    const BgSupply supply = g.info.source == PORT_POWER_BATTERY ? BG_SUPPLY_BATTERY :
        g.info.source == PORT_POWER_EXTERNAL ? BG_SUPPLY_EXTERNAL : BG_SUPPLY_UNKNOWN;
    bg_status(supply, g.info.percent, (g.info.flags & PORT_POWER_HOLD_FILES) != 0u, g.unsaved, g.text);
}

static FxResult add_row(const FxServiceModule *api, int status)
{
    static const char ids[3][FX_Z63_MENU2_ID_BYTES] = {"batguard.level", "batguard.status", "batguard.gate"};
    FxZ63Menu2Row row;
    clear(&row, sizeof(row));
    row.size = (uint32_t)sizeof(row);
    row.version = FX_Z63_MENU2_VERSION;
    bytes_copy(row.id, ids[status], sizeof(row.id));
    row.place = status == 2 ? FX_Z63_MENU_PLACE_CAT_SYSTEM : FX_Z63_MENU_PLACE_NATIVE_SETUP;
    row.order = status == 2 ? 40 : 40 + status;
    row.visible = row.enabled = 1u;
    if (status == 2) {
        row.control = FX_Z63_MENU2_CONTROL_TOGGLE;
        text_copy(row.title_zh, FX_Z63_MENU2_TEXT_UTF16, u"电池防护");
        text_copy(row.title_en, FX_Z63_MENU2_TEXT_UTF16, u"Battery guard");
        text_copy(row.help_zh, FX_Z63_MENU2_HELP_UTF16, u"开关低电量暂停写入插件文件功能。");
        text_copy(row.help_en, FX_Z63_MENU2_HELP_UTF16, u"Toggle low battery file guard.");
        row.value = g.ext_on ? 1u : 0u;
    } else if (status) {
        row.control = FX_Z63_MENU2_CONTROL_STATUS;
        text_copy(row.title_zh, FX_Z63_MENU2_TEXT_UTF16, u"电池电量");
        text_copy(row.title_en, FX_Z63_MENU2_TEXT_UTF16, u"Battery level");
        text_copy(row.help_zh, FX_Z63_MENU2_HELP_UTF16, u"显示供电与电量；停写时不新建文件。");
        text_copy(row.help_en, FX_Z63_MENU2_HELP_UTF16, u"Power source and hold state.");
        row.option_count = 1u;
        bytes_copy(row.options[0], g.text, sizeof(g.text));
        bytes_copy(g.shown, g.text, sizeof(g.text));
    } else {
        row.control = FX_Z63_MENU2_CONTROL_CHOICE;
        text_copy(row.title_zh, FX_Z63_MENU2_TEXT_UTF16, u"电池防护");
        text_copy(row.title_en, FX_Z63_MENU2_TEXT_UTF16, u"Battery guard");
        text_copy(row.help_zh, FX_Z63_MENU2_HELP_UTF16, u"电量低时暂停写入插件文件，不影响拍摄。");
        text_copy(row.help_en, FX_Z63_MENU2_HELP_UTF16, u"Pause files when battery low.");
        row.option_count = BG_CHOICES;
        bytes_copy(row.options, options, sizeof(options));
        row.value = g.choice;
    }
    return fx_sdk_z63_menu2_register(&g.client, api, g.menu, &row);
}

static FxResult show(const FxServiceModule *api, int status)
{
    FxZ63Menu2Update change;
    clear(&change, sizeof(change));
    change.handle = status ? g.row_status : g.row_choice;
    change.visible = g.ext_on ? 1u : 0u;
    change.enabled = 1u;
    if (status) {
        bytes_copy(change.options[0], g.text, sizeof(g.text));
        bytes_copy(g.shown, g.text, sizeof(g.text));
    } else {
        bytes_copy(change.options, options, sizeof(options));
        change.value = g.choice;
    }
    return fx_sdk_z63_menu2_update(&g.client, api, g.menu, &change);
}

static uint64_t opened(const FxServiceReply *r)
{
    return r->result == (uint32_t)FX_OK && r->value[1] == (uint64_t)FX_BIND_DEVICE &&
        r->value[2] == (uint64_t)FX_CALL_DEVICE ? r->value[0] : 0u;
}
static int take_info(const FxServiceReply *r)
{
    if (r->result != (uint32_t)FX_OK || r->bytes != sizeof(g.info)) return 0;
    PortPowerInfo info;
    bytes_copy(&info, r->data, sizeof(info));
    if (info.abi != PORT_POWER_VERSION || info.bytes != sizeof(info)) return 0;
    g.info = info;
    g.known = 1u;
    return 1;
}

static void answered(const FxServiceModule *api, uint32_t what, FxServiceReply *r)
{
    const uint64_t now = api->time_ms;
    const int ok = r->result == (uint32_t)FX_OK;
    switch (what) {
    case OPEN_POWER: g.power = opened(r); if (!g.power) g.retry_at = now + RETRY_MS; break;
    case OPEN_CONFIG: g.config = opened(r); if (!g.config) g.retry_at = now + RETRY_MS; break;
    case OPEN_MENU: g.menu = opened(r); if (!g.menu) g.retry_at = now + RETRY_MS; break;
    case LOAD:
        if (ok && r->bytes == sizeof(FxZ63CardConfigRecord)) {
            FxZ63CardConfigRecord record;
            bytes_copy(&record, r->data, sizeof(record));
            if (record.path == FX_Z63_CARD_CONFIG_PATH_PLUGIN && record.bytes == BG_RECORD_BYTES &&
                !record.step && !record.rc) g.wanted = bg_unpack(record.record);
        } else if (r->result != (uint32_t)FX_EMPTY && r->result != (uint32_t)FX_INTEGRITY && r->result != (uint32_t)FX_IO) {
            g.retry_at = now + RETRY_MS;        /* recording, or not started up yet */
            break;
        }
        g.loaded = 1u;
        g.floor_due = g.wanted != 0u;
        break;
    case FLOOR:
        if (take_info(r) && g.info.floor >= bg_floor(g.sent)) {
            g.choice = g.sent;
        } else {                                /* keep what is in force, and show that */
            if (g.wanted == g.sent) g.wanted = g.choice;
            g.save_due = 0u;
            g.retry_at = now + RETRY_MS;
        }
        g.choice_due = 1u;
        g.read_at = now + READ_MS;
        break;
    case ADD_CHOICE:
        if (fx_sdk_z63_menu2_take_register(r, &g.row_choice) != FX_OK) g.retry_at = now + RETRY_MS;
        break;
    case ADD_STATUS:
        if (fx_sdk_z63_menu2_take_register(r, &g.row_status) != FX_OK) g.retry_at = now + RETRY_MS;
        break;
    case ADD_EXT:
        if (fx_sdk_z63_menu2_take_register(r, &g.row_ext) == FX_OK) g.ext_done = 1u;
        else g.ext_done = 1u;
        break;
    case EXT_PRESSED: {
        FxZ63Menu2Event e;
        if (fx_sdk_z63_menu2_take_event(r, &e) == FX_OK && e.handle == g.row_ext &&
            e.event == FX_Z63_MENU2_CONTROL_TOGGLE && e.value <= 1u) {
            g.ext_on = (uint8_t)e.value;
            g.choice_due = 1u;
            g.shown[0] = 0u;
            if (!g.ext_on && g.choice != 0u) { g.wanted = 0u; g.floor_due = 1u; g.save_due = 1u; g.save_at = now; }
        } else if (r->result == FX_STALE) {
            g.row_ext = 0u; g.ext_done = 0u;
        }
        g.event_at = now + EVENT_MS;
        break;
    }
    case SHOW_CHOICE: case SHOW_STATUS:
        if (r->result == FX_STALE) {
            if (what == SHOW_CHOICE) g.row_choice = 0u;
            else g.row_status = 0u;
        } else if (!ok) {
            g.shown[0] = 0u;
            if (what == SHOW_CHOICE) g.choice_due = 1u;
            g.retry_at = now + RETRY_MS;
        }
        break;
    case PRESSED: {
        FxZ63Menu2Event event;
        g.event_at = now + EVENT_MS;
        if (g.ext_on && fx_sdk_z63_menu2_take_event(r, &event) == FX_OK && event.handle == g.row_choice &&
            !event.reserved && (event.event == 1u || event.event == FX_Z63_MENU2_CONTROL_CHOICE) &&
            event.value < (uint32_t)BG_CHOICES) {
            g.wanted = event.value;
            g.floor_due = g.save_due = 1u;
            g.save_at = 0u;
            g.event_at = now;
        } else if (r->result == (uint32_t)FX_STALE) {
            g.row_choice = 0u;
        }
        break;
    }
    case READ:
        if (!take_info(r)) clear(&g.info, sizeof(g.info));
        else if (g.info.floor < bg_floor(g.wanted)) g.floor_due = 1u;
        g.known = 1u;
        g.read_at = now + READ_MS;
        break;
    case SAVE:
        g.unsaved = (uint8_t)!ok;
        if (!ok) { g.save_due = 1u; g.save_at = now + SAVE_RETRY_MS; }
        break;
    default: break;
    }
}

/* one request at a time; the first thing that is due */
static FxResult next(const FxServiceModule *api, uint32_t *what)
{
    FxSdkClient *c = &g.client;
    const uint64_t now = api->time_ms;
    if (!g.power) { *what = OPEN_POWER; return fx_sdk_open(c, api, PORT_POWER_SERVICE, PORT_POWER_VERSION); }
    if (!g.config) { *what = OPEN_CONFIG; return fx_sdk_open(c, api, FX_Z63_CARD_CONFIG_BINDING, FX_Z63_CARD_CONFIG_VERSION); }
    if (!g.menu) { *what = OPEN_MENU; return fx_sdk_open(c, api, FX_Z63_MENU_BINDING, FX_Z63_MENU_VERSION); }
    if (!g.loaded) {
        FxZ63CardConfigRecord record;
        *what = LOAD;
        return fx_sdk_z63_plugin_config_read(c, api, g.config, &record);
    }
    if (g.floor_due) {
        const PortPowerFloor floor = {bg_floor(g.wanted), 0u};
        *what = FLOOR;
        g.sent = g.wanted;
        FxResult r = fx_sdk_platform(c, api, FX_BIND_CALL, g.power, PORT_POWER_FLOOR, 0u, &floor, (uint32_t)sizeof(floor));
        if (r == FX_OK) g.floor_due = 0u;
        return r;
    }
    if (!g.known || now >= g.read_at) {
        *what = READ;
        return fx_sdk_platform(c, api, FX_BIND_CALL, g.power, PORT_POWER_READ, 0u, 0, 0u);
    }
    compose();
    if (!g.row_choice) { *what = ADD_CHOICE; g.choice_due = 0u; return add_row(api, 0); }
    if (!g.row_status) { *what = ADD_STATUS; return add_row(api, 1); }
    if (!g.ext_done) { *what = ADD_EXT; return add_row(api, 2); }
    if (g.choice_due) { *what = SHOW_CHOICE; g.choice_due = 0u; return show(api, 0); }
    if (g.save_due && now >= g.save_at) {
        FxZ63CardConfigRecord record;
        clear(&record, sizeof(record));
        record.path = FX_Z63_CARD_CONFIG_PATH_PLUGIN;
        record.bytes = FX_Z63_CARD_CONFIG_RECORD_BYTES;
        bg_pack(g.choice, record.record);
        *what = SAVE;
        FxResult r = fx_sdk_z63_plugin_config_write(c, api, g.config, &record);
        if (r == FX_OK) g.save_due = 0u;
        return r;
    }
    if (!same_text(g.text, g.shown)) { *what = SHOW_STATUS; return show(api, 1); }
    if (now >= g.event_at) {
        if (g.row_ext && (++g.ext_poll_turn & 1u)) {
            *what = EXT_PRESSED;
            return fx_sdk_z63_menu2_event(c, api, g.menu, g.row_ext);
        }
        *what = PRESSED;
        return fx_sdk_z63_menu2_event(c, api, g.menu, g.row_choice);
    }
    return FX_EMPTY;
}

int fenestra_module_entry(const FxModuleServices *base)
{
    if (!base || base->abi != FX_ABI || base->bytes < (uint32_t)sizeof(FxServiceModule)) return FX_ARGUMENT;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange) return FX_ARGUMENT;
    if (!g.started || g.owner != api->owner || g.generation != api->generation) {
        clear(&g, sizeof(g));
        g.owner = api->owner; g.generation = api->generation; g.started = 1u; g.ext_on = 1u;
    }
    /* The Port drops the floor and the menu rows together with this module's bindings. */
    if (api->event == FX_EVENT_STOP) return 0;
    if (g.client.pending) {
        FxServiceReply reply;
        const FxResult taken = fx_sdk_take(&g.client, api, &reply);
        if (taken == FX_BUSY) return 0;
        const uint32_t what = g.waiting;
        g.waiting = NOTHING;
        if (taken != FX_OK) {
            g.client.pending = 0u;
            clear(&reply, sizeof(reply));
            reply.result = (uint32_t)FX_IO;
        }
        answered(api, what, &reply);
    }
    if (api->time_ms < g.retry_at) return 0;
    uint32_t what = NOTHING;
    const FxResult r = next(api, &what);
    if (r == FX_OK) g.waiting = what;
    else if (r != FX_EMPTY) g.retry_at = api->time_ms + RETRY_MS;
    return 0;
}
