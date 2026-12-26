#include "nraw_tier_policy.h"
#include "tier_module_test.h"

#define SERVICE FX_Z63_NRAW_BINDING
#define VERSION FX_Z63_NRAW_VERSION
#define RUN(ticks) run(SERVICE, VERSION, (ticks))

static const char *const ids[5] = {
    "nraw.off", "nraw.high", "nraw.fine", "nraw.norm", "nraw.bas"
};
static const uint32_t tiers[5] = {
    NRAW_TIER_NONE, NRAW_TIER_HIGH, NRAW_TIER_FINE, NRAW_TIER_NORMAL, NRAW_TIER_BASIC
};
static uint32_t revision = 1u, tier = NRAW_TIER_NONE;
static uint32_t sets, sets_ok, clears, stale_ack, wrong_generation;
static uint32_t writable = 1u, bound = 1u, report_frame;
static FxResult set_result = FX_OK, status_result = FX_OK;

static int policy_matches(const FxZ63NrawPolicySet *set) {
    nraw_tier_policy_config_t config;
    if (!nraw_tier_policy_config(&config)) return 0;
    if (set->type != config.type || set->index_count != config.index_count ||
        set->factor_den != config.factor_den ||
        set->bytes_align != config.bytes_align ||
        set->open_rows != config.open_rows ||
        set->open_width_min != config.open_width_min ||
        set->open_width_max != config.open_width_max ||
        set->open_usable_bytes != config.open_usable_bytes ||
        set->cap_index != config.cap_index ||
        set->row_count != config.row_count || set->row_pair != config.row_pair ||
        set->row_high_index != config.row_high_index ||
        set->row_norm_index != config.row_norm_index ||
        set->row_bias != config.row_bias || set->row_den != config.row_den)
        return 0;
    for (uint32_t i = 0u; i < NRAW_TIER_MAP_INDICES; ++i)
        if (set->factor10[i] != config.factor10[i]) return 0;
    for (uint32_t t = 0u; t < NRAW_TIER_TIER_COUNT; ++t)
        for (uint32_t i = 0u; i < NRAW_TIER_MAP_INDICES; ++i)
            if (set->lease_map[t][i] != config.lease_map[t][i] ||
                set->open_lease_map[t][i] != config.open_lease_map[t][i])
                return 0;
    return 1;
}

static void tier_call(uint32_t op, const FxServiceRequest *request,
                      FxServiceReply *reply) {
    if (op == FX_Z63_NRAW_STATUS && !request->bytes) {
        FxZ63NrawStatus status;
        memset(&status, 0, sizeof(status));
        status.revision = revision;
        status.readable = 1u;
        status.writable = writable;
        status.bound = bound;
        status.phase = bound;
        status.owner = bound ? api.owner : 0u;
        status.generation = bound ? api.generation : 0u;
        if (wrong_generation) { ++status.generation; wrong_generation = 0u; }
        status.tier = tier;
        status.active = tier < FX_Z63_NRAW_TIER_COUNT;
        if (report_frame) {
            status.last_type = NRAW_TIER_TYPE_NRAW;
            status.last_dims = 6060u | (4040u << 16);
            status.last_index = 1u;
            status.last_bytes = 6120960u;
            status.source_index = 7u;
            status.capped = report_frame == 1u;
        }
        if (stale_ack && sets) {
            status.tier = NRAW_TIER_HIGH;
            status.active = 1u;
            stale_ack = 0u;
        }
        reply->result = (uint32_t)status_result;
        if (status_result == FX_OK) {
            memcpy(reply->data, &status, sizeof(status));
            reply->bytes = (uint32_t)sizeof(status);
        }
    } else if (op == FX_Z63_NRAW_SET && request->bytes == sizeof(FxZ63NrawPolicySet)) {
        FxZ63NrawPolicySet set;
        memcpy(&set, request->data, sizeof(set));
        ++sets;
        reply->result = (uint32_t)set_result;
        if (set.reserved || set.tier >= FX_Z63_NRAW_TIER_COUNT ||
            set.expected_revision != revision || !policy_matches(&set)) {
            reply->result = (uint32_t)FX_STALE;
        } else if (set_result == FX_OK && !stale_ack) {
            tier = set.tier;
            ++revision;
            ++sets_ok;
        }
    } else if (op == FX_Z63_NRAW_CLEAR && !request->bytes) {
        ++clears;
        tier = NRAW_TIER_NONE;
        ++revision;
        reply->result = (uint32_t)FX_OK;
    }
}

static void boot(void) {
    RUN(120u);
    CHECK(menu_open_before_service == 0u);
    check_page("nraw.tier", FX_Z63_MENU_PLACE_NATIVE_VIDEO_NRAW, ids);
    CHECK(only_active(ids, 0u));
    CHECK(sets == 0u && clears == 0u);
}

