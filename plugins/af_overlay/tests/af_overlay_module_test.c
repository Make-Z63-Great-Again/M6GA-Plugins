#include <assert.h>
#include <string.h>
#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "af_overlay_scene.h"
#include "port_subjects.h"
#include "port_scene_view.h"
#include "module.c"

static FxServiceExchange ex;
static FxServiceModule api;
static FxZ63AfStatus af = {.configured = 1, .allowed = 1,
                            .focus_mode = 1, .af_area = 2, .subject = 1, .observation_generation = 7};
static uint32_t status_result, last_seen, looks, submits, hides, rollbacks;
static uint32_t live_flags = FX_SCENE_VIEW_LIVE, look_result, rollback_busy, hide_busy;
static uint32_t select_event, observations, stalled, frozen_frame, frame, bad_context, closed[6];
static uint32_t draw_us = 100u, missed, refused, no_progress, not_shown, no_rect;
static uint32_t m2_gate_reg, m2_gate_val, m2_gate_ev_pending, m2_gate_ev_val, m2_gate_set_calls;
static uint32_t row_value, row_handle, fail_op;
static FxZ63Menu3Event native_event;
static uint32_t native_values[2];
static FxResult failure;
static FxResult observation_result;

static void dispatch(void)
{
    FxServiceRequest *q = &ex.request;
    if (q->sequence <= last_seen) return;
    last_seen = q->sequence;
    int result = q->arg[0] == FX_BIND_CALL && q->arg[1] == 1 &&
                 q->arg[2] == FX_Z63_AF_OP_STATUS ? (int)status_result : 0;
    ex.reply = (FxServiceReply){.sequence = q->sequence, .result = (FxResult)result};
    if (result) return;
    if (fail_op && op == fail_op) {
        ex.reply.result = failure;
        fail_op = OP_NONE;
        return;
    }
    uint32_t subop = (uint32_t)q->arg[2];
    const uint32_t id = (uint32_t)(q->arg[1] % 10);
    if (q->arg[0] != FX_BIND_OPEN && (id == 2 || id == 5))
        assert(q->arg[1] == id + 10 * closed[id]);
    if (q->arg[0] == FX_BIND_OPEN) {
        static const char *const names[5] = {"camera.af.subject_overlay", "z63.menu",
            "camera.af.subjects", "camera.display.scene", "z63.gate"};
        ex.reply.value[0] = 0;
        for (unsigned i = 0; i < 5; ++i)
            if (!strcmp((const char *)q->data, names[i])) {
                assert(q->arg[1] == 1u);
                ex.reply.value[0] = i + 1 + (i == 1 || i == 4 ? 10 * closed[i + 1] : 0);
            }
    } else if (q->arg[0] == FX_BIND_CLOSE) {
        assert(id && id < 6);
        if (id == 2) row_handle = m2_gate_ev_pending = 0;
        ++closed[id];
    } else if (q->arg[0] == FX_BIND_CALL && id == 2) {
        if ((subop >> 8) == 3u) {
            static uint32_t m3_next = 0x90u;
            uint32_t op3 = subop & 0xffu;
            if (op3 == FX_Z63_MENU3_INSERT_ROW) {
                FxZ63Menu3Insert ins;
                assert(q->bytes == sizeof ins);
                memcpy(&ins, q->data, sizeof ins);
                assert(ins.group == 2 && (ins.page_id == 0x92 || ins.page_id == 0x266));
                assert(ins.control == 1 && ins.cond[0].kind == FX_Z63_M3_COND_FEATURE_GATE_ON);
                assert(ins.cond[0].target == 22 && ins.value == selected_mirror);
                native_values[ins.page_id == 0x266] = ins.value;
                ex.reply.value[0] = m3_next++;
            } else if (op3 == FX_Z63_MENU3_POLL_EVENT) {
                if (!native_event.handle) ex.reply.result = FX_EMPTY;
                else {
                    memcpy(ex.reply.data, &native_event, sizeof native_event);
                    ex.reply.bytes = sizeof native_event;
                    native_event.handle = 0;
                }
            } else if (op3 == FX_Z63_MENU3_SET_VALUE) {
                FxZ63Menu3SetValue sv;
                assert(q->bytes == sizeof sv);
                memcpy(&sv, q->data, sizeof sv);
                assert(sv.handle == m3_handles[0] || sv.handle == m3_handles[1]);
                native_values[sv.handle == m3_handles[1]] = (uint32_t)sv.value;
            } else assert(0);
            return;
        }
        uint32_t m2op = subop & 0xffu;
        assert((subop >> 8) == FX_Z63_MENU2_VERSION);
        if (m2op == FX_Z63_MENU2_REGISTER) {
            FxZ63Menu2Row row;
            assert(q->bytes == sizeof(row));
            memcpy(&row, q->data, sizeof(row));
            assert(!strcmp(row.id, "af_subject_overlay"));
            assert(row.place == FX_Z63_MENU_PLACE_CAT_FOCUS);
            assert(row.control == FX_Z63_MENU2_CONTROL_TOGGLE);
            assert(row.visible && row.enabled && row.value == m2_gate_val);
            row_value = row.value;
            row_handle = 10u + ++m2_gate_reg;
            ex.reply.value[0] = row_handle;
        } else if (m2op == FX_Z63_MENU2_EVENT) {
            FxZ63MenuHandle req;
            assert(q->bytes == sizeof req);
            memcpy(&req, q->data, sizeof req);
            assert(row_handle && req.handle == row_handle && !req.reserved);
            if (m2_gate_ev_pending) {
                FxZ63Menu2Event ev = {row_handle, 1u, m2_gate_ev_val, 0u};
                row_value = ev.value;
                memcpy(ex.reply.data, &ev, sizeof(ev));
                ex.reply.bytes = sizeof(ev);
                m2_gate_ev_pending = 0u;
            } else {
                ex.reply.result = FX_EMPTY;
            }
        } else if (m2op == FX_Z63_MENU2_UPDATE) {
            FxZ63Menu2Update upd;
            assert(q->bytes == sizeof(upd));
            memcpy(&upd, q->data, sizeof(upd));
            assert(row_handle && upd.handle == row_handle && upd.visible && upd.enabled);
            assert(upd.value == m2_gate_val);
            row_value = upd.value;
        } else {
            assert(0 && "unexpected menu2 subop");
        }
    } else if (q->arg[0] == FX_BIND_CALL && id == 5) {
        FxZ63GateRequest req;
        assert(q->bytes == sizeof(req));
        memcpy(&req, q->data, sizeof(req));
        assert(req.id_code == 22u);
        if (subop == FX_Z63_GATE_GET) {
            ex.reply.value[0] = m2_gate_val;
        } else if (subop == FX_Z63_GATE_SET) {
            assert(req.value <= 1u);
            m2_gate_val = req.value;
            ++m2_gate_set_calls;
        } else {
            assert(0 && "unexpected gate subop");
        }
    } else if (q->arg[0] == FX_BIND_CALL && q->arg[1] == 1) {
        if (subop == FX_Z63_AF_OP_CONFIGURE) {
            FxZ63AfConfig cfg;
            assert(q->bytes == sizeof cfg);
            memcpy(&cfg, q->data, sizeof cfg);
            assert(cfg.stock_page_id == (legacy_menu ? 0x92u : 0u));
            assert(cfg.option_page_id == (legacy_menu ? 0x7031u : 0u));
        } else if (subop == FX_Z63_AF_OP_STATUS) {
            memcpy(ex.reply.data, &af, sizeof(af));
            ex.reply.bytes = sizeof(af);
        } else if (subop == FX_Z63_AF_OP_NEXT_EVENT) {
            if (!select_event) ex.reply.result = FX_EMPTY;
            else {
                FxZ63FeatureEvent e = {FX_Z63_AF_EVENT_SELECT, 1};
                select_event = 0;
                memcpy(ex.reply.data, &e, sizeof e);
                ex.reply.bytes = sizeof e;
            }
        } else if (subop == FX_Z63_AF_OP_OBSERVE) {
            ++observations;
            assert(!q->bytes && af.selected && af.allowed);
            if (observation_result) { ex.reply.result = observation_result; return; }
            FxZ63AfObservation observation = {.observation_generation = af.observation_generation + bad_context};
            for (unsigned i = 0; i < 4; ++i)
                observation.cursor[i] = (uint8_t)((api.time_ms / 1000u + i) % 4u);
            if (stalled) observation.cursor[3] = policy.cursor[3];
            memcpy(ex.reply.data, &observation, sizeof(observation));
            ex.reply.bytes = sizeof(observation);
        } else if (subop == FX_Z63_AF_OP_SELECT) {
            FxZ63AfRequest req;
            assert(q->bytes == sizeof req);
            memcpy(&req, q->data, sizeof req);
            af.selected = req.on;
            ex.reply.value[0] = 1;
        } else if (subop == FX_Z63_AF_OP_ROLLBACK) {
            rollbacks++;
            if (rollback_busy) { --rollback_busy; ex.reply.result = FX_BUSY; }
            else af.selected = 0;
        }
    } else if (q->arg[0] == FX_BIND_CALL && q->arg[1] == 3 && subop == SUBJECTS_LOOK) {
        if (look_result) { ex.reply.result = look_result; return; }
        ++looks;
        if (!frozen_frame) ++frame;
        SubjectsLook look = {.frame = frame, .total = 1, .written = 1, .af_ready = 1,
            .af_id = 1, .width = 320, .height = 240};
        memcpy(ex.reply.data, &look, sizeof(look));
        ex.reply.bytes = sizeof(look);
    } else if (q->arg[0] == FX_BIND_CALL && q->arg[1] == 4 && subop == FX_SCENE_QUERY) {
        FxSceneInfo info = {FX_SCENE_ABI, sizeof(info), 32, 8192,
            (1u << FX_SCENE_CLEAR) | (no_rect ? 0u : 1u << FX_SCENE_RECT), 1u, 4u,
            FX_SCENE_CAP_GLOBAL | FX_SCENE_CAP_ALPHA | FX_SCENE_CAP_VIEW};
        memcpy(ex.reply.data, &info, sizeof(info));
        ex.reply.bytes = sizeof(info);
    } else if (q->arg[0] == FX_BIND_CALL && q->arg[1] == 4 && subop == FX_SCENE_VIEW) {
        FxSceneView view = {.abi = FX_SCENE_ABI, .bytes = sizeof(view),
            .flags = live_flags, .width = 1024, .height = 682, .w = 1024, .h = 682,
            .draws = no_progress ? view_draws : submits, .refused = refused, .missed = missed,
            .last_us = submits ? draw_us : 0, .max_us = submits ? draw_us : 0};
        memcpy(ex.reply.data, &view, sizeof(view));
        ex.reply.bytes = sizeof(view);
    } else if (q->arg[0] == FX_BIND_CALL && q->arg[1] == 4 && subop == FX_SCENE_SUBMIT) {
        FxSceneSubmission s;
        assert(q->bytes == sizeof s);
        memcpy(&s, q->data, sizeof s);
        assert(s.page == FX_SCENE_GLOBAL_PAGE && s.count == 9 && s.width == 1024 && s.height == 682);
        const FxSceneCommand *cmds = (const FxSceneCommand *)(uintptr_t)s.commands;
        assert(cmds[0].kind == FX_SCENE_CLEAR && cmds[0].scale == FX_SCENE_CLEAR_TRANSPARENT);
        uint32_t area = 0;
        for (unsigned i = 1; i < s.count; ++i) {
            const FxSceneCommand *b = &cmds[i];
            assert(b->kind == FX_SCENE_RECT && b->rgb == AF_OVERLAY_COLOR_ACTIVE);
            area += (((b->x + b->glyph + 1u) & ~1u) - (b->x & ~1u)) * b->scale;
        }
        assert(area && area <= AF_OBSERVE_PIXELS);
        ex.reply.value[0] = ++submits;
    } else if (q->arg[0] == FX_BIND_CALL && q->arg[1] == 4 && subop == FX_SCENE_STATUS) {
        ex.reply.value[0] = submits;
        ex.reply.value[1] = !not_shown;
        ex.reply.value[2] = 1;
    } else if (q->arg[0] == FX_BIND_CALL && q->arg[1] == 4 && subop == FX_SCENE_HIDE) {
        hides++;
        if (hide_busy) { --hide_busy; ex.reply.result = FX_BUSY; }
    } else assert(q->arg[1] == 2); /* Menu registration is outside this fixture. */
}

