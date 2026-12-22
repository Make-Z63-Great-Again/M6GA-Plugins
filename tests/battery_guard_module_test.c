/* battery_guard against stand-ins for its three services: choices, saving, status text, refusals. */
#include "menu2_fake_host.h"
#include "port_power_status.h"
#include "battery_guard_policy.h"
#include <stdio.h>

int fenestra_module_entry(const FxModuleServices *base);

#define POWER UINT64_C(0x2222)
#define CONFIG UINT64_C(0x3333)
static FxServiceModule api;
static FxServiceExchange exchange;
static FakeMenu menu;
static FxZ63CardConfigRecord file;
static uint32_t has_file, reads, saves, floors, floor_now, no_power, floor_fails;
static FxResult load_result, save_result;
static PortPowerInfo power;
static unsigned checks, failures;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static void serve(void)
{
    const FxServiceRequest *q = &exchange.request;
    FxServiceReply *r = &exchange.reply;
    if (!q->sequence || q->sequence == r->sequence) return;
    memset(r, 0, sizeof(*r));
    r->result = (uint32_t)FX_ARGUMENT;
    if (q->operation == FX_S_PLATFORM && q->arg[0] == FX_BIND_OPEN) {
        const char *name = (const char *)q->data;
        r->value[0] = !strcmp(name, FX_Z63_MENU_BINDING) ? FAKE_MENU_BINDING :
            !strcmp(name, FX_Z63_CARD_CONFIG_BINDING) ? CONFIG :
            !strcmp(name, PORT_POWER_SERVICE) && !no_power ? POWER : 0u;
        r->value[1] = FX_BIND_DEVICE; r->value[2] = FX_CALL_DEVICE;
        r->result = (uint32_t)(r->value[0] ? FX_OK : FX_CAPABILITY);
    } else if (q->operation == FX_S_PLATFORM && q->arg[0] == FX_BIND_CALL && q->arg[1] == FAKE_MENU_BINDING) {
        fake_menu_call(&menu, q, r);
    } else if (q->operation == FX_S_PLATFORM && q->arg[0] == FX_BIND_CALL && q->arg[1] == CONFIG) {
        FxZ63CardConfigRecord in;
        memcpy(&in, q->data, sizeof(in));
        CHECK(q->bytes == sizeof(in) && in.path == FX_Z63_CARD_CONFIG_PATH_PLUGIN);
        if (q->arg[2] == FX_Z63_CARD_CONFIG_READ) {
            ++reads;
            r->result = (uint32_t)(load_result != FX_OK ? load_result : has_file ? FX_OK : FX_EMPTY);
            memcpy(r->data, &file, sizeof(file)); r->bytes = sizeof(file);
        } else {
            ++saves;
            r->result = (uint32_t)save_result;
            if (save_result == FX_OK) { file = in; has_file = 1u; }
        }
    } else if (q->operation == FX_S_PLATFORM && q->arg[0] == FX_BIND_CALL && q->arg[1] == POWER) {
        if (q->arg[2] == PORT_POWER_FLOOR) {
            PortPowerFloor f;
            memcpy(&f, q->data, sizeof(f));
            ++floors;
            if (floor_fails) { r->result = (uint32_t)FX_IO; goto done; }
            floor_now = f.percent;
        }
        power.floor = floor_now;
        power.flags = floor_now && power.source == PORT_POWER_BATTERY && power.percent < floor_now ? PORT_POWER_HOLD_FILES : 0u;
        memcpy(r->data, &power, sizeof(power)); r->bytes = sizeof(power);
        r->result = (uint32_t)FX_OK;
    }
done:
    r->sequence = q->sequence;
}
static void run(uint32_t ms)
{
    for (uint32_t t = 0u; t < ms; t += 10u) {
        api.time_ms += 10u;
        (void)fenestra_module_entry((const FxModuleServices *)&api);
        serve();
    }
}
static void start(void)
{
    ++api.generation;
    memset(&exchange, 0, sizeof(exchange));
    memset(&menu, 0, sizeof(menu));
    reads = saves = floors = floor_now = 0u;
    run(1500u);
}
static int status_is(const uint16_t *want)
{
    const FxZ63Menu2Row *row = fake_menu_row(&menu, fake_menu_handle(&menu, "batguard.status"));
    uint32_t i = 0u;
    if (!row) return 0;
    while (want[i] && row->options[0][i] == want[i]) ++i;
    return !want[i] && !row->options[0][i];
}
static uint32_t length(const uint16_t *s)
{
    uint32_t n = 0u;
    while (s[n]) ++n;
    return n;
}
/* what the Port accepts: 16 units in a title, 30 in a help text, 12 in an option */
static int texts_fit(void)
{
    for (uint32_t i = 0u; i < menu.count; ++i) {
        const FxZ63Menu2Row *r = &menu.row[i];
        if (length(r->title_zh) > 16u || length(r->title_en) > 16u || length(r->help_zh) > 30u || length(r->help_en) > 30u)
            return 0;
        for (uint32_t k = 0u; k < r->option_count; ++k)
            if (!length(r->options[k]) || length(r->options[k]) > 12u) return 0;
    }
    return 1;
}
static uint32_t choice(void)
{
    const FxZ63Menu2Row *row = fake_menu_row(&menu, fake_menu_handle(&menu, "batguard.level"));
    return row ? row->value : 99u;
}

