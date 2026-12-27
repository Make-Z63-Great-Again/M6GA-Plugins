/* photo_enhance against stand-ins for z63.gate, z63.menu and
 * camera.photo.enhance: the two level rows, what they write, and what the
 * camera's own setting is afterwards. */
#include "menu2_fake_host.h"
#include "photo_enhance_policy.h"

#include <stdio.h>

#define GATE_BINDING UINT64_C(0x2222)
#define PHOTO_BINDING UINT64_C(0x3333)
#define FEATURE_ID 26u
#define SMOOTH "photoenh.smooth"
#define DARK "photoenh.dark"
#define ALL_FLAGS (FX_Z63_PHOTO_ENHANCE_FLAG_ALLOWED | FX_Z63_PHOTO_ENHANCE_FLAG_PREIMAGE | \
                   FX_Z63_PHOTO_ENHANCE_FLAG_ORDINARY | FX_Z63_PHOTO_ENHANCE_FLAG_READY)

int fenestra_module_entry(const FxModuleServices *base);

static FxServiceModule api;
static FxServiceExchange exchange;
static FakeMenu menu;
static uint32_t gate_on, smoothing, writes, saves, clears, save_fails, flags = ALL_FLAGS;
static uint32_t own;                    /* Port side: setting before the first write, plus one */
static uint8_t card[PE_ENHANCE_CFG_BYTES];
static uint32_t card_bytes, reads, read_fails;
static FxZ63PhotoEnhanceReport last;
static uint32_t step_ms = 10u;          /* time between two calls of the module */
static unsigned checks, failures;

#define CHECK(expr)                                                       \
    do {                                                                  \
        ++checks;                                                         \
        if (!(expr)) {                                                    \
            ++failures;                                                   \
            printf("FAIL line %u: %s\n", (unsigned)__LINE__, #expr);      \
        }                                                                 \
    } while (0)

static void port_reset(void) {
    if (own) smoothing = own - 1u;
    own = 0u;
    memset(&last, 0, sizeof(last));
}

static uint32_t call(const FxServiceRequest *q, FxServiceReply *a) {
    uint32_t op = (uint32_t)q->arg[2];
    if (q->arg[1] == GATE_BINDING) {
        a->value[0] = op == FX_Z63_GATE_LOOKUP ? FEATURE_ID : gate_on;
        return FX_OK;
    }
    if (q->arg[1] != PHOTO_BINDING) return FX_ARGUMENT;
    if (op == FX_Z63_PHOTO_ENHANCE_STATUS) {
        FxZ63PhotoEnhanceStatus status;
        memset(&status, 0, sizeof(status));
        status.flags = flags;
        status.smoothing_stock = smoothing;
        memcpy(a->data, &status, sizeof(status));
        a->bytes = (uint32_t)sizeof(status);
        return FX_OK;
    }
    if (op == FX_Z63_PHOTO_ENHANCE_WRITE_SMOOTHING) {
        if (!gate_on) return FX_CAPABILITY;
        if (!own) own = smoothing + 1u;
        memcpy(&smoothing, q->data, sizeof(smoothing));
        ++writes;
        return FX_OK;
    }
    if (op == FX_Z63_PHOTO_ENHANCE_REPORT) {
        memcpy(&last, q->data, sizeof(last));
        return FX_OK;
    }
    if (op == FX_Z63_PHOTO_ENHANCE_CLEAR) {
        ++clears;
        port_reset();
        return FX_OK;
    }
    if (op == FX_Z63_PHOTO_ENHANCE_CONFIG_READ) {
        ++reads;
        if (read_fails) return FX_IO;
        if (!card_bytes) return FX_EMPTY;
        memcpy(a->data, card, card_bytes);
        a->bytes = card_bytes;
        return FX_OK;
    }
    if (op == FX_Z63_PHOTO_ENHANCE_CONFIG_WRITE) {
        if (save_fails) return FX_IO;
        memcpy(card, q->data, sizeof(card));
        card_bytes = (uint32_t)sizeof(card);
        ++saves;
        return FX_OK;
    }
    return FX_ARGUMENT;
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
        a.value[0] = strcmp(name, FX_Z63_MENU_BINDING) == 0 ? FAKE_MENU_BINDING :
                     strcmp(name, FX_Z63_GATE_BINDING) == 0 ? GATE_BINDING :
                     strcmp(name, FX_Z63_PHOTO_ENHANCE_BINDING) == 0 ? PHOTO_BINDING : 0u;
        a.value[1] = FX_BIND_DEVICE;
        a.value[2] = FX_CALL_DEVICE;
        a.result = (uint32_t)(a.value[0] ? FX_OK : FX_CAPABILITY);
    } else if (q->operation == FX_S_PLATFORM && q->arg[0] == FX_BIND_CLOSE) {
        a.result = (uint32_t)FX_OK;
    } else if (q->operation == FX_S_PLATFORM && q->arg[1] == FAKE_MENU_BINDING) {
        fake_menu_call(&menu, q, &a);
    } else if (q->operation == FX_S_PLATFORM) {
        a.result = call(q, &a);
    }
    exchange.reply = a;
}

