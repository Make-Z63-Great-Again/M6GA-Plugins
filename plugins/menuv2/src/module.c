/* menuv2: z63.menu v2 self-declared rows, no camera action.
 *
 * Two rows declared by value, both absent from the Port catalog:
 *   - an action row under Extensions > System (扩展功能 › 系统与调试)
 *   - a read-only status row in the camera Setup menu, after the Fenestra row
 * Pressing the action row increments a counter and refreshes the status text.
 * The module opens no other service and writes nothing. It is default-off:
 * the rows only appear once z63.menu admits the module (cfgmenu on, master on,
 * APP_READY reached).
 */
#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"

#define MENU2_BINDING "z63.menu"
#define MENU2_VERSION 1u

enum {
    PH_OPEN, PH_REG_ACTION, PH_REG_STATUS, PH_POLL_ACTION, PH_POLL_STATUS, PH_UPDATE
};

static FxSdkClient client;
static uint64_t binding;
static uint32_t phase, action_row, status_row, presses;
static uint64_t retry_at;

/* Copy a UTF-16 literal (u"...") into a zeroed, NUL padded field. */
static void put_text(uint16_t *out, uint32_t cap, const void *text, uint32_t bytes) {
    const uint8_t *src = (const uint8_t *)text;
    uint32_t units = bytes / 2u;
    if (units > cap) units = cap;
    for (uint32_t i = 0u; i < units; ++i)
        out[i] = (uint16_t)(src[2u * i] | ((uint16_t)src[2u * i + 1u] << 8));
    for (uint32_t i = units; i < cap; ++i) out[i] = 0u;
    out[cap - 1u] = 0u;
}

#define PUT_TEXT(field, literal) put_text(field, (uint32_t)(sizeof(field) / sizeof((field)[0])), literal, (uint32_t)sizeof(literal))

static void fill_row(FxZ63Menu2Row *row, const char *id, uint32_t place, int32_t order,
                     uint32_t control, const void *zh, uint32_t zh_bytes,
                     const void *en, uint32_t en_bytes) {
    for (uint32_t i = 0u; i < sizeof(*row); ++i) ((uint8_t *)row)[i] = 0u;
    row->size = (uint32_t)sizeof(*row);
    row->version = FX_Z63_MENU2_VERSION;
    for (uint32_t i = 0u; id[i] && i < FX_Z63_MENU2_ID_BYTES; ++i) row->id[i] = id[i];
    row->place = place;
    row->order = order;
    row->control = control;
    put_text(row->title_zh, FX_Z63_MENU2_TEXT_UTF16, zh, zh_bytes);
    put_text(row->title_en, FX_Z63_MENU2_TEXT_UTF16, en, en_bytes);
    row->visible = 1u;
    row->enabled = 1u;
}

static int submit_register(const FxServiceModule *api, int action) {
    FxZ63Menu2Row row;
    if (action)
        fill_row(&row, "menuv2.hello", FX_Z63_MENU_PLACE_CAT_SYSTEM, 100,
                 FX_Z63_MENU2_CONTROL_ACTION, u"自声明演示", sizeof(u"自声明演示"),
                 u"Self-declare demo", sizeof(u"Self-declare demo"));
    else {
        fill_row(&row, "menuv2.status", FX_Z63_MENU_PLACE_NATIVE_SETUP, 130,
                 FX_Z63_MENU2_CONTROL_STATUS, u"演示状态", sizeof(u"演示状态"),
                 u"Demo status", sizeof(u"Demo status"));
        row.option_count = 1u;
        PUT_TEXT(row.options[0], u"已点击 0");
    }
    phase = action ? PH_REG_ACTION : PH_REG_STATUS;
    return fx_sdk_z63_menu2_register(&client, api, binding, &row) == FX_OK ? 0 : 6;
}

static int submit_event_poll(const FxServiceModule *api, int action) {
    phase = action ? PH_POLL_ACTION : PH_POLL_STATUS;
    return fx_sdk_z63_menu2_event(&client, api, binding, action ? action_row : status_row) == FX_OK ? 0 : 7;
}

