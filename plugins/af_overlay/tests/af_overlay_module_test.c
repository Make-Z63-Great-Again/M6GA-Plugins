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
static FxZ63AfStatus af = {.configured = 1, .allowed = 1, .selected = 1,
                            .focus_mode = 1, .af_area = 2, .subject = 1, .observation_generation = 7};
static uint32_t status_result, last_seen, looks, submits, hides, rollbacks;
static uint32_t live_flags = FX_SCENE_VIEW_LIVE, look_result, rollback_busy, hide_busy;

static void dispatch(void)
{
    FxServiceRequest *q = &ex.request;
    if (q->sequence <= last_seen) return;
    last_seen = q->sequence;
    int result = q->arg[1] == 1 && q->arg[2] == FX_Z63_AF_OP_STATUS ? (int)status_result : 0;
    ex.reply = (FxServiceReply){.sequence = q->sequence, .result = (FxResult)result};
    if (result) return;
    uint32_t op = (uint32_t)q->arg[2];
    if (q->arg[0] == FX_BIND_OPEN) {
        static const char *const names[4] = {"camera.af.subject_overlay", "z63.menu",
            "camera.af.subjects", "camera.display.scene"};
        ex.reply.value[0] = 0;
        for (unsigned i = 0; i < 4; ++i)
            if (!strcmp((const char *)q->data, names[i])) ex.reply.value[0] = i + 1;
    } else if (q->arg[0] == FX_BIND_CALL && q->arg[1] == 1) {
        if (op == FX_Z63_AF_OP_STATUS) {
            memcpy(ex.reply.data, &af, sizeof(af));
            ex.reply.bytes = sizeof(af);
        } else if (op == FX_Z63_AF_OP_NEXT_EVENT) {
            ex.reply.result = FX_EMPTY;
        } else if (op == FX_Z63_AF_OP_SELECT) {
            ex.reply.value[0] = 1;
        } else if (op == FX_Z63_AF_OP_ROLLBACK) {
            rollbacks++;
            if (rollback_busy) { --rollback_busy; ex.reply.result = FX_BUSY; }
            else af.selected = 0;
        }
    } else if (q->arg[0] == FX_BIND_CALL && q->arg[1] == 3 && op == SUBJECTS_LOOK) {
        if (look_result) { ex.reply.result = look_result; return; }
        SubjectsLook look = {.frame = ++looks, .total = 1, .written = 1,
            .af_id = 1, .width = 320, .height = 240};
        memcpy(ex.reply.data, &look, sizeof(look));
        ex.reply.bytes = sizeof(look);
    } else if (q->arg[0] == FX_BIND_CALL && q->arg[1] == 4 && op == FX_SCENE_QUERY) {
        FxSceneInfo info = {FX_SCENE_ABI, sizeof(info), 32, 8192, 3u, 1u, 4u,
            FX_SCENE_CAP_GLOBAL | FX_SCENE_CAP_ALPHA | FX_SCENE_CAP_VIEW};
        memcpy(ex.reply.data, &info, sizeof(info));
        ex.reply.bytes = sizeof(info);
    } else if (q->arg[0] == FX_BIND_CALL && q->arg[1] == 4 && op == FX_SCENE_VIEW) {
        FxSceneView view = {.abi = FX_SCENE_ABI, .bytes = sizeof(view),
            .flags = live_flags, .width = 1024, .height = 600, .w = 1024, .h = 600};
        memcpy(ex.reply.data, &view, sizeof(view));
        ex.reply.bytes = sizeof(view);
    } else if (q->arg[0] == FX_BIND_CALL && q->arg[1] == 4 && op == FX_SCENE_SUBMIT) {
        submits++;
    } else if (q->arg[0] == FX_BIND_CALL && q->arg[1] == 4 && op == FX_SCENE_HIDE) {
        hides++;
        if (hide_busy) { --hide_busy; ex.reply.result = FX_BUSY; }
    }
}

static void tick(uint64_t *now, unsigned calls)
{
    for (unsigned i = 0; i < calls; ++i) {
        api.time_ms = ++*now;
        assert(fenestra_module_entry(&api.base) == 0);
        dispatch();
    }
}

