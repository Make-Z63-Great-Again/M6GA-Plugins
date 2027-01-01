#include "nraw_tier_policy.h"
#include "fenestra_z63_menu3.h"
#include "tier_module_test.h"

#define SERVICE FX_Z63_NRAW_BINDING
#define VERSION FX_Z63_NRAW_VERSION
#define RUN(ticks) run(SERVICE, VERSION, (ticks))

/* Custom standalone test driver overriding fake_menu_call to support v3 events & SET_VALUE. */
static FxZ63Menu3Event m3_ev;
static uint32_t m3_ev_ready;
static uint32_t m3_active_opt;
static unsigned finishes, drains, extension;
static uint32_t m3_set_val_calls, sync_busy, unregister_busy, reject_badge, launch_on;

static unsigned badge_busy, badge_budget, badge_attempts, premature_on_writes;
static unsigned tick_ms = 10u;
static unsigned expired_menu;

static uint32_t revision = 1u, tier = NRAW_TIER_NONE;
static uint32_t protocol, selection, binds, bind_busy, bind_lost, pick_on_set;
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
            if (protocol) { reply->value[3] = FX_Z63_NRAW_MENU_V1; reply->value[2] = selection; }
        }
    } else if (op == FX_Z63_NRAW_MENU_BIND && protocol) {
        FxZ63NrawPolicySet set;
        CHECK(request->bytes == sizeof set && !menu.m3_live);
        memcpy(&set, request->data, sizeof set);
        CHECK(set.tier == NRAW_TIER_FINE && set.expected_revision == revision && policy_matches(&set));
        ++binds;
        if (bind_busy) { --bind_busy; ++revision; reply->result = FX_BUSY; }
        else if (bind_lost && binds == 1u) reply->result = FX_INTERRUPTED;
        else if (bind_lost && binds == 2u) reply->result = FX_STATE;
        else reply->result = FX_OK;
    } else if (op == FX_Z63_NRAW_SET && request->bytes == sizeof(FxZ63NrawPolicySet)) {
        FxZ63NrawPolicySet set;
        memcpy(&set, request->data, sizeof(set));
        ++sets;
        reply->result = (uint32_t)set_result;
        if ((protocol && selection) || set.reserved || set.tier >= FX_Z63_NRAW_TIER_COUNT ||
            set.expected_revision != revision || !policy_matches(&set)) {
            reply->result = (uint32_t)FX_STALE;
        } else if (set_result == FX_OK && !stale_ack) {
            tier = set.tier;
            ++revision;
            ++sets_ok;
        }
        if (pick_on_set) {
            selection = pick_on_set;
            tier = selection == 2u ? NRAW_TIER_FINE : NRAW_TIER_BASIC;
            ++revision;
            pick_on_set = 0u;
        }
    } else if (op == FX_Z63_NRAW_CLEAR && !request->bytes) {
        ++clears;
        tier = NRAW_TIER_NONE;
        selection = 0u;
        ++revision;
        reply->result = (uint32_t)FX_OK;
    }
}

static FxZ63CardConfigRecord config;
static unsigned config_writes;
static FxResult read_result = FX_OK;