static void tick(uint64_t *now, unsigned calls)
{
    for (unsigned i = 0; i < calls; ++i) {
        api.time_ms = ++*now;
        assert(fenestra_module_entry(&api.base) == 0);
        dispatch();
    }
}

static void wait_for_box(uint64_t *now)
{
    unsigned old = submits;
    if (!af.selected) select_event = 1;
    for (unsigned i = 0; i < 4000 && submits == old; ++i) tick(now, 1);
    assert(submits > old);
    tick(now, 3);
    assert(scene_drawn && !policy.gate.custom_active);
}

static void expect_off(uint64_t *now)
{
    tick(now, 400);
    assert(!af.selected && !scene_drawn && !subjects_binding && !scene_binding);
    assert(!policy.stock_context && !policy.gate.custom_active);
}

static void wait_pending(uint64_t *now, uint32_t wanted)
{
    /* The current reply may already have been dispatched before fail_once(). */
    for (unsigned i = 0; i < 400 && (op != wanted || fail_op == wanted); ++i) tick(now, 1);
    assert(client.pending && op == wanted);
}

static void expire_reply(uint64_t *now, uint32_t wanted)
{
    wait_pending(now, wanted);
    const unsigned before = submits;
    const uint64_t start = wanted == OP_OBSERVE ? status_at : observed_at;
    assert(*now < start + AF_POLL_MS);
    *now = start + AF_POLL_MS - 1;
    tick(now, 1);
    assert(submits == before && !af.selected && !observation_valid);
    expect_off(now);
    wait_for_box(now);
}