static void run(uint32_t ms) {
    for (uint32_t i = 0u; i < ms; i += step_ms) {
        CHECK(fenestra_module_entry(&api.base) == 0);
        answer();
        api.time_ms += step_ms;
    }
}

static void boot(uint32_t on, uint32_t camera) {
    ++api.generation;
    memset(&menu, 0, sizeof(menu));
    memset(&last, 0, sizeof(last));
    api.event = 0u;
    gate_on = on;
    smoothing = camera;
    own = 0u;
    reads = writes = saves = clears = 0u;
    flags = ALL_FLAGS;
    run(3000u);
}

static void stop(void) {
    api.event = FX_EVENT_STOP;
    run(10u);
    api.event = 0u;
    run(1000u);
}

static int shows(const char *id, uint32_t value, uint32_t visible, uint32_t enabled) {
    uint32_t h = fake_menu_handle(&menu, id);
    FxZ63Menu2Row *row = fake_menu_row(&menu, h);
    if (!row) return 0;
    if (menu.is_m3[h - FAKE_MENU_HANDLE]) {
        uint32_t eff_vis = gate_on ? 1u : 0u;
        uint32_t eff_en = (flags & FX_Z63_PHOTO_ENHANCE_FLAG_BUSY) ? 0u : 1u;
        return row->value == value && eff_vis == visible && eff_en == enabled;
    }
    return row->value == value && row->visible == visible && row->enabled == enabled;
}