/* Only the host fixture supplies a measured profile and its matching evidence. */
static void admit(void)
{
    afcg_request q = {.af = AFCG_AF_SINGLE_POINT, .subject_overlay = true,
        .context_id = af.observation_generation, .width = 640, .height = 480,
        .fps_num = 30, .fps_den = 1, .bit_depth = 8};
    afcg_profile profile = {.mode = q, .supported = AFCG_YES,
        .minimum_thermal = AFCG_THERMAL_WARM, .required_bps = {10, 10, 10}};
    afcg_evidence e = {.context_id = q.context_id, .fresh = AFCG_YES,
        .subject_overlay_capability = AFCG_YES, .thermal = AFCG_THERMAL_COOL,
        .profiles = &profile, .profile_count = 1};
    for (unsigned i = 0; i < AFCG_RAIL_COUNT; ++i) e.budget[i] = (afcg_budget){AFCG_YES, 100, 0};
    assert(af_overlay_policy_apply(&policy, 1, &q, &e).request_reason == AFCG_OK);
}

int main(void)
{
    memset(&api, 0, sizeof(api));
    api.base = (FxModuleServices){.abi = FX_ABI, .bytes = sizeof(api)};
    api.service_abi = FX_SERVICE_ABI;
    api.owner = 1; api.generation = 2; api.capabilities = FX_SDK_CAPS;
    api.exchange = &ex;
    memset(subjects_buf, 0, sizeof(subjects_buf));
    subjects_buf[0].birth = 1; subjects_buf[0].id = 1; subjects_buf[0].parts = 1;
    subjects_buf[0].part[0] = (SubjectPart){160, 120, 80, 100, 0};
    uint64_t now = 0;
    tick(&now, 100);
    assert(submits == 0); /* Only single-point AF-area mode may draw. */

    af.af_area = 1;
    af.focus_mode = 0; /* Unknown focus mode must stay fail-closed. */
    now += AF_POLL_MS + AF_VIEW_MS + AF_SUBJECTS_MS;
    tick(&now, 100);
    assert(submits == 0);

    af.focus_mode = 1;
    now += AF_POLL_MS + AF_VIEW_MS + AF_SUBJECTS_MS;
    tick(&now, 100);
    assert(!submits && !looks); /* Selection alone is not evidence. */
    assert(!subjects_binding && !scene_binding);
    ++af.observation_generation;
    admit(); /* Valid evidence for a different observation is not sufficient. */
    tick(&now, 10);
    assert(!subjects_binding && !scene_binding && !submits);
    --af.observation_generation;
    admit();
    tick(&now, 50);
    assert(submits && scene_drawn);

    look_result = FX_STATE;
    now += AF_SUBJECTS_MS;
    tick(&now, 50);
    assert(hides && !scene_drawn);
    look_result = 0;
    now += AF_SUBJECTS_MS;
    tick(&now, 50);
    assert(scene_drawn);

    live_flags = 0;
    rollback_busy = 1;
    now += AF_VIEW_MS;
    tick(&now, 50);
    assert(!scene_drawn && !policy.gate.custom_active && rollbacks);
    now += AF_RETRY_MS;
    tick(&now, 50);
    assert(!af.selected && rollbacks == 2);

    af.selected = 1; live_flags = FX_SCENE_VIEW_LIVE;
    now += AF_POLL_MS;
    tick(&now, 50);
    admit(); tick(&now, 50);
    assert(scene_drawn);

    status_result = FX_STATE;
    now += AF_POLL_MS + AF_VIEW_MS + AF_SUBJECTS_MS;
    unsigned old_hides = hides;
    tick(&now, 100);
    assert(hides > old_hides && !scene_drawn && !af.selected);

    /* Stop with an unresolved request must still attempt service rollback. */
    status_result = 0;
    af.selected = 1;
    now += AF_RETRY_MS + AF_POLL_MS;
    tick(&now, 50);
    admit(); tick(&now, 50);
    assert(scene_drawn);
    old_hides = hides;
    const unsigned old_rollbacks = rollbacks;
    now += AF_POLL_MS;
    tick(&now, 1);
    assert(client.pending);
    api.event = FX_EVENT_STOP;
    rollback_busy = 1; hide_busy = 3;
    tick(&now, 6);
    assert(rollbacks == old_rollbacks + 2 && !af.selected && scene_drawn);
    tick(&now, 10);
    assert(hides == old_hides + 4 && !scene_drawn && !rollback_pending);
    return 0;
}
