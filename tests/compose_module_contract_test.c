/* compose against stand-ins for z63.menu v2, z63.gate, camera.card.config and camera.display.scene. */
#include "menu2_fake_host.h"
#include "compose_policy.h"
#include "port_scene_view.h"

#include <stdio.h>

#define GATE UINT64_C(0x2222)
#define CONFIG UINT64_C(0x3333)
#define SCENE UINT64_C(0x4444)
enum { FEATURE = 3u };

int fenestra_module_entry(const FxModuleServices *base);

static FxServiceModule api;
static FxServiceExchange exchange;
static FakeMenu menu;
static struct {
    uint32_t on, kept, sets, scene, caps, live, submits, hides, scenes_asked, reads, writes, refuse_write, no_card, refuse_submit;
    FxZ63CardConfigRecord file;
    uint32_t have_file, rects;
    uint16_t w, h;
    FxSceneView view;
    FxSceneCommand shown[16];
} port;
static uint32_t unexpected, checks, failures;

#define CHECK(e) do { ++checks; if (!(e)) { ++failures; printf("FAIL line %d: %s\n", __LINE__, #e); } } while (0)

static void scene_call(const FxServiceRequest *q, FxServiceReply *a)
{
    ++port.scenes_asked;
    if (!port.on) { port.rects = 0u; a->result = (uint32_t)FX_CAPABILITY; return; }        /* the Port takes it away */
    a->result = (uint32_t)FX_OK;
    if (q->arg[2] == FX_SCENE_QUERY) {
        const FxSceneInfo info = {FX_SCENE_ABI, sizeof info, 32u, FX_SCENE_EXTENT, 6u, 1u, 1u, port.caps};
        memcpy(a->data, &info, sizeof info); a->bytes = sizeof info;
    } else if (q->arg[2] == FX_SCENE_VIEW) {
        port.view.abi = FX_SCENE_ABI; port.view.bytes = sizeof port.view;
        port.view.flags = port.live ? FX_SCENE_VIEW_LIVE : 0u;
        memcpy(a->data, &port.view, sizeof port.view); a->bytes = sizeof port.view;
    } else if (q->arg[2] == FX_SCENE_SUBMIT) {
        FxSceneSubmission s;
        memcpy(&s, q->data, sizeof s);
        if (q->bytes != sizeof s || s.page != FX_SCENE_GLOBAL_PAGE || !s.count || s.count > 16u) { a->result = (uint32_t)FX_ARGUMENT; return; }
        if (port.refuse_submit || !port.live) { a->result = (uint32_t)FX_STATE; return; }
        memcpy(port.shown, (const void *)(uintptr_t)s.commands, s.count * sizeof *port.shown);
        port.w = (uint16_t)s.width; port.h = (uint16_t)s.height; port.rects = s.count - 1u;
        ++port.submits;
    } else if (q->arg[2] == FX_SCENE_HIDE) { port.rects = 0u; ++port.hides; }
    else a->result = (uint32_t)FX_ARGUMENT;
}
static void config_call(const FxServiceRequest *q, FxServiceReply *a)
{
    FxZ63CardConfigRecord r;
    if (port.no_card) { a->result = (uint32_t)FX_INTERRUPTED; return; }
    memcpy(&r, q->data, sizeof r);
    if (q->bytes != sizeof r || r.path != FX_Z63_CARD_CONFIG_PATH_PLUGIN) return;
    if (q->arg[2] == FX_Z63_CARD_CONFIG_READ) {
        ++port.reads;
        a->result = (uint32_t)(port.have_file ? FX_OK : FX_EMPTY);
        if (port.have_file) { memcpy(a->data, &port.file, sizeof port.file); a->bytes = sizeof port.file; }
    } else if (q->arg[2] == FX_Z63_CARD_CONFIG_WRITE) {
        ++port.writes;
        if (port.refuse_write) { a->result = (uint32_t)FX_BUSY; return; }
        port.file = r; port.have_file = 1u;
        a->result = (uint32_t)FX_OK;
    }
}
static void answer(void)
{
    const FxServiceRequest *q = &exchange.request;
    FxServiceReply a;
    if (q->sequence == exchange.reply.sequence) return;
    memset(&a, 0, sizeof a);
    a.sequence = q->sequence;
    a.result = (uint32_t)FX_ARGUMENT;
    if (q->operation == FX_S_PLATFORM && q->arg[0] == FX_BIND_OPEN) {
        const char *name = (const char *)q->data;
        a.result = (uint32_t)FX_OK;
        if (!strcmp(name, FX_Z63_MENU_BINDING)) a.value[0] = FAKE_MENU_BINDING;
        else if (!strcmp(name, FX_Z63_GATE_BINDING)) a.value[0] = GATE;
        else if (!strcmp(name, FX_Z63_CARD_CONFIG_BINDING)) a.value[0] = CONFIG;
        else if (!strcmp(name, "camera.display.scene") && port.scene && port.on) a.value[0] = SCENE;
        else a.result = (uint32_t)FX_CAPABILITY;
    } else if (q->operation == FX_S_PLATFORM && q->arg[0] == FX_BIND_CALL) {
        if (q->arg[1] == FAKE_MENU_BINDING) fake_menu_call(&menu, q, &a);
        else if (q->arg[1] == SCENE) scene_call(q, &a);
        else if (q->arg[1] == CONFIG) config_call(q, &a);
        else if (q->arg[1] == GATE) {
            FxZ63GateRequest g;
            memcpy(&g, q->data, sizeof g);
            a.result = (uint32_t)FX_OK;
            if (q->arg[2] == FX_Z63_GATE_LOOKUP) a.value[0] = FEATURE;
            else if (q->arg[2] == FX_Z63_GATE_GET && g.id_code == FEATURE) a.value[0] = port.on;
            else if (q->arg[2] == FX_Z63_GATE_SET && g.id_code == FEATURE) { port.on = g.value; ++port.sets; }
            else if (q->arg[2] == FX_Z63_GATE_PERSIST) ++port.kept;
            else a.result = (uint32_t)FX_ARGUMENT;
        }
    }
    if (a.result == (uint32_t)FX_ARGUMENT) { ++unexpected; printf("refused op %u call %u\n", q->operation, (unsigned)q->arg[2]); }
    exchange.reply = a;
}
static void run(uint32_t ticks)
{
    while (ticks--) {
        if (fenestra_module_entry(&api.base) != 0) ++unexpected;
        answer();
        api.time_ms += 10u;
    }
}
static void restart(void)               /* a new load of the module; the card keeps its file */
{
    memset(&exchange, 0, sizeof exchange);
    memset(&menu, 0, sizeof menu);
    ++api.generation;
    port.rects = 0u;
}
static const FxZ63Menu2Row *row(const char *id)
{
    static const FxZ63Menu2Row none;
    const FxZ63Menu2Row *r = fake_menu_row(&menu, fake_menu_handle(&menu, id));
    return r ? r : &none;
}

