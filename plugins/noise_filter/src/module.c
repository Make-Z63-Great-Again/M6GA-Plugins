/* Recording noise filter: declares its own switch and publishes the filter to
 * the Port's capture service. The Port applies it only while the switch is on. */
#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "m6ga_menu2_toggle.h"
#include "noise_filter_policy.h"

#define NF_POLL_MS 500u
#define NF_RETRY_MS 1000u

enum { NF_NONE = 0u, NF_OPEN, NF_STATUS, NF_SET };

static const M6gaMenu2Spec k_row = {
    .row_id = "noisefilt.gate",
    .gate_id = "noiseflt",
    .place = FX_Z63_MENU_PLACE_CAT_VIDEO,
    .order = 40,
    .title_zh = u"录音底噪滤波",
    .title_en = u"Audio NR",
    .help_zh = u"减弱机身自身的低频底噪",
    .help_en = u"Reduce camera self-noise",
};

static M6gaMenu2Toggle menu;
static FxSdkClient client;
static uint64_t binding, next_at;
static uint32_t owner, generation, op;

static uint32_t word(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static FxResult submit_set(const FxServiceModule *api, uint32_t revision)
{
    FxZ63AudioFilterSet set;
    mm2_zero(&set, (uint32_t)sizeof(set));
    set.revision = revision;
    set.active = 1u;
    set.stages = NOISE_FILTER_STAGES;
    for (uint32_t s = 0u; s < NOISE_FILTER_STAGES; ++s)
        for (uint32_t c = 0u; c < NOISE_FILTER_COEFFICIENTS; ++c)
            set.coefficients[s][c] = k_noise_filter_cascade[s][c];
    return fx_sdk_z63_audio_filter_set(&client, api, binding, &set);
}

static void take_reply(const FxServiceModule *api, const FxServiceReply *reply)
{
    const uint32_t done = op;
    op = NF_NONE;
    next_at = api->time_ms + (reply->result == (uint32_t)FX_OK ? NF_POLL_MS : NF_RETRY_MS);
    if (done == NF_OPEN) {
        if (reply->result == (uint32_t)FX_OK && reply->value[0]) {
            binding = reply->value[0];
            next_at = api->time_ms;
        }
    } else if (done == NF_STATUS && reply->result == (uint32_t)FX_OK &&
               reply->bytes == (uint32_t)sizeof(FxZ63AudioFilterStatus) &&
               noise_filter_needs_set(word(reply->data + 8u), word(reply->data + 4u)) &&
               submit_set(api, word(reply->data)) == FX_OK) {
        op = NF_SET;
    }
}

int fenestra_module_entry(const FxModuleServices *base)
{
    if (!base || base->abi != FX_ABI || base->bytes != sizeof(FxServiceModule)) return 1;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange) return 2;
    if ((api->capabilities & FX_SDK_BINDING) != FX_SDK_BINDING) return 3;
    if (owner != api->owner || generation != api->generation) {
        mm2_zero(&client, (uint32_t)sizeof(client));
        binding = next_at = 0u;
        op = NF_NONE;
        owner = api->owner;
        generation = api->generation;
    }
    /* The Port drops the filter when it detaches the module. */
    if (api->event == FX_EVENT_STOP) return 0;
    if (client.pending) {
        FxServiceReply reply;
        const FxResult taken = fx_sdk_take(&client, api, &reply);
        if (taken == FX_BUSY) return 0;
        if (taken != FX_OK) return (int)taken;
        take_reply(api, &reply);
        if (client.pending) return 0;
    }
    if (mm2_step(&menu, &client, api, &k_row)) return 0;
    if (api->time_ms < next_at) return 0;
    if (!binding) {
        if (fx_sdk_open(&client, api, FX_Z63_AUDIO_FILTER_BINDING, FX_Z63_AUDIO_FILTER_VERSION) == FX_OK)
            op = NF_OPEN;
    } else if (fx_sdk_z63_audio_filter_status(&client, api, binding) == FX_OK) {
        op = NF_STATUS;
    }
    if (op == NF_NONE) next_at = api->time_ms + NF_RETRY_MS;
    return 0;
}
