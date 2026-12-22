#include "h265_quality_policy.h"
#include "h265_quality_service.h"
#include "tier_module_test.h"

#define SERVICE FX_H265_QUALITY_BINDING
#define VERSION FX_H265_QUALITY_VERSION
#define RUN(ticks) run(SERVICE, VERSION, (ticks))

static const char *const ids[5] = {
    "h265.t100", "h265.t60", "h265.t45", "h265.t30", "h265.t20"
};
static uint32_t revision = 11u, tier = Z63_H265_TIER_100;
static uint32_t sets, clears;
static FxResult set_result = FX_OK, status_result = FX_OK;
static FxH265QualitySet last_set;

static void tier_call(uint32_t op, const FxServiceRequest *request,
                      FxServiceReply *reply) {
    if (op == FX_H265_QUALITY_STATUS && !request->bytes) {
        FxH265QualityStatus status;
        memset(&status, 0, sizeof(status));
        status.revision = revision;
        status.readable = status.writable = 1u;
        status.tier = tier;
        status.active = tier != Z63_H265_TIER_100;
        reply->result = (uint32_t)status_result;
        if (status_result == FX_OK) {
            memcpy(reply->data, &status, sizeof(status));
            reply->bytes = (uint32_t)sizeof(status);
        }
    } else if (op == FX_H265_QUALITY_SET && request->bytes == sizeof(last_set)) {
        memcpy(&last_set, request->data, sizeof(last_set));
        ++sets;
        reply->result = (uint32_t)set_result;
        if (set_result == FX_OK) {
            tier = last_set.tier;
            ++revision;
        }
    } else if (op == FX_H265_QUALITY_CLEAR && !request->bytes) {
        ++clears;
        tier = Z63_H265_TIER_100;
        ++revision;
        reply->result = (uint32_t)FX_OK;
    }
}

int main(void) {
    init_api();
    CHECK(fenestra_module_entry(NULL) == (int)FX_ARGUMENT);
    CHECK(fenestra_module_entry(&api.base) == (int)FX_CAPABILITY);
    CHECK(exchange.request.sequence == 0u);
    api.capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;

    /* Before APP_READY and with the feature off: throttled waiting, no menu. */
    service_open = FX_INTERRUPTED;
    RUN(100u);
    CHECK(service_opens >= 3u && service_opens <= 5u && menu_opens == 0u);
    service_open = FX_CAPABILITY;
    RUN(100u);
    CHECK(service_opens <= 9u && menu_opens == 0u && menu.count == 0u);

    /* Service first, then the menu; a refused menu is retried. */
    service_open = FX_OK;
    menu_open = FX_BUSY;
    RUN(60u);
    CHECK(menu_opens >= 1u && menu.count == 0u);
    menu_open = FX_OK;
    RUN(120u);
    CHECK(menu_open_before_service == 0u);
    check_page("h265.tier", FX_Z63_MENU_PLACE_NATIVE_VIDEO_H265, ids);
    CHECK(only_active(ids, 0u));
    CHECK(sets == 0u && clears == 0u);

    /* A press sends the full policy with the current revision. */
    CHECK(fake_menu_press(&menu, ids[1], ROW_ACTIVE));
    RUN(60u);
    CHECK(sets == 1u && last_set.expected_revision == 11u);
    CHECK(last_set.tier == Z63_H265_TIER_60 && last_set.reserved == 0u);
    CHECK(last_set.scale_numerator == 60u && last_set.scale_denominator == 100u);
    CHECK(last_set.rate_min_inclusive == 200000u &&
          last_set.rate_max_exclusive == 240000u);
    CHECK(last_set.selector_key_expected == 1u);
    CHECK((last_set.eligible_rows & (UINT64_C(1) << Z63_H265_FIRST_ROW)) != 0u);
    CHECK((last_set.eligible_rows & (UINT64_C(1) << (Z63_H265_FIRST_ROW + 5u))) == 0u);
    CHECK(only_active(ids, 1u));

    /* A refused change is shown on the pressed row; the old tier stays. */
    set_result = FX_BUSY;
    CHECK(fake_menu_press(&menu, ids[4], ROW_ACTIVE));
    RUN(60u);
    CHECK(sets == 2u && shown(ids[4]) == ROW_FAILED && shown(ids[1]) == ROW_ACTIVE);
    set_result = FX_OK;
    CHECK(fake_menu_press(&menu, ids[4], ROW_ACTIVE));
    RUN(60u);
    CHECK(sets == 3u && last_set.tier == Z63_H265_TIER_20 && only_active(ids, 4u));

    /* 100 percent restores stock through CLEAR, not SET. */
    CHECK(fake_menu_press(&menu, ids[0], ROW_ACTIVE));
    RUN(60u);
    CHECK(sets == 3u && clears == 1u && only_active(ids, 0u));

    /* A tier changed elsewhere, then a lost service, both reach the rows. */
    tier = Z63_H265_TIER_45;
    RUN(150u);
    CHECK(only_active(ids, 2u) && sets == 3u && clears == 1u);
    status_result = FX_CAPABILITY;
    RUN(150u);
    CHECK(only_active(ids, 0u));
    status_result = FX_OK;
    RUN(150u);
    CHECK(only_active(ids, 2u));

    check_stop(SERVICE, VERSION);
    CHECK(clears == 2u && tier == Z63_H265_TIER_100);

    printf("%s h265_quality_module: %u/%u checks passed\n",
           failures ? "FAIL" : "PASS", checks - failures, checks);
    return failures ? 1 : 0;
}