static void answer_v3(void) {
    const FxServiceRequest *request = &exchange.request;
    if (request->sequence == exchange.reply.sequence) return;
    if (request->operation == FX_S_LIFECYCLE || request->operation == FX_S_EVENT) {
        FxServiceReply r = {.sequence=request->sequence, .result=FX_OK};
        CHECK(api.event == FX_EVENT_STOP && !request->bytes && !menu.live_count && !menu.m3_live);
        CHECK(menu_closes == menu_opens && (service_open != FX_OK || service_closes == service_opens));
        if (request->operation == FX_S_LIFECYCLE) {
            CHECK(request->arg[0] == FX_LIFE_FINISH && finishes < 2u);
            if (!finishes++) r.result = FX_BUSY;
            else if (extension) r.result = FX_STATE;
        } else {
            CHECK(extension && finishes == 2u && drains < 2u);
            if (!drains++) r.value[0] = FX_EVENT_STOP;
            else r.result = FX_EMPTY;
        }
        exchange.reply = r;
        return;
    }
    if ((request->arg[0] == FX_BIND_OPEN && !strcmp((const char *)request->data, FX_Z63_CARD_CONFIG_BINDING)) ||
        (request->arg[0] != FX_BIND_OPEN && request->arg[1] == 0x3741u)) {
        FxServiceReply r = {.sequence=request->sequence, .result=FX_OK};
        if (request->arg[0] == FX_BIND_OPEN) {
            CHECK(fake_menu_handle(&menu, "nrawtier.gate") != 0u);
            r.value[0] = 0x3741u;
        } else if (request->arg[0] == FX_BIND_CALL && request->arg[2] == FX_Z63_CARD_CONFIG_READ) {
            if (read_result != FX_OK) r.result = read_result;
            else if (!config.bytes) r.result = FX_EMPTY;
            else { memcpy(r.data, &config, sizeof(config)); r.bytes = sizeof(config); }
        } else if (request->arg[0] == FX_BIND_CALL && request->arg[2] == FX_Z63_CARD_CONFIG_WRITE) {
            CHECK(request->bytes == sizeof(config));
            memcpy(&config, request->data, sizeof(config));
            if (config.record[4] && menu.m3_live != 3u) ++premature_on_writes;
            ++config_writes;
        }
        exchange.reply = r;
        return;
    }
    if (expired_menu && request->arg[0] == FX_BIND_CALL && request->arg[1] == FAKE_MENU_BINDING) {
        exchange.reply = (FxServiceReply){.sequence=request->sequence, .result=FX_STALE};
        return;
    }
    if (request->operation == FX_S_PLATFORM && request->arg[0] == FX_BIND_CALL &&
        request->arg[1] == FAKE_MENU_BINDING && !menu_closes &&
        ((uint32_t)request->arg[2] >> 8) == FX_Z63_MENU3_VERSION) {
        uint32_t mop = (uint32_t)request->arg[2] & 0xffu;
        if ((sync_busy && mop == FX_Z63_MENU3_SET_VALUE) ||
            (unregister_busy && mop == FX_Z63_MENU3_UNREGISTER)) {
            if (mop == FX_Z63_MENU3_SET_VALUE) --sync_busy;
            else --unregister_busy;
            exchange.reply = (FxServiceReply){.sequence=request->sequence, .result=FX_BUSY};
            return;
        }
        if (mop == FX_Z63_MENU3_BADGE_BIND && badge_busy) {
            --badge_busy;
            exchange.reply = (FxServiceReply){.sequence=request->sequence, .result=FX_BUSY};
            return;
        }
        if (mop == FX_Z63_MENU3_BADGE_BIND && ++badge_attempts <= badge_budget) {
            exchange.reply = (FxServiceReply){.sequence=request->sequence, .result=FX_BUDGET};
            return;
        }
        if (reject_badge && mop == FX_Z63_MENU3_BADGE_BIND) {
            exchange.reply = (FxServiceReply){.sequence=request->sequence, .result=FX_CAPABILITY};
            return;
        }
        if (mop == FX_Z63_MENU3_POLL_EVENT) {
            FxServiceReply reply;
            memset(&reply, 0, sizeof(reply));
            reply.sequence = request->sequence;
            if (m3_ev_ready) {
                memcpy(reply.data, &m3_ev, sizeof(m3_ev));
                reply.bytes = sizeof(m3_ev);
                reply.result = (uint32_t)FX_OK;
                m3_ev_ready = 0u;
            } else {
                reply.result = (uint32_t)FX_EMPTY;
            }
            exchange.reply = reply;
            return;
        }
        if (mop == FX_Z63_MENU3_SET_VALUE && request->bytes == sizeof(FxZ63Menu3SetValue)) {
            FxZ63Menu3SetValue sv;
            memcpy(&sv, request->data, sizeof(sv));
            ++m3_set_val_calls;
            uint32_t idx = sv.handle - FAKE_M3_HANDLE;
            if (idx >= menu.m3_count || !menu.m3_used[idx]) {
                exchange.reply = (FxServiceReply){.sequence=request->sequence, .result=FX_EMPTY};
                return;
            }
            CHECK(menu.m3_op[idx] == FX_Z63_MENU3_MUTEX_OPTION);
            if (sv.value) m3_active_opt = menu.m3_key[idx];
            else if (m3_active_opt == menu.m3_key[idx]) m3_active_opt = 0u;
            FxServiceReply reply;
            memset(&reply, 0, sizeof(reply));
            reply.sequence = request->sequence;
            reply.result = (uint32_t)FX_OK;
            exchange.reply = reply;
            return;
        }
    }
    answer(SERVICE, VERSION);
    if (expired_menu && menu_opens > 1u) expired_menu = 0u;
    /* The loader only queues an explicit ON when a newly registered row is OFF. */
    if (launch_on && request->arg[1] == FAKE_MENU_BINDING &&
        request->arg[2] == 512u + FX_Z63_MENU2_REGISTER && !shown("nrawtier.gate")) {
        CHECK(fake_menu_press(&menu, "nrawtier.gate", 1u));
        launch_on = 0u;
    }
}

static void run_v3(uint32_t ticks) {
    for (uint32_t i = 0u; i < ticks; ++i) {
        CHECK(fenestra_module_entry(&api.base) == 0);
        answer_v3();
        api.time_ms += tick_ms;
    }
}

static void queue_mutex_ev(uint32_t kind, uint32_t handle, uint32_t opt) {
    memset(&m3_ev, 0, sizeof(m3_ev));
    m3_ev.handle = handle;
    m3_ev.kind = kind;
    m3_ev.group = 2u;
    m3_ev.page_id = FX_Z63_M3_PAGE_VIDEO_NRAW_QUALITY;
    m3_ev.row_or_option = opt;
    m3_ev.value = (kind == FX_Z63_M3_EV_STOCK_SELECT) ? 1u : 1u;
    m3_ev_ready = 1u;
}