int main(void)
{
    /* policy */
    uint8_t record[BG_RECORD_BYTES];
    for (uint32_t i = 0u; i < 4u; ++i) { bg_pack(i, record); CHECK(bg_unpack(record) == i && bg_floor(i) == 10u * i); }
    record[5] ^= 1u; CHECK(bg_unpack(record) == 0u);
    bg_pack(2u, record); record[4] = 2u; CHECK(bg_unpack(record) == 0u);
    memset(record, 0xff, sizeof(record)); CHECK(bg_unpack(record) == 0u && bg_floor(4u) == 0u);

    memset(&api, 0, sizeof(api));
    api.base.abi = FX_ABI; api.base.bytes = sizeof(api); api.service_abi = FX_SERVICE_ABI;
    api.exchange = &exchange; api.owner = 7u; api.event = FX_EVENT_TICK; api.time_ms = 1000u;
    power = (PortPowerInfo){.abi = 1u, .bytes = sizeof(power), .source = PORT_POWER_BATTERY, .percent = 64u};

    /* first start: off, no floor asked for, nothing saved */
    start();
    CHECK(menu.live_count == 2u && choice() == 0u && !floors && !saves && !menu.bad_requests);
    CHECK(status_is(u"64%") && texts_fit());
    power.percent = 5u; run(3000u);
    CHECK(status_is(u"5%"));

    /* on: floor first, then saved, then shown as held */
    CHECK(fake_menu_press(&menu, "batguard.level", 2u)); run(1000u);
    CHECK(floor_now == 20u && saves == 1u && choice() == 2u && has_file && status_is(u"5% 已停写") && texts_fit());
    power.percent = 100u; run(3000u); CHECK(status_is(u"100%"));
    power.source = PORT_POWER_EXTERNAL; power.percent = PORT_POWER_NO_PERCENT; run(3000u); CHECK(status_is(u"外接供电"));
    power.source = PORT_POWER_UNKNOWN; run(3000u); CHECK(status_is(u"未知"));
    power.source = PORT_POWER_BATTERY; power.percent = 40u;

    /* the next start takes it from the file and does not write it again */
    start(); CHECK(choice() == 2u && floor_now == 20u && floors == 1u && !saves && reads == 1u);

    /* a save that fails is shown and tried again */
    save_result = FX_IO; CHECK(fake_menu_press(&menu, "batguard.level", 3u)); run(1000u);
    CHECK(floor_now == 30u && choice() == 3u && status_is(u"40% 未保存") && bg_unpack(file.record) == 2u);
    save_result = FX_OK; run(6000u); CHECK(status_is(u"40%") && bg_unpack(file.record) == 3u);

    /* a floor that is refused: the old choice stays in force and on screen, nothing is saved */
    floor_fails = 1u; saves = 0u; CHECK(fake_menu_press(&menu, "batguard.level", 1u)); run(2500u);
    CHECK(choice() == 3u && floor_now == 30u && !saves && bg_unpack(file.record) == 3u);
    floor_fails = 0u;

    /* off again */
    CHECK(fake_menu_press(&menu, "batguard.level", 0u)); run(1000u);
    CHECK(!floor_now && choice() == 0u && bg_unpack(file.record) == 0u);
    start(); CHECK(choice() == 0u && !floors);

    /* a damaged file reads as off; a busy card is asked again */
    file.record[5] = 3u; start(); CHECK(choice() == 0u && !floors);
    bg_pack(1u, file.record); load_result = FX_BUSY; start(); CHECK(!menu.count);
    load_result = FX_OK; run(2500u); CHECK(choice() == 1u && floor_now == 10u);

    /* a Port without the service: no rows, so no switch that does nothing */
    no_power = 1u; start(); run(5000u); CHECK(!menu.count);
    printf("battery_guard: %u checks, %u failed\n", checks, failures);
    return failures != 0u;
}
