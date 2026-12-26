/* Safe format: declares the switch. Which card is protected, and what a format
 * may remove, is decided in the Port, which follows the safe_format gate.
 * On a Port without z63.gate (the unified main line) the module stays idle:
 * there its presence on the card is what makes the Port install the routes and
 * show its own switch. */
#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "m6ga_menu2_toggle.h"

static const M6gaMenu2Spec k_row = {
    .row_id = "safefmt.gate",
    .gate_id = "safe_format",
    .place = FX_Z63_MENU_PLACE_CAT_SYSTEM,
    .order = 30,
    .title_zh = u"格卡保护",
    .title_en = u"Safe format",
    .help_zh = u"开启后保护插件目录，格卡仍会删除照片和视频。",
    .help_en = u"Keep plugins. Erases media.",
};

static M6gaMenu2Toggle menu;
static FxSdkClient client;
static uint32_t owner, generation;

int fenestra_module_entry(const FxModuleServices *base)
{
    if (!base || base->abi != FX_ABI || base->bytes != sizeof(FxServiceModule)) return 1;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange) return 2;
    if ((api->capabilities & FX_SDK_BINDING) != FX_SDK_BINDING) return 3;
    if (owner != api->owner || generation != api->generation) {
        mm2_zero(&client, (uint32_t)sizeof(client));
        owner = api->owner;
        generation = api->generation;
    }
    if (api->event == FX_EVENT_STOP) return 0;
    (void)mm2_step(&menu, &client, api, &k_row);
    return 0;
}