static void boot(void) {
    run_v3(120u);
    CHECK(menu_open_before_service == 0u);
    CHECK(menu.live_count == 1u);
    CHECK(fake_menu_handle(&menu, "nrawtier.gate") != 0u);
    CHECK(fake_menu_handle(&menu, "nraw.off") == 0u);
    CHECK(menu.m3_inserts == 0u);
    CHECK(menu.m3_mutexes == 2u && menu.m3_badges >= 1u && menu.m3_bad == 0u);
    CHECK(menu.m3_last_mutex.group == 2u &&
          menu.m3_last_mutex.page_id == FX_Z63_M3_PAGE_VIDEO_NRAW_QUALITY &&
          menu.m3_last_mutex.option_id == FX_Z63_M3_ROW_NRAW_BASIC &&
          menu.m3_last_mutex.anchor_row_id == FX_Z63_M3_ROW_NRAW_NORMAL &&
          (menu.m3_last_mutex.flags & FX_Z63_M3_FLAG_KEEP_GATE) != 0u &&
          (menu.m3_last_mutex.flags & FX_Z63_M3_FLAG_POS_AFTER) != 0u &&
          memcmp(menu.m3_last_mutex.title_zh, u"基本", sizeof(u"基本")) == 0 &&
          memcmp(menu.m3_last_mutex.title_en, u"Basic", sizeof(u"Basic")) == 0 &&
          strcmp(menu.m3_last_mutex.badge, "Basic") == 0);
    CHECK(menu.m3_last_badge.group == 2u &&
          menu.m3_last_badge.page_id == FX_Z63_M3_PAGE_VIDEO_ROOT &&
          menu.m3_last_badge.row_id == FX_Z63_M3_ROW_NRAW_QUALITY &&
          menu.m3_last_badge.handle == FAKE_M3_HANDLE);
    CHECK(sets == 0u && clears == 0u);
}

static void mode_select(void) {
    boot();
    queue_mutex_ev(FX_Z63_M3_EV_MUTEX_SELECT, FAKE_M3_HANDLE + 0u, FX_Z63_M3_ROW_NRAW_FINE);
    run_v3(60u);
    CHECK(sets_ok == 1u && tier == NRAW_TIER_FINE && m3_active_opt == FX_Z63_M3_ROW_NRAW_FINE);

    queue_mutex_ev(FX_Z63_M3_EV_MUTEX_SELECT, FAKE_M3_HANDLE + 1u, FX_Z63_M3_ROW_NRAW_BASIC);
    run_v3(60u);
    CHECK(config_writes == 2u && config.record[5] == NRAW_TIER_BASIC);
    CHECK(sets_ok == 2u && tier == NRAW_TIER_BASIC && m3_active_opt == FX_Z63_M3_ROW_NRAW_BASIC);

    queue_mutex_ev(FX_Z63_M3_EV_STOCK_SELECT, FAKE_M3_HANDLE + 1u, FX_Z63_M3_ROW_NRAW_HIGH);
    run_v3(60u);
    CHECK(config_writes == 3u && config.record[5] == 255u);
    CHECK(sets == 2u && clears == 1u && tier == NRAW_TIER_NONE && m3_active_opt == 0u && m3_set_val_calls > 0u);

    api.event = FX_EVENT_STOP;
    run_v3(40u);
    CHECK(menu.live_count == 0u && menu.m3_live == 0u);
    CHECK(menu_closes == 1u && service_closes == 1u && clear_after_close == 0u);
    CHECK(menu.bad_requests == 0u && clears == 1u);
    CHECK(finishes == 2u && !drains);
}

static void mode_stock_busy(void) {
    boot();
    queue_mutex_ev(FX_Z63_M3_EV_MUTEX_SELECT, FAKE_M3_HANDLE, FX_Z63_M3_ROW_NRAW_FINE);
    run_v3(60u);
    CHECK(sets_ok == 1u && tier == NRAW_TIER_FINE);
    writable = 0u;
    run_v3(120u);
    queue_mutex_ev(FX_Z63_M3_EV_STOCK_SELECT, FAKE_M3_HANDLE, FX_Z63_M3_ROW_NRAW_HIGH);
    run_v3(120u);
    CHECK(!clears && tier == NRAW_TIER_FINE && config.record[5] == 255u);
    writable = 1u;
    run_v3(180u);
    CHECK(clears == 1u && tier == NRAW_TIER_NONE && !m3_active_opt);
    CHECK(sets == 1u && config_writes == 2u && config.record[4] == 1u);
}