static void fail_once(uint32_t operation, FxResult result)
{
    assert(!fail_op);
    fail_op = operation;
    failure = result;
}

static void test_menu_recovery(uint64_t *now)
{
    const uint32_t af_closes = closed[1];
    assert(menu_handle && row_value && m2_gate_val);
    m2_gate_ev_val = 0;
    m2_gate_ev_pending = 1;
    fail_once(OP_GATE_SET, FX_CAPABILITY);
    wait_pending(now, OP_GATE_SET);
    assert(!row_value && m2_gate_val);
    tick(now, 4);
    assert(row_value && m2_gate_val && !fail_op);

    /* A change made outside menu2 must also survive a busy UPDATE. */
    af.selected = af.allowed = m2_gate_val = 0;
    fail_once(OP_MENU_UPDATE, FX_BUSY);
    tick(now, 1000);
    assert(!row_value && !fail_op);
    const uint32_t faults[] = {OP_MENU_EVENT, OP_MENU_UPDATE, OP_GATE_SET, OP_GATE_GET,
                               OP_MENU_UPDATE, OP_GATE_SET};
    for (unsigned i = 0; i < sizeof faults / sizeof faults[0]; ++i) {
        const uint32_t old = row_handle, menus = closed[2], gates = closed[5];
        const uint32_t writes = m2_gate_set_calls;
        if (faults[i] == OP_MENU_UPDATE || faults[i] == OP_GATE_SET) {
            m2_gate_ev_val = !m2_gate_val;
            m2_gate_ev_pending = 1;
        }
        fail_once(faults[i], i % 2 ? FX_INTERRUPTED : FX_STALE);
        tick(now, 1600);
        assert(!fail_op && closed[2] == menus + 1 && closed[5] == gates + 1);
        assert(m2_gate_set_calls == writes + (faults[i] == OP_MENU_UPDATE));
        assert(menu_handle == row_handle && row_handle > old && row_value == m2_gate_val);
        assert(closed[1] == af_closes && !rebind);
    }
    /* A partial OPEN or duplicate row must not park registration forever. */
    fail_once(OP_MENU_EVENT, FX_INTERRUPTED);
    wait_pending(now, OP_MENU_EVENT);
    fail_once(OP_CLOSE_MENU, FX_BUSY);
    tick(now, 1200);
    fail_once(OP_OPEN_GATE, FX_INTERRUPTED);
    tick(now, 1100);
    fail_once(OP_MENU_REGISTER, FX_STATE);
    tick(now, 2200);
    assert(!fail_op && menu_handle && row_value == m2_gate_val);
    for (unsigned i = 0; i < 2; ++i) {
        m2_gate_ev_val = i;
        m2_gate_ev_pending = 1;
        tick(now, 350);
        assert(row_value == i && m2_gate_val == i);
    }
}

