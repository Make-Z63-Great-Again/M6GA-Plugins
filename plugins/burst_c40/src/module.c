/* Independent release-mode entry. This Port exposes no 40 fps capture service. */
#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"

enum { OPEN, PLACES, STATUS, PAGE, DONE };
static FxSdkClient client;
static uint32_t owner, generation, step;
static uint64_t binding;

static const FxZ63Menu2Row status = {
    .size = sizeof(FxZ63Menu2Row), .version = FX_Z63_MENU2_VERSION,
    .id = "burstc40.mode", .place = FX_Z63_MENU_PLACE_OWN_PAGE,
    .control = FX_Z63_MENU2_CONTROL_STATUS, .visible = 1u,
    .title_zh = u"独立 C40", .title_en = u"C40 Mode",
    .help_zh = u"此版本不支持独立的每秒40张连拍。", .help_en = u"Separate C40 is unavailable.",
    .options = {u"不可用"}, .option_count = 1u
};
static const FxZ63Menu2Row page = {
    .size = sizeof(FxZ63Menu2Row), .version = FX_Z63_MENU2_VERSION,
    .id = "burstc40.page", .place = FX_Z63_MENU_PLACE_NATIVE_RELEASE,
    .control = FX_Z63_MENU2_CONTROL_SUBPAGE, .order = 6, .visible = 1u, .enabled = 1u,
    .title_zh = u"C40 连拍", .title_en = u"C40 Burst",
    .help_zh = u"查看每秒40张连拍是否可用。", .help_en = u"Check if C40 is available."
};

static int accepted(FxServiceReply *r) {
    uint32_t value;
    if (step == OPEN) {
        if (r->result != FX_OK || !r->value[0] || r->value[1] != FX_BIND_DEVICE ||
            r->value[2] != FX_CALL_DEVICE) return 0;
        binding = r->value[0];
        return 1;
    }
    if (step == PLACES) {
        const uint32_t need = (1u << FX_Z63_MENU_PLACE_NATIVE_RELEASE) | (1u << FX_Z63_MENU_PLACE_OWN_PAGE);
        return fx_sdk_z63_menu2_take_place_info(r, &value) == FX_OK && (value & need) == need;
    }
    return fx_sdk_z63_menu2_take_register(r, &value) == FX_OK;
}

int fenestra_module_entry(const FxModuleServices *base) {
    if (!base || base->abi != FX_ABI || base->bytes != sizeof(FxServiceModule)) return 1;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange) return 2;
    if (!(api->capabilities & FX_SDK_BINDING)) return 3;
    if (api->event == FX_EVENT_STOP) return 0;
    if (owner != api->owner || generation != api->generation) {
        client = (FxSdkClient){0};
        owner = api->owner;
        generation = api->generation;
        step = OPEN;
    }
    if (step == DONE) return 0;
    if (client.pending) {
        FxServiceReply r;
        FxResult rc = fx_sdk_take(&client, api, &r);
        if (rc == FX_BUSY) return 0;
        if (rc != FX_OK) { step = DONE; return 0; }
        if (r.result == FX_BUSY) return 0;
        step = accepted(&r) ? step + 1u : DONE;
    }
    /* Publish the parent last, so an unsupported Port cannot open an empty page. */
    FxResult rc;
    if (step == OPEN) rc = fx_sdk_open(&client, api, FX_Z63_MENU_BINDING, FX_Z63_MENU_VERSION);
    else if (step == PLACES) rc = fx_sdk_z63_menu2_place_info(&client, api, binding);
    else if (step == STATUS || step == PAGE)
        rc = fx_sdk_z63_menu2_register(&client, api, binding, step == STATUS ? &status : &page);
    else return 0;
    if (rc != FX_OK && rc != FX_BUSY) step = DONE;
    return 0;
}