int main(void)
{
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof api;
    api.service_abi = FX_SERVICE_ABI;
    api.owner = 17u;
    api.capabilities = FX_SDK_CAPS;
    api.exchange = &exchange;
    port.scene = port.live = 1u;
    port.caps = FX_SCENE_CAP_GLOBAL | FX_SCENE_CAP_ALPHA | FX_SCENE_CAP_VIEW;
    port.view = (FxSceneView){.width = 1024u, .height = 682u, .w = 1024u, .h = 682u};

    /* off by default: the page is there and nothing is asked of the screen */
    restart();
    run(100u);
    CHECK(menu.live_count == 4u && menu.list_sets == 1u);
    CHECK(row("compose.menu")->place == FX_Z63_MENU_PLACE_CAT_VIDEO && row("compose.menu")->control == FX_Z63_MENU2_CONTROL_SUBPAGE);
    CHECK(row("compose.on")->value == 0u && row("compose.on")->enabled && row("compose.frame")->value == COMPOSE_FRAME_239 && row("compose.cross")->value == 1u);
    CHECK(!port.scenes_asked && !port.writes && port.reads == 1u);

    /* switched on in the menu: kept, and drawn once */
    CHECK(fake_menu_press(&menu, "compose.on", 1u));
    run(200u);
    CHECK(port.on && port.sets == 1u && port.kept == 1u && row("compose.on")->value == 1u);
    CHECK(port.submits == 1u && port.rects == 8u && port.w == 1024u && port.h == 682u);
    CHECK(port.shown[0].kind == FX_SCENE_CLEAR && port.shown[0].scale == FX_SCENE_CLEAR_TRANSPARENT && port.shown[3].y == 125u);

    /* another choice: drawn anew and written; a refused write is repeated until it is on the card */
    port.refuse_write = 1u;
    CHECK(fake_menu_press(&menu, "compose.frame", COMPOSE_FRAME_1_1));
    run(250u);
    CHECK(port.submits == 2u && port.shown[3].x == 168u && port.shown[3].glyph == 2u && port.writes >= 2u && !port.have_file);
    port.refuse_write = 0u;
    run(150u);
    const uint32_t writes = port.writes;
    CHECK(port.have_file);
    CHECK(fake_menu_press(&menu, "compose.cross", 0u));
    run(100u);
    CHECK(port.submits == 3u && port.rects == 4u && port.writes == writes + 1u);
    run(300u);
    CHECK(port.writes == writes + 1u && port.submits == 3u);               /* and then it is quiet */

    /* the picture becomes 16:9: the lines follow; in a menu nothing is sent */
    port.view.y = 54u; port.view.h = 576u;
    run(60u);
    CHECK(port.submits == 4u && port.shown[3].x == 222u && port.shown[3].y == 54u && port.shown[3].scale == 576u);
    port.live = 0u;
    CHECK(fake_menu_press(&menu, "compose.frame", COMPOSE_FRAME_9_16));
    run(100u);
    CHECK(port.submits == 4u);
    port.live = 1u;
    run(60u);
    CHECK(port.submits == 5u && port.shown[3].x == 348u);
    port.view.y = 0u; port.view.h = 682u; port.refuse_submit = 1u;
    run(60u);
    port.refuse_submit = 0u;
    run(60u);
    CHECK(port.submits == 6u);                                              /* a refusal is not the end */

    /* nothing chosen: an empty scene takes the old one away */
    CHECK(fake_menu_press(&menu, "compose.frame", COMPOSE_FRAME_OFF));
    run(100u);
    CHECK(port.submits == 7u && port.rects == 0u);
    CHECK(fake_menu_press(&menu, "compose.frame", COMPOSE_FRAME_185));
    run(100u);
    CHECK(port.rects == 4u);

    /* switched off by somebody else and on again */
    port.on = 0u;
    run(150u);
    CHECK(row("compose.on")->value == 0u && port.rects == 0u);
    port.on = 1u;
    run(200u);
    CHECK(row("compose.on")->value == 1u && port.rects == 4u);
    /* switched off and on faster than the module asks for the switch: the next view request says so */
    port.on = 0u; run(35u); port.on = 1u;
    run(200u);
    CHECK(port.rects == 4u);
    CHECK(fake_menu_press(&menu, "compose.on", 0u));
    run(100u);
    CHECK(!port.on && port.rects == 0u && row("compose.on")->value == 0u);

    /* the next start: switch and choices are still there; a card that is not ready yet is waited for */
    port.on = 1u; port.no_card = 1u;
    restart();
    run(150u);
    CHECK(menu.live_count == 0u && port.rects == 0u);
    port.no_card = 0u;
    run(300u);
    CHECK(row("compose.frame")->value == COMPOSE_FRAME_185 && row("compose.cross")->value == 0u && port.rects == 4u);
    port.file.record[5] ^= 1u;                                              /* a damaged file: the defaults */
    restart();
    run(200u);
    CHECK(row("compose.frame")->value == COMPOSE_FRAME_239 && row("compose.cross")->value == 1u && port.rects == 8u);
    api.event = FX_EVENT_STOP;
    CHECK(fenestra_module_entry(&api.base) == 0);
    api.event = 0u;

    /* a Port that cannot draw, or not over live view: the switch shows off and is locked */
    port.scene = 0u;
    restart();
    run(200u);
    CHECK(menu.live_count == 4u && row("compose.on")->value == 0u && !row("compose.on")->enabled);
    port.scene = 1u; port.caps = FX_SCENE_CAP_GLOBAL;
    const uint32_t submits = port.submits;
    restart();
    run(200u);
    CHECK(!row("compose.on")->enabled && port.submits == submits);

    CHECK(!menu.bad_requests && !unexpected);
    printf("SUMMARY %u/%u passed\n", checks - failures, checks);
    return failures ? 1 : 0;
}