static void mode_refused(void) {
    boot();
    set_result = FX_BUSY;
    sync_busy = 2u;
    m3_active_opt = FX_Z63_M3_ROW_NRAW_FINE; /* optimistic native mark */
    queue_mutex_ev(FX_Z63_M3_EV_MUTEX_SELECT, FAKE_M3_HANDLE + 0u, FX_Z63_M3_ROW_NRAW_FINE);
    run_v3(60u);
    CHECK(sets == 1u && tier == NRAW_TIER_NONE && m3_active_opt == 0u);
    set_result = FX_OK;
    queue_mutex_ev(FX_Z63_M3_EV_MUTEX_SELECT, FAKE_M3_HANDLE + 0u, FX_Z63_M3_ROW_NRAW_FINE);
    run_v3(60u);
    CHECK(sets_ok == 1u && tier == NRAW_TIER_FINE && m3_active_opt == FX_Z63_M3_ROW_NRAW_FINE);
    api.event = FX_EVENT_STOP;
    run_v3(40u);
    CHECK(clears == 1u && tier == NRAW_TIER_NONE && menu.m3_live == 0u);
}

static void mode_stock_during_ack(void) {
    boot();
    for (unsigned i = 0; i < 32; ++i) {
        uint32_t idx = i & 1u;
        unsigned delayed = (i / 2u) & 1u;
        status_result = delayed ? FX_BUSY : FX_OK;
        queue_mutex_ev(FX_Z63_M3_EV_MUTEX_SELECT, FAKE_M3_HANDLE + idx,
                       idx ? FX_Z63_M3_ROW_NRAW_BASIC : FX_Z63_M3_ROW_NRAW_FINE);
        run_v3(30u);
        CHECK(sets_ok == i + 1u);
        queue_mutex_ev(FX_Z63_M3_EV_STOCK_SELECT, FAKE_M3_HANDLE + idx,
                       idx ? FX_Z63_M3_ROW_NRAW_NORMAL : FX_Z63_M3_ROW_NRAW_HIGH);
        run_v3(30u);
        CHECK(!m3_ev_ready && clears == i + !delayed);
        status_result = FX_OK;
        run_v3(220u);
        CHECK(clears == i + 1u && tier == NRAW_TIER_NONE && !m3_active_opt);
        if (failures) return;
    }
}

static void mode_status(void) {
    boot();
    tier = NRAW_TIER_FINE;
    run_v3(150u);
    CHECK(m3_active_opt == FX_Z63_M3_ROW_NRAW_FINE && sets == 0u && clears == 0u);
    status_result = FX_CAPABILITY;
    run_v3(150u);
    CHECK(m3_active_opt == 0u);
    status_result = FX_OK;
    run_v3(150u);
    CHECK(m3_active_opt == FX_Z63_M3_ROW_NRAW_FINE);
    api.event = FX_EVENT_STOP;
    run_v3(40u);
    CHECK(clears == 1u && tier == NRAW_TIER_NONE);
}

static void mode_rebind(void) {
    boot();
    writable = 0u;
    run_v3(120u);
    queue_mutex_ev(FX_Z63_M3_EV_MUTEX_SELECT, FAKE_M3_HANDLE + 0u, FX_Z63_M3_ROW_NRAW_FINE);
    run_v3(30u);
    CHECK(sets == 0u && tier == NRAW_TIER_NONE);
    bound = 0u;
    for (unsigned i = 0; i < 120 && !service_closes; ++i) run_v3(1u);
    CHECK(service_closes == 1u);
    writable = bound = 1u;
    run_v3(150u);
    CHECK(service_opens == 2u && menu_opens == 1u);
    queue_mutex_ev(FX_Z63_M3_EV_MUTEX_SELECT, FAKE_M3_HANDLE + 1u, FX_Z63_M3_ROW_NRAW_BASIC);
    for (unsigned i = 0; i < 40 && !sets_ok; ++i) run_v3(1u);
    CHECK(tier == NRAW_TIER_BASIC);
    extension = 1u;
    api.event = FX_EVENT_STOP;
    run_v3(40u);
    CHECK(clears == 1u && service_closes == 2u && tier == NRAW_TIER_NONE);
    CHECK(finishes == 2u && drains == 2u);
}

static void mode_verify(void) {
    boot();
    wrong_generation = 1u;
    run_v3(160u);
    CHECK(service_closes == 1u && service_opens == 2u && sets == 0u);
    stale_ack = 1u;
    queue_mutex_ev(FX_Z63_M3_EV_MUTEX_SELECT, FAKE_M3_HANDLE + 0u, FX_Z63_M3_ROW_NRAW_FINE);
    run_v3(70u);
    CHECK(sets == 1u && !sets_ok && tier == NRAW_TIER_NONE && m3_active_opt == 0u);
    CHECK(service_closes == 2u && service_opens == 3u);
    queue_mutex_ev(FX_Z63_M3_EV_MUTEX_SELECT, FAKE_M3_HANDLE + 0u, FX_Z63_M3_ROW_NRAW_FINE);
    run_v3(70u);
    CHECK(sets_ok == 1u && tier == NRAW_TIER_FINE && m3_active_opt == FX_Z63_M3_ROW_NRAW_FINE);
    writable = 0u;
    report_frame = 1u; /* Fine (6,120,960 B <= cap) with capped=1 is inconsistent. */
    run_v3(120u);
    CHECK(m3_active_opt == 0u && service_closes == 2u && !clears);
    report_frame = 2u; /* Fine with capped=0 is consistent. */
    run_v3(120u);
    CHECK(m3_active_opt == FX_Z63_M3_ROW_NRAW_FINE && service_closes == 2u && sets == 2u);
    writable = 1u;
    api.event = FX_EVENT_STOP;
    run_v3(40u);
    CHECK(clears == 1u && service_closes == 3u && menu_opens == 1u);
}