int main(void) {
    uint32_t f, d;
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.exchange = &exchange;
    api.owner = 7u;
    api.capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;

    /* Switch off: only the switch row, nothing written. */
    boot(0u, 1u);
    CHECK(menu.live_count == 1u && reads == 0u && writes == 0u && saves == 0u);

    /* Late APP_READY and a failed read must not hide a gate change. */
    flags = ALL_FLAGS & ~(uint32_t)FX_Z63_PHOTO_ENHANCE_FLAG_READY;
    gate_on = 1u;
    run(2000u);
    CHECK(!reads && !writes && !saves);
    flags = ALL_FLAGS;
    read_fails = 1u;
    run(2000u);
    CHECK(reads && !writes && !saves);
    gate_on = 0u;
    run(1500u);
    uint32_t before = reads;
    read_fails = 0u;
    run(2000u);
    CHECK(reads == before && !writes && !saves);

    /* Switch on, no level ever chosen: the camera stays as it is, for both
     * settings of its own. */
    for (uint32_t camera = 0u; camera <= 1u; ++camera) {
        boot(1u, camera);
        CHECK(shows(SMOOTH, PE_FLICKER_SMOOTH_OFF, 1u, 1u));
        CHECK(shows(DARK, PE_DARK_CURRENT_STOCK, 1u, 1u));
        CHECK(smoothing == camera && writes == 0u && saves == 0u && !last.active);
        stop();
        CHECK(smoothing == camera && writes == 0u && menu.live_count <= 1u);
    }

    /* Choose a level: written, reported, saved, shown. */
    boot(1u, 0u);
    CHECK(fake_menu_press(&menu, SMOOTH, PE_FLICKER_SMOOTH_HIGH));
    run(1000u);
    CHECK(smoothing == 1u && saves == 1u && last.active == 1u);
    CHECK(last.flicker_level == PE_FLICKER_SMOOTH_HIGH && last.flicker_limit_q8 == 43u);
    CHECK(last.dark_level == PE_DARK_CURRENT_STOCK && last.lenr_units_floor == 0u);
    CHECK(shows(SMOOTH, PE_FLICKER_SMOOTH_HIGH, 1u, 1u));
    CHECK(fake_menu_press(&menu, DARK, PE_DARK_CURRENT_EXTENDED));
    run(1000u);
    CHECK(saves == 2u && last.dark_level == PE_DARK_CURRENT_EXTENDED &&
          last.lenr_units_floor == 352u && last.flicker_level == PE_FLICKER_SMOOTH_HIGH);
    CHECK(pe_enhance_cfg_decode(card, card_bytes, &f, &d) &&
          f == PE_FLICKER_SMOOTH_HIGH && d == PE_DARK_CURRENT_EXTENDED);
    stop();
    CHECK(smoothing == 0u && clears >= 1u);

    card[0] ^= 1u;
    boot(1u, 0u);
    CHECK(reads == 1u && !writes && !saves && !last.active);
    card[0] ^= 1u;

    /* The next start uses the saved levels; the switch off and on again too. */
    boot(1u, 0u);
    CHECK(smoothing == 1u && saves == 0u && last.lenr_units_floor == 352u);
    CHECK(shows(SMOOTH, PE_FLICKER_SMOOTH_HIGH, 1u, 1u));
    gate_on = 0u;
    run(1000u);
    CHECK(clears == 1u && smoothing == 0u && !last.active && !saves);
    CHECK(shows(SMOOTH, PE_FLICKER_SMOOTH_OFF, 0u, 1u) && shows(DARK, 0u, 0u, 1u));
    gate_on = 1u;
    run(2000u);
    CHECK(smoothing == 1u && last.flicker_level == PE_FLICKER_SMOOTH_HIGH);
    CHECK(shows(SMOOTH, PE_FLICKER_SMOOTH_HIGH, 1u, 1u) &&
          shows(DARK, PE_DARK_CURRENT_EXTENDED, 1u, 1u));

    /* Back to off: the camera's own setting returns. */
    CHECK(fake_menu_press(&menu, SMOOTH, PE_FLICKER_SMOOTH_OFF));
    run(1000u);
    CHECK(smoothing == 0u && last.flicker_limit_q8 == 0u && last.lenr_units_floor == 352u);

    /* Saved with smoothing off: a camera that has its own smoothing on keeps
     * it, also after the user changed it in the camera menu meanwhile. */
    boot(1u, 1u);
    CHECK(smoothing == 1u && writes == 0u);
    smoothing = 0u;
    run(1000u);
    CHECK(fake_menu_press(&menu, SMOOTH, PE_FLICKER_SMOOTH_LOW));
    run(1000u);
    CHECK(smoothing == 1u && last.flicker_limit_q8 == 86u);
    CHECK(fake_menu_press(&menu, SMOOTH, PE_FLICKER_SMOOTH_OFF));
    run(1000u);
    CHECK(smoothing == 0u);

    /* The card refuses the save: old level in force and on screen. */
    save_fails = 1u;
    CHECK(fake_menu_press(&menu, SMOOTH, PE_FLICKER_SMOOTH_HIGH));
    run(1500u);
    CHECK(smoothing == 0u && last.flicker_level == PE_FLICKER_SMOOTH_OFF);
    CHECK(shows(SMOOTH, PE_FLICKER_SMOOTH_OFF, 1u, 1u));
    save_fails = 0u;

    /* Recording: rows are greyed, a late press changes nothing. */
    flags = (ALL_FLAGS & ~(uint32_t)FX_Z63_PHOTO_ENHANCE_FLAG_ALLOWED) |
            FX_Z63_PHOTO_ENHANCE_FLAG_BUSY;
    run(1000u);
    CHECK(shows(SMOOTH, PE_FLICKER_SMOOTH_OFF, 1u, 0u));
    writes = 0u;
    CHECK(fake_menu_press(&menu, SMOOTH, PE_FLICKER_SMOOTH_HIGH));
    run(1000u);
    CHECK(writes == 0u && shows(SMOOTH, PE_FLICKER_SMOOTH_OFF, 1u, 0u));

    /* Waiting to adopt a saved setting must not mask a later switch-off. */
    boot(0u, 0u);
    flags = ALL_FLAGS & ~(uint32_t)FX_Z63_PHOTO_ENHANCE_FLAG_ALLOWED;
    gate_on = 1u;
    run(2000u);
    gate_on = 0u;
    run(1000u);
    CHECK(clears == 1u && !writes && !saves);
    flags = ALL_FLAGS;
    run(1000u);
    CHECK(!last.active && !writes && !saves);

    /* Calls far apart: the camera setting and the switch are still read. */
    card_bytes = 0u;
    step_ms = 200u;
    boot(1u, 1u);
    run(30000u);
    smoothing = 0u;
    run(200u);
    CHECK(fake_menu_press(&menu, SMOOTH, PE_FLICKER_SMOOTH_LOW));
    run(8000u);
    CHECK(smoothing == 1u && last.flicker_limit_q8 == 86u);
    CHECK(fake_menu_press(&menu, SMOOTH, PE_FLICKER_SMOOTH_OFF));
    run(8000u);
    CHECK(smoothing == 0u);
    gate_on = 0u;
    run(10000u);
    CHECK(clears == 1u && !last.active);
    CHECK(shows(SMOOTH, PE_FLICKER_SMOOTH_OFF, 0u, 1u));
    CHECK(menu.bad_requests == 0u);

    printf("photo_enhance module: %u checks, %u failed\n", checks, failures);
    return failures ? 1 : 0;
}
