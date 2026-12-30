/* r3d_ne against stand-ins for the camera, menu and card services: the choice
 * is written to the plugin's own record and used again at the next start. */
#include "menu2_fake_host.h"
#include "r3d_ne_policy.h"

#include <stdio.h>

#define R3D_BINDING UINT64_C(0x2222)
#define CONFIG_BINDING UINT64_C(0x3333)
#define FILES_BINDING UINT64_C(0x4444)
#define PROBE_BINDING UINT64_C(0x6666)
#define ROW "r3d_ne.gate"

int fenestra_module_entry(const FxModuleServices *base);

static FxServiceModule api;
static FxServiceExchange exchange;
static FakeMenu menu;
static r3d_ne_status_t camera = {1u, 1u, 0u, 0u, 0u, 0u};
static uint8_t card[FX_Z63_CARD_CONFIG_RECORD_BYTES];
static uint32_t app_ready, card_busy, saves, early_calls, sets;
static uint32_t recording, reject_set, checked, syncs;
static uint32_t busy_pick, busy_verify;
static uint32_t restored_type, legacy_set;
static uint32_t reject_badge, rejected_badges;
static unsigned checks, failures;

#define CHECK(expr)                                                       \
    do {                                                                  \
        ++checks;                                                         \
        if (!(expr)) {                                                    \
            ++failures;                                                   \
            printf("FAIL line %u: %s\n", (unsigned)__LINE__, #expr);      \
        }                                                                 \
    } while (0)

static void config_call(const FxServiceRequest *q, FxServiceReply *a) {
    FxZ63CardConfigRecord record;
    if (!app_ready) ++early_calls;
    if (card_busy) {
        a->result = (uint32_t)FX_BUSY;
        return;
    }
    if (q->bytes != sizeof(record)) return;
    memcpy(&record, q->data, sizeof(record));
    if (record.path != FX_Z63_CARD_CONFIG_PATH_PLUGIN) return;
    if (q->arg[2] == FX_Z63_CARD_CONFIG_WRITE) {
        if (record.bytes != sizeof(card)) return;
        memcpy(card, record.record, sizeof(card));
        ++saves;
    }
    memcpy(record.record, card, sizeof(card));
    record.bytes = (uint32_t)sizeof(card);
    memcpy(a->data, &record, sizeof(record));
    a->bytes = (uint32_t)sizeof(record);
    a->result = (uint32_t)FX_OK;
}

/* card.files as the Port offers it to plugins: files open for reading only. */
static void files_call(const FxServiceRequest *q, FxServiceReply *a) {
    FxFileRequest file;
    memcpy(&file, q->data, sizeof(file));
    a->result = q->arg[2] == FX_FILE_OPEN && file.mode == FX_FILE_READ_ONLY
        ? (uint32_t)FX_EMPTY : (uint32_t)FX_ARGUMENT;
}

static void answer(void) {
    const FxServiceRequest *q = &exchange.request;
    FxServiceReply a;
    if (q->sequence == exchange.reply.sequence) return;
    memset(&a, 0, sizeof(a));
    a.sequence = q->sequence;
    a.result = (uint32_t)FX_ARGUMENT;
    if (q->operation == FX_S_PLATFORM && q->arg[0] == FX_BIND_OPEN) {
        const char *name = (const char *)q->data;
        a.result = (uint32_t)FX_OK;
        a.value[1] = FX_BIND_DEVICE;
        a.value[2] = FX_CALL_DEVICE;
        if (strcmp(name, FX_Z63_MENU_BINDING) == 0) {
            a.value[0] = FAKE_MENU_BINDING;
        } else if (strcmp(name, R3D_NE_BINDING) == 0) {
            a.value[0] = R3D_BINDING;
        } else if (!app_ready && strcmp(name, "z63.file") != 0) {
            ++early_calls;
            a.result = (uint32_t)FX_INTERRUPTED;
        } else if (strcmp(name, FX_Z63_CARD_CONFIG_BINDING) == 0) {
            a.value[0] = CONFIG_BINDING;
        } else if (strcmp(name, "card.files") == 0) {
            a.value[0] = FILES_BINDING;
        } else if (strcmp(name, "z63.file") == 0) {
            a.value[0] = PROBE_BINDING;
        } else {
            a.result = (uint32_t)FX_CAPABILITY;
        }
    } else if (q->operation == FX_S_PLATFORM && q->arg[0] == FX_BIND_CLOSE) {
        a.result = (uint32_t)FX_OK;
    } else if (q->operation == FX_S_PLATFORM && q->arg[1] == FAKE_MENU_BINDING) {
        if (reject_badge && q->arg[2] == FX_Z63_M3_CMD(FX_Z63_MENU3_BADGE_BIND)) {
            ++rejected_badges;
            a.result = (uint32_t)FX_CAPABILITY;
        } else {
            fake_menu_call(&menu, q, &a);
        }
        if (q->arg[2] == FX_Z63_M3_CMD(FX_Z63_MENU3_SET_VALUE) && a.result == FX_OK) {
            FxZ63Menu3SetValue sv;
            memcpy(&sv, q->data, sizeof(sv));
            ++syncs;
            checked = (uint32_t)sv.value;
        }
    } else if (q->operation == FX_S_PLATFORM && q->arg[1] == CONFIG_BINDING) {
        config_call(q, &a);
    } else if (q->operation == FX_S_PLATFORM && q->arg[1] == FILES_BINDING) {
        files_call(q, &a);
    } else if (q->operation == FX_S_PLATFORM && q->arg[1] == R3D_BINDING) {
        a.result = (uint32_t)FX_OK;
        if (q->arg[2] == R3D_NE_SERVICE_STATUS && (busy_pick || (busy_verify && camera.enabled))) {
            if (busy_pick) --busy_pick; else --busy_verify;
            a.result = (uint32_t)FX_BUSY;
        } else if (reject_set && q->arg[2] == R3D_NE_SERVICE_SET) {
            a.result = (uint32_t)FX_IO;
        } else if (recording && q->arg[2] == R3D_NE_SERVICE_CLEAR) {
            a.result = (uint32_t)FX_BUSY;
        } else if (q->arg[2] != R3D_NE_SERVICE_STATUS) {
            if (q->arg[2] == R3D_NE_SERVICE_SET) {
                r3d_ne_set_t set;
                CHECK(q->bytes == sizeof(set));
                memcpy(&set, q->data, sizeof(set));
                CHECK(set.mode_selector == R3D_NE_REQUEST_SELECT && set.enabled == 1u &&
                      set.expected_revision == camera.revision && set.flags == 0u);
                restored_type = camera.mode_id;
                camera.mode_id = legacy_set ? 7u : R3D_NE_FILE_TYPE_NRAW;
                camera.enabled = 1u;
            } else if (camera.enabled) {
                camera.mode_id = restored_type;
                camera.enabled = 0u;
            }
            ++camera.revision;
            ++sets;
        }
        camera.state = camera.enabled ? R3D_NE_STATE_ARMED : 0u;
        camera.flags = app_ready ? 2u : 0u;
        memcpy(a.data, &camera, sizeof(camera));
        a.bytes = (uint32_t)sizeof(camera);
    }
    exchange.reply = a;
}

static void run(uint32_t ms) {
    for (uint32_t i = 0u; i < ms; i += 10u) {
        CHECK(fenestra_module_entry(&api.base) == 0);
        answer();
        api.time_ms += 10u;
    }
}

static int saved(uint32_t want) {
    uint32_t value = 9u, unused = 0u;
    return r3d_ne_config_decode(card, &value, &unused) && value == want;
}

static uint32_t mutex_handle(void) {
    for (uint32_t i = 0u; i < menu.m3_count; ++i)
        if (menu.m3_used[i] && menu.m3_op[i] == FX_Z63_MENU3_MUTEX_OPTION)
            return FAKE_M3_HANDLE + i;
    return 0u;
}

static void press_m3(uint32_t kind, uint32_t opt_id) {
    checked = kind == FX_Z63_M3_EV_MUTEX_SELECT;
    menu.m3_ev = (FxZ63Menu3Event){
        mutex_handle(), kind, 2u, FX_Z63_M3_PAGE_VIDEO_FILE, opt_id, 1u, 0u, 0u
    };
    menu.m3_ev_ready = 1u;
}

int main(int argc, char **argv) {
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.exchange = &exchange;
    api.time_ms = 1000u;
    api.capabilities = FX_SDK_QUERY | FX_SDK_FILES | FX_SDK_MENU | FX_SDK_BINDING;
    reject_badge = argc > 1 && strcmp(argv[1], "early-action") == 0;

    if (argc > 1 && strcmp(argv[1], "inflight-pick") == 0) {
        app_ready = 1u;
        r3d_ne_config_encode(0u, 0u, card);
        /* Pick after the queue check but before the initial SET_VALUE lands. */
        for (unsigned i = 0u; i < 100u && !syncs; ++i) {
            CHECK(fenestra_module_entry(&api.base) == 0);
            if (exchange.request.arg[1] == FAKE_MENU_BINDING &&
                exchange.request.arg[2] == FX_Z63_M3_CMD(FX_Z63_MENU3_SET_VALUE))
                press_m3(FX_Z63_M3_EV_MUTEX_SELECT, FX_Z63_M3_FILE_SINGLE_ID);
            answer();
            api.time_ms += 10u;
        }
        CHECK(syncs == 1u && !checked && menu.m3_ev_ready);
        run(1000u);
        CHECK(checked && syncs == 2u && camera.enabled && saved(1u));
        return failures ? 1 : 0;
    }

    if (argc > 1 && strcmp(argv[1], "queued-pick") == 0) {
        app_ready = 1u;
        r3d_ne_config_encode(0u, 0u, card);
        for (unsigned i = 0u; i < 100u && !mutex_handle(); ++i) run(10u);
        CHECK(mutex_handle());
        /* The native row is already selectable before the first status sync. */
        press_m3(FX_Z63_M3_EV_MUTEX_SELECT, FX_Z63_M3_FILE_SINGLE_ID);
        run(1000u);
        CHECK(camera.enabled && saved(1u) && sets == 1u);
        CHECK(checked && syncs == 1u && menu.m3_last_badge.handle == mutex_handle());
        press_m3(FX_Z63_M3_EV_STOCK_SELECT, 0x3184u);
        run(1000u);
        CHECK(!checked && syncs == 2u && !camera.enabled && saved(0u));

        /* A retired badge must not prevent STOP from removing the option. */
        for (unsigned i = 0u; i < menu.m3_count; ++i) {
            if (menu.m3_op[i] != FX_Z63_MENU3_BADGE_BIND) continue;
            menu.m3_used[i] = 0u;
            --menu.m3_live;
        }
        api.event = FX_EVENT_STOP;
        run(500u);
        CHECK(!mutex_handle() && !menu.m3_live);
        return failures ? 1 : 0;
    }

    /* The last session left it on. Nothing touches the card before the camera
     * is ready, and a busy card is read later. */
    r3d_ne_config_encode(1u, 0u, card);
    run(3000u);
    CHECK(early_calls == 0u && camera.enabled == 0u);
    if (reject_badge) {
        CHECK(rejected_badges == 1u && menu.m3_live == 1u && mutex_handle());
    } else {
        CHECK(menu.m3_live == 2u && menu.m3_badges == 1u &&
              menu.m3_last_badge.group == 2u &&
              menu.m3_last_badge.page_id == FX_Z63_M3_PAGE_VIDEO_ROOT &&
              menu.m3_last_badge.row_id == 0x31b8u &&
              menu.m3_last_badge.handle == mutex_handle() &&
              strcmp(menu.m3_last_mutex.badge, "R3D NE") == 0);
        CHECK(fake_menu_fits(menu.m3_last_mutex.help_zh, FX_Z63_MENU3_HELP_UTF16, 30u) &&
              fake_menu_fits(menu.m3_last_mutex.help_en, FX_Z63_MENU3_HELP_UTF16, 30u));
    }
    if (argc > 1 && strcmp(argv[1], "stock-before-load") == 0) {
        camera.mode_id = R3D_NE_FILE_TYPE_NRAW;
        app_ready = card_busy = 1u;
        run(3000u);
        press_m3(FX_Z63_M3_EV_STOCK_SELECT, 0x3184u);
        run(500u);
        card_busy = 0u;
        run(3000u);
        CHECK(!camera.enabled && camera.mode_id == R3D_NE_FILE_TYPE_NRAW &&
              saves == 1u && saved(0u));
        return failures ? 1 : 0;
    }
    if (argc > 1) {
        r3d_ne_config_encode(0u, 0u, card);
        press_m3(FX_Z63_M3_EV_MUTEX_SELECT, FX_Z63_M3_FILE_SINGLE_ID);
        run(1500u);
        CHECK(early_calls == 0u && sets == 0u);
        app_ready = 1u;
        run(2000u);
        CHECK(camera.enabled == 1u && saves == 1u && saved(1u));
        return failures ? 1 : 0;
    }
    app_ready = card_busy = 1u;
    run(3000u);
    CHECK(camera.enabled == 0u);
    card_busy = 0u;
    run(3000u);
    CHECK(camera.enabled == 1u && saves == 0u);
    /* The stock UI may already have applied a native pick before polling. */
    r3d_ne_config_encode(0u, 0u, card);
    press_m3(FX_Z63_M3_EV_MUTEX_SELECT, FX_Z63_M3_FILE_SINGLE_ID);
    run(500u);
    CHECK(saves == 1u && saved(1u));
    saves = 0u;

    CHECK(fake_menu_press(&menu, ROW, 2u));
    run(500u);
    CHECK(camera.enabled == 1u && saves == 0u);
    /* A long take can outlast the immediate retries. Save only after CLEAR. */
    recording = 1u;
    CHECK(fake_menu_press(&menu, ROW, 0u));
    run(3000u);
    CHECK(camera.enabled == 1u && saves == 0u && menu.m3_live == 0u && menu.m3_unregs == 2u);
    recording = 0u;
    run(2000u);
    CHECK(camera.enabled == 0u && saves == 1u && saved(0u));

    /* Turning the gate back on restores the entry and badge without selecting R3D. */
    CHECK(fake_menu_press(&menu, ROW, 1u));
    run(1000u);
    CHECK(camera.enabled == 0u && menu.m3_live == 2u && menu.m3_badges == 2u &&
          menu.m3_last_badge.handle == mutex_handle());

    /* The native registry checks the row before the device answers SET. */
    reject_set = 1u;
    press_m3(FX_Z63_M3_EV_MUTEX_SELECT, FX_Z63_M3_FILE_SINGLE_ID);
    run(1000u);
    CHECK(!checked && !camera.enabled && saves == 1u && menu.m3_live == 2u);
    reject_set = 0u;

    /* Native selection on 0x0116 turns R3D NE on; stock selection keeps gate on. */
    card_busy = 1u;
    press_m3(FX_Z63_M3_EV_MUTEX_SELECT, FX_Z63_M3_FILE_SINGLE_ID);
    run(3000u);
    CHECK(camera.enabled == 1u && saves == 1u);
    press_m3(FX_Z63_M3_EV_STOCK_SELECT, 0u);
    run(3000u);
    CHECK(camera.enabled == 0u && menu.m3_live == 2u);
    press_m3(FX_Z63_M3_EV_MUTEX_SELECT, FX_Z63_M3_FILE_SINGLE_ID);
    run(3000u);
    card_busy = 0u;
    run(3000u);
    CHECK(camera.enabled == 1u && saves == 2u && saved(1u));
    /* A stock format change can precede delivery of its menu event. */
    camera.enabled = 0u;
    ++camera.revision;
    press_m3(FX_Z63_M3_EV_MUTEX_SELECT, FX_Z63_M3_FILE_SINGLE_ID);
    run(1000u);
    CHECK(camera.enabled && checked);
    CHECK(menu.m3_mutexes == 2u && menu.m3_last_mutex.page_id == FX_Z63_M3_PAGE_VIDEO_FILE &&
          menu.m3_last_mutex.option_id == FX_Z63_M3_FILE_SINGLE_ID &&
          (menu.m3_last_mutex.flags & FX_Z63_M3_FLAG_KEEP_GATE) != 0u);
    CHECK(fake_menu_handle(&menu, "r3d_ne.mode") == 0u);

    /* A contended read before or after SET must not lose the pick or repeat SET. */
    press_m3(FX_Z63_M3_EV_STOCK_SELECT, 0u);
    run(1000u);
    CHECK(!camera.enabled && saved(0u));
    unsigned before_sets = sets, before_saves = saves;
    busy_pick = busy_verify = 1u;
    press_m3(FX_Z63_M3_EV_MUTEX_SELECT, FX_Z63_M3_FILE_SINGLE_ID);
    run(1000u);
    CHECK(!busy_pick && !busy_verify && camera.enabled && checked);
    CHECK(sets == before_sets + 1u && saves == before_saves + 1u && saved(1u));

    /* Port deselects R3D before delivering a confirmed same-type N-RAW pick. */
    CHECK(camera.mode_id == R3D_NE_FILE_TYPE_NRAW);
    camera.enabled = 0u;
    ++camera.revision;
    press_m3(FX_Z63_M3_EV_STOCK_SELECT, 0x3184u);
    run(1000u);
    CHECK(!checked && !camera.enabled && camera.mode_id == R3D_NE_FILE_TYPE_NRAW &&
          saved(0u));

    /* A v1 service returning legacy format 7 cannot confirm or save SET. */
    legacy_set = 1u;
    before_saves = saves;
    press_m3(FX_Z63_M3_EV_MUTEX_SELECT, FX_Z63_M3_FILE_SINGLE_ID);
    run(1000u);
    CHECK(camera.enabled && camera.mode_id == 7u && !checked &&
          saves == before_saves && saved(0u));

    api.event = FX_EVENT_STOP;
    run(1000u);
    CHECK(!camera.enabled && menu.m3_live == 0u && menu.m3_unregs == 4u);

    printf("%s r3d_ne module: %u checks, %u failures\n",
           failures ? "FAIL" : "PASS", checks, failures);
    return failures ? 1 : 0;
}
