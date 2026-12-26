/* C40 burst: declares the switch. The frame divider and the frame counts live
 * in the Port, which follows the burst_c40 gate and waits for an idle camera. */
#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "m6ga_menu2_toggle.h"

static const M6gaMenu2Spec k_row = {
    .row_id = "burstc40.gate",
    .gate_id = "burst_c40",
    .place = FX_Z63_MENU_PLACE_CAT_PHOTO,
    .order = 6,
    .title_zh = u"C40 连拍",
    .title_en = u"C40 Burst",
    .help_zh = u"支持此功能时，C60 改为每秒约 40 张。",
    .help_en = u"C60 at 40 fps if supported.",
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