int main(void)
{
    api.base = (FxModuleServices){.abi = FX_ABI, .bytes = sizeof(api)};
    api.service_abi = FX_SERVICE_ABI;
    api.owner = 1; api.generation = 2; api.capabilities = FX_SDK_CAPS;
    api.exchange = &ex;
    subjects_buf[0].birth = 1; subjects_buf[0].id = 1; subjects_buf[0].parts = 1;
    subjects_buf[0].part[0] = (SubjectPart){160, 120, 80, 100, 1};
    uint64_t now = 0;
    tick(&now, 300);
    assert(!af.selected && !observations);
    select_event = 1;
    tick(&now, 600);
    assert(af.selected && !observations); /* Not single-point. */
    af.af_area = 1; af.focus_mode = 0;
    tick(&now, 400);
    assert(!observations && !submits);

    af.focus_mode = 1;
    observation_result = FX_ARGUMENT; /* Earlier v1 Port, no observation operation. */
    tick(&now, 1200);
    assert(observations && !looks && !scene_binding && !subjects_binding);
    observation_result = FX_OK;
    stalled = 1;
    tick(&now, 2400);
    assert(!looks && !submits && !scene_binding && !subjects_binding);
    stalled = 0; bad_context = 1;
    expect_off(&now);
    bad_context = 0;
    live_flags = 0; select_event = 1;
    tick(&now, 2000);
    assert(af.selected && !scene_binding && !subjects_binding && !looks);
    live_flags = FX_SCENE_VIEW_LIVE;
    wait_for_box(&now);
    assert(looks >= 2); /* Require a moving frame before drawing. */
    /* The observation starts at request time, even if EL0 wakes up late. */
    expire_reply(&now, OP_OBSERVE);
    expire_reply(&now, OP_SUBJECTS_LOOK);
    expire_reply(&now, OP_SCENE_STATUS);
    wait_pending(&now, OP_SUBJECTS_LOOK);
    now = observed_at + AF_POLL_MS - 2;
    tick(&now, 1);
    assert(op == OP_SCENE_SUBMIT && af.selected); /* 249 ms is still admissible. */
    tick(&now, 2);
    expect_off(&now); /* Confirmation itself was stale. */
    wait_for_box(&now);
    unsigned old = submits;
    frozen_frame = 1;
    tick(&now, 300);
    assert(hides && !scene_drawn && submits == old);
    frozen_frame = 0;
    wait_for_box(&now);
    look_result = FX_STATE;
    tick(&now, 300);
    assert(!scene_drawn);
    look_result = 0;
    wait_for_box(&now);

    /* Refusal of both cleanup operations must still free the binding. */
    hide_busy = rollback_busy = 1;
    frozen_frame = 1;
    uint32_t closed_af = closed[1];
    tick(&now, 400);
    assert(closed[1] > closed_af && !rollback_pending && !scene_binding && !subjects_binding);
    frozen_frame = 0; af.selected = 0;
    wait_for_box(&now);

    no_progress = 1;
    expect_off(&now);
    no_progress = 0;
    wait_for_box(&now);
    draw_us = AF_DRAW_US + 1;
    expect_off(&now);
    draw_us = 100;
    wait_for_box(&now);
    missed = 1;
    expect_off(&now);
    missed = 0;
    wait_for_box(&now);
    refused = 1;
    expect_off(&now);
    refused = 0;
    wait_for_box(&now);
    not_shown = 1; /* Other users draw but this layer isn't shown. */
    expect_off(&now);
    not_shown = 0;
    wait_for_box(&now);
    stalled = 1;
    tick(&now, 2200);
    expect_off(&now);
    stalled = 0;
    wait_for_box(&now);
    ++af.observation_generation;
    expect_off(&now);
    af.focus_mode = 2;
    wait_for_box(&now);
    live_flags = 0; rollback_busy = 1;
    unsigned old_rollbacks = rollbacks;
    tick(&now, 400);
    assert(!scene_drawn && rollback_pending && rollbacks == old_rollbacks + 1);
    tick(&now, AF_RETRY_MS);
    assert(!af.selected && rollbacks == old_rollbacks + 2);
    live_flags = FX_SCENE_VIEW_LIVE;
    wait_for_box(&now);
    status_result = FX_STATE;
    expect_off(&now);
    status_result = 0;
    wait_for_box(&now);
    unsigned closed_reader = closed[3];
    status_result = FX_INTERRUPTED;
    tick(&now, 400);
    assert(!scene_drawn && !service_binding && closed[1] && closed[3] > closed_reader && closed[4]);
    af.selected = 0; status_result = 0;
    wait_for_box(&now);

    /* Stop while waiting for the submit reply. Core allows 16 calls. */
    wait_pending(&now, OP_SCENE_SUBMIT);
    unsigned old_hides = hides;
    old_rollbacks = rollbacks;
    api.event = FX_EVENT_STOP; rollback_busy = 1; hide_busy = 3;
    tick(&now, 16);
    assert(rollbacks == old_rollbacks + 2 && !af.selected && !rollback_pending);
    assert(hides == old_hides + 4 && !scene_drawn && !scene_binding && !subjects_binding);

    /* New generation must not reuse evidence, optional handles or capability bits. */
    api.generation++; api.event = FX_EVENT_TICK; last_seen = 0;
    no_rect = 1; select_event = 1; old = submits;
    tick(&now, 2600);
    assert(scene_refused && !scene_binding && !subjects_binding && submits == old);
    /* Verify v2 Extensions switch registers in CAT_FOCUS and writes fixed gate code 22. */
    assert(m2_gate_reg == 2u);
    m2_gate_ev_pending = 1u; m2_gate_ev_val = 1u;
    for (unsigned i = 0; i < 3000 && !m2_gate_set_calls; ++i) tick(&now, 1);
    assert(m2_gate_set_calls == 1u && m2_gate_val == 1u);
    tick(&now, 4);
    test_menu_recovery(&now);
    const uint32_t writes = m2_gate_set_calls;
    af.allowed = 1;
    native_event = (FxZ63Menu3Event){m3_handles[0], FX_Z63_M3_EV_TOGGLE, 2, 0x92, 0, 1, 0, 0};
    native_values[0] = 1;
    fail_once(OP_SELECT, FX_CAPABILITY);
    tick(&now, 1400);
    assert(!fail_op && !af.selected && !native_values[0] && !native_values[1]);
    assert(row_value && m2_gate_val && m2_gate_set_calls == writes);
    /* A fresh menu lease must not accept the wrong page for this handle. */
    native_event = (FxZ63Menu3Event){m3_handles[0], FX_Z63_M3_EV_TOGGLE, 2, 0x266, 0, 1, 0, 0};
    tick(&now, 750);
    assert(!native_event.handle && !af.selected && m2_gate_set_calls == writes);
    api.generation++; last_seen = 0;
    fail_once(OP_M3_REG, FX_BUDGET);
    tick(&now, 1300);
    assert(!fail_op && legacy_menu && !m3_handles[0] && setup_step == 4u);
    return 0;
}