static void mode_select(void) {
    boot();
    for (uint32_t i = 1u; i < 5u; ++i) {
        CHECK(fake_menu_press(&menu, ids[i], ROW_ACTIVE));
        RUN(60u);
        CHECK(sets_ok == i && tier == tiers[i] && only_active(ids, i));
    }
    CHECK(fake_menu_press(&menu, ids[0], ROW_ACTIVE));
    RUN(60u);
    CHECK(sets == 4u && clears == 1u && only_active(ids, 0u));
    check_stop(SERVICE, VERSION);
    CHECK(clears == 1u);
}

static void mode_refused(void) {
    boot();
    set_result = FX_BUSY;
    CHECK(fake_menu_press(&menu, ids[2], ROW_ACTIVE));
    RUN(60u);
    CHECK(sets == 1u && tier == NRAW_TIER_NONE);
    CHECK(shown(ids[2]) == ROW_FAILED && shown(ids[0]) == ROW_ACTIVE);
    set_result = FX_OK;
    CHECK(fake_menu_press(&menu, ids[2], ROW_ACTIVE));
    RUN(60u);
    CHECK(sets_ok == 1u && only_active(ids, 2u));
    check_stop(SERVICE, VERSION);
    CHECK(clears == 1u && tier == NRAW_TIER_NONE);
}

static void mode_status(void) {
    boot();
    tier = NRAW_TIER_FINE;
    RUN(150u);
    CHECK(only_active(ids, 2u) && sets == 0u && clears == 0u);
    status_result = FX_CAPABILITY;
    RUN(150u);
    CHECK(only_active(ids, 0u));
    status_result = FX_OK;
    RUN(150u);
    CHECK(only_active(ids, 2u));
    check_stop(SERVICE, VERSION);
    CHECK(clears == 1u && tier == NRAW_TIER_NONE);
}

static void mode_rebind(void) {
    boot();
    writable = 0u;
    RUN(120u);
    CHECK(fake_menu_press(&menu, ids[1], ROW_ACTIVE));
    RUN(30u);
    CHECK(sets == 0u && tier == NRAW_TIER_NONE);
    bound = 0u; /* master off detached the original lease */
    for (unsigned i = 0; i < 120 && !service_closes; ++i) RUN(1u);
    CHECK(service_closes == 1u);
    writable = bound = 1u;
    RUN(150u);
    CHECK(service_opens == 2u && menu_opens == 1u);
    CHECK(fake_menu_press(&menu, ids[4], ROW_ACTIVE));
    for (unsigned i = 0; i < 40 && !sets_ok; ++i) RUN(1u);
    CHECK(tier == NRAW_TIER_BASIC);
    api.event = FX_EVENT_STOP; /* SET completed, STATUS not yet read */
    RUN(40u);
    CHECK(clears == 1u && service_closes == 2u && tier == NRAW_TIER_NONE);
}

static void mode_verify(void) {
    boot();
    wrong_generation = 1u;
    RUN(160u);
    CHECK(service_closes == 1u && service_opens == 2u && sets == 0u);
    stale_ack = 1u;
    CHECK(fake_menu_press(&menu, ids[1], ROW_ACTIVE));
    RUN(70u);
    CHECK(sets == 1u && !sets_ok && tier == NRAW_TIER_NONE);
    CHECK(service_closes == 2u && service_opens == 3u);
    CHECK(shown(ids[1]) == ROW_FAILED && shown(ids[0]) == ROW_ACTIVE);
    CHECK(fake_menu_press(&menu, ids[1], ROW_ACTIVE));
    RUN(70u);
    CHECK(sets_ok == 1u && only_active(ids, 1u));
    writable = 0u;
    report_frame = 2u; /* Inconsistent frame while recording. */
    RUN(120u);
    CHECK(shown(ids[1]) != ROW_ACTIVE && service_closes == 2u && !clears);
    report_frame = 1u;
    RUN(120u);
    CHECK(only_active(ids, 1u) && service_closes == 2u && sets == 2u);
    writable = 1u;
    api.event = FX_EVENT_STOP;
    RUN(40u);
    CHECK(clears == 1u && service_closes == 3u && menu_opens == 1u);
}

static void mode_disable(void) {
    service_open = FX_CAPABILITY;
    RUN(200u);
    CHECK(service_opens >= 3u && service_opens <= 9u);
    CHECK(menu_opens == 0u && menu.count == 0u && sets == 0u && clears == 0u);
    api.event = FX_EVENT_STOP;
    RUN(5u);
    CHECK(menu_closes == 0u && service_closes == 0u && clears == 0u);
}

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    init_api();
    api.owner = 11u;
    api.generation = 3u;
    CHECK(fenestra_module_entry(&api.base) == (int)FX_CAPABILITY);
    api.capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    if (strcmp(argv[1], "select") == 0) mode_select();
    else if (strcmp(argv[1], "refused") == 0) mode_refused();
    else if (strcmp(argv[1], "status") == 0) mode_status();
    else if (strcmp(argv[1], "rebind") == 0) mode_rebind();
    else if (strcmp(argv[1], "disable") == 0) mode_disable();
    else if (strcmp(argv[1], "verify") == 0) mode_verify();
    else return 2;
    printf("%s module-%s: %u/%u checks\n", failures ? "FAIL" : "PASS",
           argv[1], checks - failures, checks);
    return failures ? 1 : 0;
}
