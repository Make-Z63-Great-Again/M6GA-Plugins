/* Real C2.01 service entry points, with host RAM in place of the camera. */
#include <assert.h>
#include <string.h>
#include "services.h"
#include "ms_addrs.h"
#include "grid.h"
#include "language.h"
#include "highlight_metering.h"
#include "ui_theme_internal.h"

static uint32_t prop = 4, locale = 1;
static int readable = 1;
static int shot_ready = 1;
static uint64_t icons;

int fx_z63_port_master_on(void) { return 1; }
uint64_t fx_test_ticks(void) { return 0u; }
const volatile uint8_t *fx_test_view(uint64_t address, uint64_t size) {
    static const uint32_t branch = 0x14000000;
    static const uint64_t colours = Z63_THEME_COLOUR_TABLE;
    static const uint32_t stock_shot = Z63_HL_SHOT_STOCK;
    if (address == Z63_HL_SHOT_SITE && !shot_ready) return (const uint8_t *)&stock_shot;
    if (address == Z63_LANG_PROP_ADDR) return readable ? (const uint8_t *)&prop : 0;
    if (address == Z63_LANG_LOCALE_ADDR) return (const uint8_t *)&locale;
    if (address == Z63_THEME_ICON_VAR) return (const uint8_t *)&icons;
    if (address == Z63_THEME_COLOUR_VAR) return (const uint8_t *)&colours;
    assert(size == sizeof branch);
    return (const uint8_t *)&branch;
}
FxResult fx_platform_module_transfer(FxPlatformOwner *o, uint64_t a, void *p, uint32_t n, uint32_t w) {
    (void)o; (void)a; (void)p; (void)n; (void)w;
    return FX_CAPABILITY;
}

static FxServiceReply reply;
static FxResult call(const FxZ63ModuleService *svc, uint32_t op, const void *data, uint32_t bytes) {
    FxServiceRequest req = {.bytes = bytes};
    if (bytes) memcpy(req.data, data, bytes);
    memset(&reply, 0, sizeof reply);
    return svc->call(0, op, &req, &reply);
}

static void grid(void) {
    const FxZ63ModuleService *svc = &fx_z63_grid_service;
    GridUnlock unlock = {1, 2, 4, 0};
    assert(call(svc, GRID_SET_UNLOCK, &unlock, sizeof unlock) == FX_OK);
    fx_grid_select_from_menu(0, 5);
    fx_grid_select_from_menu(1, 7);
    assert(call(svc, GRID_STATUS, 0, 0) == FX_OK);
    GridStatus st;
    memcpy(&st, reply.data, sizeof st);
    assert(st.unlocked && st.photo == 5 && st.video == 7);
    svc->stop();
    fx_grid_select_from_menu(1, 4);  /* late g17 activation */
    assert(call(svc, GRID_STATUS, 0, 0) == FX_OK);
    memcpy(&st, reply.data, sizeof st);
    assert(!st.unlocked && st.photo == GRID_OFF && st.video == GRID_OFF);
}

static void language(void) {
    const FxZ63ModuleService *svc = &fx_z63_language_service;
    LanguageSet unlock = {LANG_PRESET_UNLOCK_ONLY, 0};
    for (int stop = 0; stop < 2; ++stop) {
        assert(call(svc, LANG_SET, &unlock, sizeof unlock) == FX_OK);
        assert(fx_lang_unlock_active);
        prop = 0x1a; locale = 8;  /* stock menu choice */
        assert(call(svc, LANG_STATUS, 0, 0) == FX_OK);
        LanguageStatus st;
        memcpy(&st, reply.data, sizeof st);
        assert(st.unlocked && st.prop == prop && st.locale == locale);
        if (stop) svc->stop();
        else assert(call(svc, LANG_RESTORE, 0, 0) == FX_OK);
        assert(!fx_lang_unlock_active && prop == 4 && locale == 1);
        svc->stop();
    }
    readable = 0;
    assert(call(svc, LANG_SET, &unlock, sizeof unlock) == FX_INTEGRITY);
    assert(!fx_lang_unlock_active);
    assert(call(svc, LANG_STATUS, 0, 0) == FX_INTEGRITY);
    readable = 1;
}

static void metering(void) {
    const FxZ63ModuleService *svc = &fx_z63_highlight_service;
    HighlightSet set = {12, 0};
    assert(call(svc, HIGHLIGHT_SET, &set, sizeof set) == FX_OK);
    set.extra = 13;
    assert(call(svc, HIGHLIGHT_SET, &set, sizeof set) == FX_ARGUMENT);
    assert(fx_highlight_value(32, 32) == 13 * 32);
    shot_ready = 0;
    set.extra = 0;
    assert(call(svc, HIGHLIGHT_SET, &set, sizeof set) == FX_STATE);
    assert(fx_highlight_value(32, 32) == 32);
    set.extra = -2;
    assert(call(svc, HIGHLIGHT_SET, &set, sizeof set) == FX_STATE);
    assert(fx_highlight_value(32, 32) == 32);
    shot_ready = 1;
    assert(call(svc, HIGHLIGHT_SET, &set, sizeof set) == FX_OK);
    assert(fx_highlight_value(32, 32) == -32);
    svc->stop();
    assert(fx_highlight_value(32, 32) == 32);
}

static void theme(void) {
    /* Seed a published table and an unfinished transaction, without decoding assets. */
    static Look active, pending;
    static uint8_t icon;
    active.icon = &icon;
    icons = (uintptr_t)&icon;
    fx_th_shown = &active;
    fx_th_tx.number = 1;
    fx_th_tx.look = &pending;
    fx_z63_ui_theme_service.stop();
    assert(!fx_th_tx.number && !fx_th_tx.look && !fx_th_shown);
    assert(icons == fx_theme_stock(FX_THEME_ICONS));
    icons = 123;
    fx_z63_ui_theme_service.stop();
    assert(icons == 123);
}

int main(int argc, char **argv) {
    assert(argc == 2);
    if (!strcmp(argv[1], "grid_unlock")) grid();
    else if (!strcmp(argv[1], "lang_switch")) language();
    else if (!strcmp(argv[1], "hlrange")) metering();
    else if (!strcmp(argv[1], "theme")) theme();
    else return 1;
    return 0;
}