/* Status text carries the press count; digits stay ASCII so no glyph is missing. */
static void status_text(uint16_t *out, uint32_t cap) {
    static const uint16_t prefix[] = {0x5df2u, 0x70b9u, 0x51fbu, ' ', 0u}; /* 已点击 */
    uint32_t at = 0u;
    for (; prefix[at] && at + 1u < cap; ++at) out[at] = prefix[at];
    uint16_t digits[10];
    uint32_t count = 0u;
    if (!presses) digits[count++] = '0';
    for (uint32_t v = presses; v && count < 10u; v /= 10u) digits[count++] = (uint16_t)('0' + v % 10u);
    while (count && at + 1u < cap) out[at++] = digits[--count];
    out[at] = 0u;
}

static int submit_update(const FxServiceModule *api) {
    FxZ63Menu2Update change;
    for (uint32_t i = 0u; i < sizeof(change); ++i) ((uint8_t *)&change)[i] = 0u;
    change.handle = status_row;
    change.visible = 1u;
    change.enabled = 1u;
    status_text(change.options[0], FX_Z63_MENU2_OPTION_UTF16);
    phase = PH_UPDATE;
    return fx_sdk_z63_menu2_update(&client, api, binding, &change) == FX_OK ? 0 : 8;
}

static int take_reply(const FxServiceModule *api) {
    FxServiceReply reply;
    FxResult taken = fx_sdk_take(&client, api, &reply);
    if (taken == FX_BUSY) return 0;
    if (taken != FX_OK) return 3;
    switch (phase) {
    case PH_OPEN:
        if (reply.result == FX_CAPABILITY && !reply.value[0]) {
            /* z63.menu is gated (cfgmenu/master off or before APP_READY); retry later. */
            retry_at = api->time_ms + 5000u;
            phase = PH_OPEN;
            return 0;
        }
        if (reply.result != FX_OK || !reply.value[0]) return 4;
        binding = reply.value[0];
        return submit_register(api, 1);
    case PH_REG_ACTION:
    case PH_REG_STATUS: {
        uint32_t handle = 0u;
        if (fx_sdk_z63_menu2_take_register(&reply, &handle) != FX_OK) return 5;
        if (phase == PH_REG_ACTION) action_row = handle;
        else status_row = handle;
        return phase == PH_REG_ACTION ? submit_register(api, 0) : submit_event_poll(api, 1);
    }
    case PH_POLL_ACTION:
    case PH_POLL_STATUS: {
        FxZ63Menu2Event event;
        FxResult result = fx_sdk_z63_menu2_take_event(&reply, &event);
        if (result == FX_EMPTY) return submit_event_poll(api, phase == PH_POLL_ACTION ? 0 : 1);
        if (result != FX_OK) return 9;
        if (phase == PH_POLL_ACTION && event.event == FX_Z63_MENU2_CONTROL_ACTION) {
            ++presses;
            return submit_update(api);
        }
        return submit_event_poll(api, phase == PH_POLL_ACTION ? 0 : 1);
    }
    case PH_UPDATE:
        return reply.result == FX_OK ? submit_event_poll(api, 1) : 10;
    default:
        return 11;
    }
}

int fenestra_module_entry(const FxModuleServices *base) {
    if (!base || base->bytes != sizeof(FxServiceModule)) return 1;
    const FxServiceModule *api = (const FxServiceModule *)base;
    const uint32_t required = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    if (api->service_abi != FX_SERVICE_ABI || (api->capabilities & required) != required)
        return 2;
    if (client.pending) return take_reply(api);
    if (phase == PH_OPEN) {
        if (api->time_ms < retry_at) return 0;
        return fx_sdk_open(&client, api, MENU2_BINDING, MENU2_VERSION) == FX_OK ? 0 : 8;
    }
    /* Nothing pending outside the open phase means the service refused us; stay idle. */
    return 0;
}