static uint32_t live_choice(uint32_t option) {
    for (uint32_t i = 0; i < menu.m3_count; ++i)
        if (menu.m3_used[i] && menu.m3_op[i] == FX_Z63_MENU3_MUTEX_OPTION &&
            menu.m3_key[i] == option) return FAKE_M3_HANDLE + i;
    return 0u;
}

static void mode_hot_launch(void) {
    /* Exercise the manifest's 100 ms period, including a delayed resource attach. */
    tick_ms = 100u;
    launch_on = 1u;
    service_open = FX_BUSY;
    run_v3(8u);
    CHECK(service_opens >= 2u && !menu_opens && !config_writes);
    service_open = FX_STALE;
    run_v3(6u);
    CHECK(!menu_opens && !config_writes);
    service_open = FX_OK;
    badge_busy = 2u;
    run_v3(40u);
    CHECK(!launch_on && !badge_busy && menu.m3_live == 3u && !menu_open_before_service);
    CHECK(config_writes == 1u && config.record[4] == 1u && config.record[5] == 255u);
    CHECK(!premature_on_writes && !sets && !clears);
}

static void mode_first_press(void) {
    /* The last status still describes the outgoing recording. A fresh read must
     * resolve this click, without queuing a replay when the encoder is busy. */
    writable = 0u;
    launch_on = 1u;
    run_v3(45u);
    CHECK(menu.m3_live == 3u && !sets);
    writable = 1u;
    queue_mutex_ev(FX_Z63_M3_EV_MUTEX_SELECT, FAKE_M3_HANDLE, FX_Z63_M3_ROW_NRAW_FINE);
    run_v3(30u);
    CHECK(sets_ok == 1u && tier == NRAW_TIER_FINE && m3_active_opt == FX_Z63_M3_ROW_NRAW_FINE);
    CHECK(config.record[5] == NRAW_TIER_FINE);
    writable = 0u;
    run_v3(140u);
    queue_mutex_ev(FX_Z63_M3_EV_MUTEX_SELECT, FAKE_M3_HANDLE + 1u, FX_Z63_M3_ROW_NRAW_BASIC);
    run_v3(30u);
    writable = 1u;
    run_v3(140u);
    CHECK(sets == 1u && tier == NRAW_TIER_FINE && config.record[5] == NRAW_TIER_FINE);
}

static void mode_budget(unsigned persistent) {
    launch_on = 1u;
    badge_budget = persistent ? 100u : 1u;
    unregister_busy = 2u;
    run_v3(500u);
    CHECK(!premature_on_writes && !unregister_busy && !sets && badge_attempts == 2u);
    if (persistent) {
        CHECK(!menu.m3_live && !shown("nrawtier.gate") && !config_writes);
        badge_budget = 0u;
        CHECK(fake_menu_press(&menu, "nrawtier.gate", 1u));
        run_v3(160u);
    }
    CHECK(menu.m3_live == 3u && shown("nrawtier.gate") == 1u);
    CHECK(config_writes == 1u && config.record[4] == 1u && config.record[5] == 255u);
    CHECK(menu.m3_last_badge.handle == live_choice(FX_Z63_M3_ROW_NRAW_FINE));
    queue_mutex_ev(FX_Z63_M3_EV_MUTEX_SELECT, live_choice(FX_Z63_M3_ROW_NRAW_BASIC),
                   FX_Z63_M3_ROW_NRAW_BASIC);
    run_v3(60u);
    CHECK(sets_ok == 1u && tier == NRAW_TIER_BASIC && m3_active_opt == FX_Z63_M3_ROW_NRAW_BASIC);
    CHECK(config.record[5] == NRAW_TIER_BASIC);
}

static void mode_rebind_saved(void) {
    boot();
    queue_mutex_ev(FX_Z63_M3_EV_MUTEX_SELECT, FAKE_M3_HANDLE, FX_Z63_M3_ROW_NRAW_FINE);
    run_v3(50u);
    CHECK(sets_ok == 1u && config.record[5] == NRAW_TIER_FINE);
    set_result = FX_BUSY;
    queue_mutex_ev(FX_Z63_M3_EV_MUTEX_SELECT, FAKE_M3_HANDLE + 1u, FX_Z63_M3_ROW_NRAW_BASIC);
    run_v3(40u);
    CHECK(sets == 2u && sets_ok == 1u && config.record[5] == NRAW_TIER_FINE);
    set_result = FX_OK;
    status_result = FX_STALE;
    for (unsigned i = 0; i < 120u && !service_closes; ++i) run_v3(1u);
    CHECK(service_closes == 1u);
    /* A new Port lease starts in passthrough, even if the WLM survived. */
    tier = NRAW_TIER_NONE;
    writable = 0u;
    ++revision;
    status_result = FX_OK;
    run_v3(150u);
    CHECK(service_opens == 2u && menu_opens == 1u && sets == 2u && !m3_active_opt);
    writable = 1u;
    run_v3(170u);
    CHECK(sets_ok == 2u && tier == NRAW_TIER_FINE && m3_active_opt == FX_Z63_M3_ROW_NRAW_FINE);
    CHECK(config_writes == 1u && config.record[5] == NRAW_TIER_FINE);
}

static void mode_reopen_busy(void) {
    boot();
    queue_mutex_ev(FX_Z63_M3_EV_MUTEX_SELECT, FAKE_M3_HANDLE, FX_Z63_M3_ROW_NRAW_FINE);
    run_v3(50u);
    CHECK(sets_ok == 1u && config.record[5] == NRAW_TIER_FINE);
    writable = 0u;
    run_v3(130u);
    CHECK(fake_menu_press(&menu, "nrawtier.gate", 0u));
    run_v3(40u);
    CHECK(!menu.m3_live && !clears && config.record[4] == 0u && config.record[5] == 255u);
    CHECK(fake_menu_press(&menu, "nrawtier.gate", 1u));
    run_v3(50u);
    CHECK(menu.m3_live == 3u && !clears && config.record[4] == 1u && config.record[5] == 255u);
    queue_mutex_ev(FX_Z63_M3_EV_MUTEX_SELECT, live_choice(FX_Z63_M3_ROW_NRAW_BASIC),
                   FX_Z63_M3_ROW_NRAW_BASIC);
    run_v3(35u); /* A refused click must not erase the outstanding CLEAR. */
    CHECK(sets == 1u && !clears);
    writable = 1u;
    run_v3(200u);
    CHECK(clears == 1u && tier == NRAW_TIER_NONE && !m3_active_opt && sets == 1u);
}

static void mode_menu_loss(void) {
    boot();
    menu.live[0] = 0u;
    --menu.live_count;
    run_v3(160u);
    CHECK(menu.live_count == 1u && shown("nrawtier.gate") == 1u && menu.m3_live == 3u);
    menu.m3_used[0] = 0u;
    --menu.m3_live;
    queue_mutex_ev(FX_Z63_M3_EV_MUTEX_SELECT, FAKE_M3_HANDLE + 1u, FX_Z63_M3_ROW_NRAW_BASIC);
    run_v3(180u);
    CHECK(menu.m3_live == 3u && live_choice(FX_Z63_M3_ROW_NRAW_FINE));
    CHECK(menu.m3_last_badge.handle == live_choice(FX_Z63_M3_ROW_NRAW_FINE));
    CHECK(sets_ok == 1u && tier == NRAW_TIER_BASIC && m3_active_opt == FX_Z63_M3_ROW_NRAW_BASIC);
    CHECK(config.record[5] == NRAW_TIER_BASIC);
}

static void mode_menu_lease(void) {
    boot();
    queue_mutex_ev(FX_Z63_M3_EV_MUTEX_SELECT, FAKE_M3_HANDLE, FX_Z63_M3_ROW_NRAW_FINE);
    run_v3(60u);
    CHECK(sets_ok == 1u && config.record[5] == NRAW_TIER_FINE);
    /* DETACH drops all v2/v3 registrations for the expired menu token. */
    memset(&menu, 0, sizeof(menu));
    m3_active_opt = 0u;
    expired_menu = 1u;
    run_v3(180u);
    CHECK(!expired_menu && menu_opens == 2u && service_opens == 1u);
    CHECK(menu.live_count == 1u && menu.m3_live == 3u && shown("nrawtier.gate") == 1u);
    CHECK(m3_active_opt == FX_Z63_M3_ROW_NRAW_FINE && tier == NRAW_TIER_FINE);
    CHECK(sets == 1u && !clears && config_writes == 1u);
}

static void mode_disable(void) {
    service_open = FX_CAPABILITY;
    run_v3(200u);
    CHECK(service_opens >= 3u && service_opens <= 9u);
    CHECK(menu_opens == 0u && menu.count == 0u && sets == 0u && clears == 0u);
    api.event = FX_EVENT_STOP;
    run_v3(5u);
    CHECK(menu_closes == 0u && service_closes == 0u && clears == 0u);
}

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    init_api();
    api.owner = 11u;
    api.generation = 3u;
    CHECK(fenestra_module_entry(&api.base) == (int)FX_CAPABILITY);
    api.capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    if (!strcmp(argv[1], "sync")) {
        protocol = 1u; bind_busy = 2u;
        boot();
        CHECK(binds == 3u && !sets && !clears);
        selection = 2u; tier = NRAW_TIER_FINE; ++revision;
        queue_mutex_ev(FX_Z63_M3_EV_MUTEX_SELECT, FAKE_M3_HANDLE, FX_Z63_M3_ROW_NRAW_BASIC);
        run_v3(120u);
        CHECK(!sets && !clears && config.record[5] == NRAW_TIER_FINE);
        CHECK(m3_active_opt == FX_Z63_M3_ROW_NRAW_FINE);
        writable = 0u; selection = 4u; tier = NRAW_TIER_BASIC; ++revision;
        queue_mutex_ev(FX_Z63_M3_EV_MUTEX_SELECT, FAKE_M3_HANDLE, FX_Z63_M3_ROW_NRAW_FINE);
        run_v3(120u);
        CHECK(!sets && !clears && config.record[5] == NRAW_TIER_FINE);
        writable = 1u; run_v3(200u);
        CHECK(config.record[5] == NRAW_TIER_BASIC && !sets && !clears);
        selection = 3u; tier = NRAW_TIER_NONE; ++revision;
        queue_mutex_ev(FX_Z63_M3_EV_STOCK_SELECT, FAKE_M3_HANDLE, FX_Z63_M3_ROW_NRAW_HIGH);
        run_v3(120u);
        CHECK(config.record[5] == 255u && !sets && !clears && !m3_active_opt);
        selection = 2u; tier = NRAW_TIER_FINE; ++revision;
        queue_mutex_ev(FX_Z63_M3_EV_MUTEX_SELECT, FAKE_M3_HANDLE, FX_Z63_M3_ROW_NRAW_FINE);
        run_v3(120u);
        CHECK(config.record[5] == NRAW_TIER_FINE && !sets && !clears);
        selection = 1u; tier = NRAW_TIER_NONE; ++revision;
        queue_mutex_ev(FX_Z63_M3_EV_STOCK_SELECT, FAKE_M3_HANDLE, FX_Z63_M3_ROW_NRAW_NORMAL);
        run_v3(120u);
        CHECK(config.record[5] == 255u && !sets && !clears && !m3_active_opt);
    } else if (!strcmp(argv[1], "sync_boot_busy")) {
        protocol = 1u;
        writable = 0u;
        status_result = FX_BUSY;
        run_v3(120u);
        CHECK(!binds && !menu.m3_live);
        status_result = FX_OK;
        run_v3(150u);
        CHECK(!binds && !menu.m3_live);
        writable = 1u;
        run_v3(170u);
        CHECK(binds == 1u && menu.m3_live == 3u && !sets);
    } else if (!strcmp(argv[1], "sync_bind_lost")) {
        protocol = bind_lost = 1u;
        run_v3(250u);
        CHECK(binds == 3u && service_closes == 1u && service_opens == 2u);
        CHECK(menu.m3_live == 3u && !sets && !clears);
    } else if (!strcmp(argv[1], "sync_restore_race")) {
        protocol = 1u;
        pick_on_set = 4u;
        config = (FxZ63CardConfigRecord){.path=FX_Z63_CARD_CONFIG_PATH_PLUGIN,
            .bytes=FX_Z63_CARD_CONFIG_RECORD_BYTES, .record={'N','R','T',1,1,NRAW_TIER_FINE,254,(uint8_t)~NRAW_TIER_FINE}};
        run_v3(240u);
        CHECK(binds == 1u && sets == 1u && !service_closes);
        CHECK(tier == NRAW_TIER_BASIC && m3_active_opt == FX_Z63_M3_ROW_NRAW_BASIC);
        CHECK(config.record[5] == NRAW_TIER_BASIC && config_writes == 1u);
    } else if (!strcmp(argv[1], "sync_hot_launch")) {
        protocol = launch_on = 1u;
        tick_ms = 100u;
        config = (FxZ63CardConfigRecord){.path=FX_Z63_CARD_CONFIG_PATH_PLUGIN,
            .bytes=FX_Z63_CARD_CONFIG_RECORD_BYTES, .record={'N','R','T',1,1,NRAW_TIER_BASIC,254,(uint8_t)~NRAW_TIER_BASIC}};
        run_v3(100u);
        CHECK(!launch_on && binds == 1u && sets_ok == 1u && !clears);
        CHECK(tier == NRAW_TIER_BASIC && config.record[5] == NRAW_TIER_BASIC && !config_writes);
    } else if (!strcmp(argv[1], "sync_reopen_busy")) {
        protocol = 1u;
        boot();
        selection = 2u; tier = NRAW_TIER_FINE; ++revision;
        run_v3(150u);
        CHECK(config.record[5] == NRAW_TIER_FINE);
        writable = 0u;
        run_v3(150u);
        CHECK(fake_menu_press(&menu, "nrawtier.gate", 0u));
        run_v3(100u);
        CHECK(!menu.m3_live && !clears);
        CHECK(fake_menu_press(&menu, "nrawtier.gate", 1u));
        run_v3(100u);
        CHECK(!menu.m3_live && !clears);
        writable = 1u;
        run_v3(250u);
        CHECK(clears == 1u && !selection && tier == NRAW_TIER_NONE && !sets);
        CHECK(binds == 1u && menu.m3_live == 3u && config.record[5] == 255u);
    } else if (!strcmp(argv[1], "launch")) {
        launch_on = 1u;
        config = (FxZ63CardConfigRecord){.path=FX_Z63_CARD_CONFIG_PATH_PLUGIN,
            .bytes=FX_Z63_CARD_CONFIG_RECORD_BYTES, .record={'N','R','T',1,0,255,255,0}};
        run_v3(150u);
        CHECK(!launch_on && shown("nrawtier.gate") == 1u && menu.m3_live == 3u);
        CHECK(!sets && !clears && config.record[4] == 1u);
        unregister_busy = 2u;
        CHECK(fake_menu_press(&menu, "nrawtier.gate", 0u));
        run_v3(150u);
        CHECK(!menu.m3_live && !unregister_busy && config.record[4] == 0u);
    } else if (!strcmp(argv[1], "partial")) {
        reject_badge = 1u;
        config = (FxZ63CardConfigRecord){.path=FX_Z63_CARD_CONFIG_PATH_PLUGIN,
            .bytes=FX_Z63_CARD_CONFIG_RECORD_BYTES, .record={'N','R','T',1,1,NRAW_TIER_FINE,254,(uint8_t)~NRAW_TIER_FINE}};
        run_v3(150u);
        CHECK(!menu.m3_live && !sets && !config_writes && tier == NRAW_TIER_NONE);
        CHECK(!shown("nrawtier.gate") && badge_attempts == 1u);
    } else if (!strcmp(argv[1], "lateoff")) {
        read_result = FX_INTERRUPTED;
        boot();
        read_result = FX_IO;
        run_v3(180u);
        CHECK(!sets && !clears && !config_writes);
        config = (FxZ63CardConfigRecord){.path=FX_Z63_CARD_CONFIG_PATH_PLUGIN,
            .bytes=FX_Z63_CARD_CONFIG_RECORD_BYTES, .record={'N','R','T',1,0,255,255,0}};
        read_result = FX_OK;
        writable = 0u;
        tier = NRAW_TIER_FINE;
        run_v3(180u);
        CHECK(!sets && !clears && !config_writes && !menu.m3_live);
        FxZ63Menu2Row *gate = fake_menu_row(&menu, fake_menu_handle(&menu, "nrawtier.gate"));
        CHECK(gate && !gate->value);
        writable = 1u;
        run_v3(180u);
        CHECK(clears == 1u && tier == NRAW_TIER_NONE);
    } else if (!strcmp(argv[1],"recover") || !strcmp(argv[1],"corrupt")) {
        config = (FxZ63CardConfigRecord){.path=FX_Z63_CARD_CONFIG_PATH_PLUGIN,
            .bytes=FX_Z63_CARD_CONFIG_RECORD_BYTES, .record={'N','R','T',1,1,NRAW_TIER_FINE,254,(uint8_t)~NRAW_TIER_FINE}};
        if (!strcmp(argv[1],"corrupt")) config.record[7] ^= 1;
        writable = 0u;
        run_v3(180u);
        CHECK(!sets && !config_writes);
        writable = 1u;
        run_v3(180u);
        CHECK(sets_ok == (unsigned)!strcmp(argv[1],"recover") && !config_writes);
        if (!strcmp(argv[1],"recover")) {
            writable = 0u;
            run_v3(180u);
            CHECK(fake_menu_press(&menu, "nrawtier.gate", 0u));
            run_v3(180u);
            CHECK(!clears && !menu.m3_live && config_writes == 1u);
            CHECK(config.record[4] == 0u && config.record[5] == 255u);
            writable = 1u;
            run_v3(180u);
            CHECK(clears == 1u && tier == NRAW_TIER_NONE && sets_ok == 1u);
        }
    } else if (strcmp(argv[1], "select") == 0) mode_select();
    else if (strcmp(argv[1], "stock_busy") == 0) mode_stock_busy();
    else if (strcmp(argv[1], "stock_during_ack") == 0) mode_stock_during_ack();
    else if (strcmp(argv[1], "refused") == 0) mode_refused();
    else if (strcmp(argv[1], "status") == 0) mode_status();
    else if (strcmp(argv[1], "rebind") == 0) mode_rebind();
    else if (strcmp(argv[1], "disable") == 0) mode_disable();
    else if (strcmp(argv[1], "verify") == 0) mode_verify();
    else if (!strcmp(argv[1], "hot_launch")) mode_hot_launch();
    else if (!strcmp(argv[1], "first_press")) mode_first_press();
    else if (!strcmp(argv[1], "budget")) mode_budget(0u);
    else if (!strcmp(argv[1], "budget_full")) mode_budget(1u);
    else if (!strcmp(argv[1], "rebind_saved")) mode_rebind_saved();
    else if (!strcmp(argv[1], "reopen_busy")) mode_reopen_busy();
    else if (!strcmp(argv[1], "menu_loss")) mode_menu_loss();
    else if (!strcmp(argv[1], "menu_lease")) mode_menu_lease();
    else return 2;
    printf("%s module-%s: %u/%u checks\n", failures ? "FAIL" : "PASS",
           argv[1], checks - failures, checks);
    return failures ? 1 : 0;
}
