/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
 * One asynchronous request per entry. No native callbacks or addresses. */
#include "fenestra_sdk.h"
#include "port_camera_events.h"
#include "vr_menu.h"
#include "vr_policy.h"

enum {
    REQUIRED = FX_SDK_BINDING | FX_SDK_QUERY,
    PHOTO_VR = 0x0700056eu, PIXEL_SHIFT = 0x06000600u, VR_NORMAL = 1u, VR_SPORT = 2u,
    BLOCK_BYTES = 2816u, VIEW_MS = 100u, SETTLE_MS = 300u,
    SAMPLE_MAX_MS = 160u, VIEW_GRACE_MS = 1200u, CHANGE_MS = 1500u, APPLY_LIMIT_MS = 12000u,
    PORTABLE_LIMIT = 25u
};
typedef enum {
    IDLE, PLATFORM, OPEN_MENU, ADD_ROW, UPDATE_ROW, OPEN_EVENTS, OPEN_KEYS, SIGNAL, RESYNC, SNAPSHOT,
    SETTING, SHIFT, OPEN_SERVICE, STATUS, CONFIGURE, BASELINE, EVENTS, CLOSE_SERVICE
} Operation;
typedef enum {
    DETACHED, PROBE, PREPARE, APPLYING, READING, READY, REVOKE, WAIT_REVOKE, RESTORING, CLOSE, ISOLATED
} Stage;
typedef struct {
    FxSdkClient client;
    uint32_t generation, owner;
    Operation pending;
    uint64_t sent_at, retry_at, now;
    uint32_t stopping, identified, open_failures;
    uint8_t retries[CLOSE_SERVICE + 1];
    uint64_t menu, camera, keys, service;
    uint32_t row;
    VrMessage message, showing, posted, last, fault;
    uint64_t view_at, photo_since, last_photo, sample_at;
    uint32_t need_setting, photo, allowed, streaming, shift_hint;
    uint64_t shift_deadline, guard_until, camera_cursor, poll_at, key_at;
    uint32_t resync, signal_count, shutter_down, switch_off;
    Stage stage;
    uint64_t status_at, events_at, started, change_at, acquire_at;
    uint32_t goal, applying, actual, rate, read_at, restore_attempts, pages;
    uint32_t seen_one, seen_zero, checking, keeper_good, keeper_bad;
    VrPolicy policy;
} Runtime;

static Runtime s;
static FxServiceReply answer;

static void clear_gate(void)
{
    s.allowed = s.photo = s.need_setting = 0;
    s.photo_since = 0;
}

static void release(VrMessage message)
{
    clear_gate();
    s.message = message;
    if (s.service && s.stage < REVOKE) {
        s.stage = REVOKE;
        s.restore_attempts = 0;
        s.started = s.now;
    }
}

static void fail(VrMessage message)
{
    s.fault = message;
    s.last = MSG_WAIT;
    release(message);
}

/* If a final result cannot be established, never claim an OFF state and
 * never reopen in this instance. The Port still restores on detach. */
static void uncertain(void)
{
    fail(MSG_UNCERTAIN);
    s.stage = CLOSE;
}

static int same(const char *a, const char *b)
{
    for (unsigned i = 0; i < 32; ++i) {
        if (a[i] != b[i]) return 0;
        if (!a[i]) return 1;
    }
    return 0;
}

/* The two supported Port builds give FXBPKG02 portable workers at most 25
 * bindings. Reject the legacy full platform, which has no catalog toggle. */
static int supported(void)
{
    FxPlatformInfo info;
    if (answer.bytes != sizeof info) return 0;
    __builtin_memcpy(&info, answer.data, sizeof info);
    return info.abi == FX_PLATFORM_ABI && info.bytes == sizeof info &&
           info.owner == s.owner && info.generation == s.generation &&
           (info.capabilities & REQUIRED) == REQUIRED &&
           info.binding_count >= 3u && info.binding_count <= PORTABLE_LIMIT &&
           same(info.model, "Nikon Z6III") && same(info.firmware, "C 2.01");
}

static void defer_changes(uint32_t ms)
{
    if (s.guard_until < s.now + ms) s.guard_until = s.now + ms;
}

/* SNAPSHOT advances its reader's cursor. Use an independent reader for
 * switch and shutter edges, including events arriving during the worker's
 * idle interval after EMPTY. A key level does not prove exposure timing. */
static void camera_signal(void)
{
    FxZ63CameraEvent e;
    if (answer.bytes != sizeof e) { fail(MSG_ERROR); return; }
    __builtin_memcpy(&e, answer.data, sizeof e);
    if (e.sequence != s.camera_cursor + 1u) defer_changes(1500u);
    s.camera_cursor = e.sequence;
    if (e.kind == FX_Z63_EV_SHUTTER_KEY) {
        s.shutter_down = e.key != 0;
        defer_changes(500u);
    } else if (e.kind == FX_Z63_EV_PHOTO_REQ || e.kind == FX_Z63_EV_PRECAP) {
        defer_changes(750u);
    } else if (e.kind == FX_Z63_EV_SWITCH && e.key == s.owner) {
        /* The Port queues an OFF edge before the asynchronous worker STOP. */
        s.switch_off = !e.value;
        if (s.switch_off) release(MSG_PAUSE);
        else clear_gate();
    }
    /* Do not let a stream of lens notifications starve SG status or STOP. */
    if (++s.signal_count % 8u == 0u) s.key_at = s.now + 20u;
}

static void resync(void)
{
    FxZ63CameraSnapshot view;
    if (answer.bytes != sizeof view) { fail(MSG_ERROR); return; }
    __builtin_memcpy(&view, answer.data, sizeof view);
    s.camera_cursor = view.sequence;
    s.signal_count = s.resync = 0;
    s.key_at = s.view_at = s.now;
    defer_changes(1500u);
}

static void snapshot(void)
{
    FxZ63CameraSnapshot view;
    if (answer.bytes != sizeof view) { fail(MSG_ERROR); return; }
    __builtin_memcpy(&view, answer.data, sizeof view);
    s.view_at = s.now + VIEW_MS;
    s.sample_at = s.sent_at;
    if (s.switch_off || view.phase != FX_Z63_TAKE_IDLE || view.media_flags ||
        view.view == FX_Z63_VIEW_VIDEO || view.view > FX_Z63_VIEW_VIDEO) {
        s.last = MSG_WAIT;
        release(view.view == FX_Z63_VIEW_VIDEO ? MSG_VIDEO : MSG_PAUSE);
        return;
    }
    s.photo = view.view == FX_Z63_VIEW_PHOTO;
    if (!s.photo) {
        /* Menus, playback and shutter blackout all look like UNKNOWN. Stop
         * requesting profiles immediately. Don't cycle the chip mid-shot. */
        clear_gate();
        if (!s.service) { s.message = s.last; return; }
        if (s.now - s.last_photo >= VIEW_GRACE_MS && vr_quiet(&s.policy, s.now)) {
            release(s.last);
            return;
        }
        s.message = s.last;
    }
    s.need_setting = SETTING;
}

static void setting(Operation op)
{
    uint32_t mode;
    if (answer.bytes != sizeof mode) { fail(MSG_ERROR); return; }
    __builtin_memcpy(&mode, answer.data, sizeof mode);
    s.need_setting = 0;
    if (op == SETTING) {
        if (mode != VR_NORMAL) {
            s.last = mode == VR_SPORT ? MSG_SPORT : MSG_OFF;
            release(s.last);
        } else s.need_setting = SHIFT;
        return;
    }
    /* Pixel shift has both single (1) and series (2) settings. The camera
     * getter also returns 0 for an unknown key. SG flags are a second check. */
    if (mode) {
        s.shift_hint = 0;
        s.last = MSG_SHIFT;
        release(MSG_SHIFT);
        return;
    }
    s.view_at = s.now + VIEW_MS;
    if (s.shift_hint) {
        /* Give the settings task a chance to catch up with the event.
         * A persistent contradiction requires a fresh user activation. */
        clear_gate();
        if (s.now >= s.shift_deadline) fail(MSG_ERROR);
        return;
    }
    if (!s.photo) return;
    if (s.now - s.sample_at > SAMPLE_MAX_MS) {
        s.last = MSG_WAIT;
        release(MSG_PAUSE);
        return;
    }
    s.last_photo = s.now;
    if (!s.photo_since) s.photo_since = s.now;
    s.allowed = s.now - s.photo_since >= SETTLE_MS;
    if (!s.service && !s.open_failures) s.message = MSG_PREPARE;
}

static void confirm(void)
{
    VrMessage current = s.actual == VR_STILL ? MSG_STILL :
                        s.actual == VR_HOLD ? MSG_HOLD : MSG_FREE;
    s.last = s.actual == VR_STILL ? MSG_LAST_STILL :
             s.actual == VR_HOLD ? MSG_LAST_HOLD : MSG_LAST_FREE;
    s.message = s.photo ? current : s.last;
}

static void status(void)
{
    SgStatus t;
    if (answer.bytes != sizeof t) { uncertain(); return; }
    __builtin_memcpy(&t, answer.data, sizeof t);
    if (t.state > SG_STUCK || t.reserved[0] || t.reserved[1] || t.reserved[2]) {
        uncertain();
        return;
    }
    s.status_at = s.now + (s.stage == READY ? 250u : 40u);
    s.streaming = t.active & SG_ENABLE;
    if (t.state == SG_STUCK) {
        if (s.restore_attempts >= 2u) { uncertain(); return; }
        fail(MSG_ERROR);
        s.stage = REVOKE;
        return;
    }
    if (t.state == SG_CHANGING) {
        if (s.stage == READY) { fail(MSG_ERROR); return; }
        /* The Port deliberately blocks for the entire exposure. Charge
         * the operation watchdog only after the shutter guard ends. */
        uint64_t since = s.policy.quiet_after > s.started ? s.policy.quiet_after : s.started;
        if (s.now > since && s.now - since > APPLY_LIMIT_MS) {
            if (s.stage >= WAIT_REVOKE) uncertain();
            else {
                fail(MSG_ERROR);
                /* A BUSY reply must not buy a wedged change another timeout. */
                s.started = since;
            }
        }
        return;
    }
    if (s.stage == WAIT_REVOKE) {
        s.stage = REVOKE;
        return;
    }
    if (s.stage == RESTORING) {
        if (t.state != SG_OFF || t.active || t.settings || t.reason != SG_FINE) uncertain();
        else s.stage = CLOSE;
        return;
    }
    if (t.parameter_bytes != BLOCK_BYTES || t.tick_hz < 1000u ||
        (s.rate && s.rate != t.tick_hz)) { fail(MSG_UNSUPPORTED); return; }
    s.rate = t.tick_hz;
    if (s.stage == PROBE) {
        if (t.state != SG_OFF || t.active || t.settings || t.reason != SG_FINE) {
            fail(MSG_ERROR);
            return;
        }
        s.stage = PREPARE;
        return;
    }
    if (t.state != SG_ON || t.active != s.goal || t.settings != s.goal ||
        t.reason != SG_FINE || t.sport_as_normal || t.shift_as_normal) {
        fail((t.reason == SG_WHY_UNKNOWN || t.reason == SG_WHY_LEFTOVER) ?
              MSG_UNSUPPORTED : MSG_ERROR);
        return;
    }
    uint32_t good = t.keeper_held + t.keeper_restored;
    uint32_t bad = t.keeper_lost + t.keeper_failed;
    if (s.stage == APPLYING) {
        s.actual = s.goal;
        s.stage = s.read_at < BLOCK_BYTES ? READING : READY;
        s.events_at = s.now;
        s.checking = 0;
        if (s.actual != VR_STOCK || s.read_at == BLOCK_BYTES) s.change_at = s.now + CHANGE_MS;
    } else if (bad != s.keeper_bad) s.checking = 1;
    else if (good != s.keeper_good) s.checking = 0;
    s.keeper_good = good;
    s.keeper_bad = bad;
    if (s.checking) s.message = s.last = MSG_CHECK;
    else if (s.stage == READY) confirm();
}

static void baseline(void)
{
    if (answer.bytes != SG_READ_MAX || answer.value[0] != BLOCK_BYTES) {
        fail(MSG_UNSUPPORTED);
        return;
    }
    for (unsigned i = 0; i < answer.bytes; ++i) {
        s.seen_one |= answer.data[i];
        s.seen_zero |= answer.data[i] ^ 255u;
    }
    s.read_at += answer.bytes;
    if (s.read_at == BLOCK_BYTES) {
        if (!s.seen_one || !s.seen_zero) { fail(MSG_UNSUPPORTED); return; }
        s.stage = READY;
        s.events_at = s.now;
        s.status_at = s.now + 250u;
    }
}

static void events(void)
{
    SgEvents page;
    if (answer.bytes != sizeof page) { fail(MSG_ERROR); return; }
    __builtin_memcpy(&page, answer.data, sizeof page);
    if (!vr_consume(&s.policy, &page, s.rate, s.now)) { fail(MSG_ERROR); return; }
    for (uint32_t i = 0; s.stage < REVOKE && i < page.count; ++i) {
        const uint16_t f = page.event[i].flags;
        /* A flag contradicting the settings snapshot means at least one
         * source is no longer reliable. Require a fresh user activation. */
        if (f & (SG_F_STEADY | SG_F_KEPT)) { fail(MSG_ERROR); return; }
        if (f & SG_F_PIXEL_SHIFT) {
            s.last = MSG_SHIFT;
            release(MSG_SHIFT);
            s.shift_hint = 1;
            s.shift_deadline = s.now + 1000u;
            s.need_setting = SHIFT;
            return;
        }
    }
    if (page.count == SG_EVENTS_MAX) {
        /* Yield after three pages. Never act on an undrained queue. */
        s.pages = s.pages % 3u + 1u;
        s.events_at = s.now + (s.pages == 3u ? 20u : 0u);
    } else {
        s.pages = 0;
        s.events_at = s.now + 80u;
        if (s.stage == READY && vr_unpaired_blank(&s.policy, s.now)) release(MSG_PAUSE);
    }
}

/* FX_BUSY from an open denotes another user, not permission to displace it. */
static void error(Operation op, uint32_t result)
{
    if (op == OPEN_SERVICE && result == FX_BUSY) {
        s.message = MSG_OCCUPIED;
        s.acquire_at = s.now + 2000u;
        if (++s.open_failures >= 3u) fail(MSG_OCCUPIED);
        return;
    }
    if (op == SIGNAL && (result == FX_EMPTY || result == FX_STALE)) {
        s.retries[op] = 0;
        if (result == FX_STALE) {
            s.resync = 1;
            s.key_at = s.now;
        } else {
            s.signal_count = 0;
            s.poll_at = s.sent_at;
            s.key_at = s.now + 80u;
        }
        return;
    }
    if (result == FX_INTERRUPTED && s.stage < REVOKE &&
        (op == SIGNAL || op == RESYNC || op == SNAPSHOT || op == SETTING || op == SHIFT)) {
        /* APP_READY can disappear while the event binding still exists.
         * Release the guide and sample the whole gate afresh after wake.
         * If the master is also off, restore/close errors remain faults. */
        s.last = MSG_PAUSE;
        release(MSG_PAUSE);
        s.key_at = s.view_at = s.now + 250u;
        return;
    }
    if ((op == OPEN_EVENTS || op == OPEN_KEYS) && result == FX_INTERRUPTED && ++s.retries[op] <= 40u) {
        /* A granted plugin can start before the camera task is ready. */
        s.retry_at = s.now + 250u;
        return;
    }
    if (op == EVENTS && result == FX_STATE && s.stage >= WAIT_REVOKE) {
        /* CONFIGURE 0 finished between STATUS and NEXT. */
        s.streaming = 0;
        s.status_at = s.now;
        return;
    }
    if (result == FX_BUSY && ++s.retries[op] <= 4u) {
        if (op == CONFIGURE && s.stage == REVOKE) {
            /* The service has no cancel operation. A previous asynchronous
             * change may be waiting on the shutter, not a broken binding. */
            s.stage = WAIT_REVOKE;
            s.status_at = s.now + 40u;
            return;
        }
        s.retry_at = s.now + 40u;
        return;
    }
    s.retries[op] = 0;
    if (op == CLOSE_SERVICE) {
        fail(MSG_UNCERTAIN);
        s.stage = ISOLATED;
    } else if (s.stage >= REVOKE && s.stage <= RESTORING) uncertain();
    else fail(MSG_ERROR);
    if (op == UPDATE_ROW) s.row = 0;
}

static void reply(Operation op)
{
    if (answer.result != FX_OK) { error(op, answer.result); return; }
    s.retries[op] = 0;
    if (op == OPEN_MENU || op == OPEN_EVENTS || op == OPEN_KEYS || op == OPEN_SERVICE) {
        if (!answer.value[0] || answer.value[1] != FX_BIND_DEVICE || answer.value[2] != FX_CALL_DEVICE) {
            fail(MSG_ERROR);
            return;
        }
    }
    switch (op) {
    case PLATFORM:
        if (supported()) s.identified = 1;
        else fail(MSG_UNSUPPORTED);
        break;
    case OPEN_MENU: s.menu = answer.value[0]; break;
    case ADD_ROW:
        s.row = (uint32_t)answer.value[0];
        if (!s.row || s.row != answer.value[0]) fail(MSG_ERROR);
        break;
    case UPDATE_ROW: s.showing = s.posted; break;
    case OPEN_EVENTS: s.camera = answer.value[0]; break;
    case OPEN_KEYS:
        if (answer.value[0] == s.camera) fail(MSG_UNSUPPORTED);
        else s.keys = answer.value[0];
        break;
    case SIGNAL: camera_signal(); break;
    case RESYNC: resync(); break;
    case SNAPSHOT: snapshot(); break;
    case SETTING: case SHIFT: setting(op); break;
    case OPEN_SERVICE:
        s.service = answer.value[0];
        s.streaming = 0;
        s.open_failures = s.read_at = s.actual = s.rate = s.goal = 0;
        s.seen_one = s.seen_zero = s.pages = s.checking = s.restore_attempts = 0;
        s.started = s.status_at = s.change_at = s.now;
        s.stage = PROBE;
        s.policy = (VrPolicy){0};
        s.message = MSG_PREPARE;
        break;
    case STATUS: status(); break;
    case CONFIGURE:
        s.goal = s.applying;
        s.started = s.now;
        s.status_at = s.now + 20u;
        s.stage = s.goal ? APPLYING : RESTORING;
        if (!s.goal) ++s.restore_attempts;
        else s.message = MSG_PREPARE;
        break;
    case BASELINE: baseline(); break;
    case EVENTS: events(); break;
    case CLOSE_SERVICE:
        s.stage = DETACHED;
        s.service = 0;
        s.acquire_at = s.now + 500u;
        s.view_at = s.now;
        break;
    case IDLE: break;
    }
}

static VrMessage display(void)
{
    if (s.stage >= REVOKE && s.stage <= RESTORING) return MSG_RESTORE;
    return s.fault ? s.fault : s.message;
}

static Operation next(void)
{
    if (s.now < s.retry_at) return IDLE;
    if (s.stage == CLOSE) return CLOSE_SERVICE;
    if (s.stage == REVOKE) { s.applying = 0; return CONFIGURE; }
    if (s.stage == WAIT_REVOKE || s.stage == RESTORING) {
        if (s.need_setting == SHIFT && s.shift_hint) return SHIFT;
        if (s.now >= s.status_at) return STATUS;
        if (s.streaming && s.now >= s.events_at) return EVENTS;
    }
    if (s.row && s.showing != display()) return UPDATE_ROW;
    if (s.fault || s.stage >= WAIT_REVOKE) return IDLE;
    if (!s.identified) return PLATFORM;
    if (!s.menu) return OPEN_MENU;
    if (!s.row) return ADD_ROW;
    if (!s.camera) return OPEN_EVENTS;
    if (!s.keys) return OPEN_KEYS;
    if (s.need_setting) return (Operation)s.need_setting;
    if (s.now >= s.key_at) return s.resync ? RESYNC : SIGNAL;
    if (s.now >= s.view_at) return SNAPSHOT;
    if (s.stage == DETACHED)
        return s.allowed && !s.shutter_down && !s.signal_count && !s.resync && s.now >= s.guard_until &&
               s.now >= s.acquire_at ? OPEN_SERVICE : IDLE;
    if (s.stage == PROBE || s.stage == APPLYING) {
        if (s.now >= s.status_at) return STATUS;
        if (s.stage == APPLYING && s.streaming && s.now >= s.events_at) return EVENTS;
        return IDLE;
    }
    if (s.stage == READING) return BASELINE;
    if (s.stage == READY) {
        if (s.now >= s.status_at) return STATUS;
        if (s.now >= s.events_at) return EVENTS;
        if (s.checking || s.pages || s.now < s.change_at || !vr_quiet(&s.policy, s.now)) return IDLE;
    }
    if (!s.allowed || !s.photo || s.now - s.last_photo > VIEW_MS) return IDLE;
    s.applying = s.stage == PREPARE ? VR_STOCK : vr_profile(&s.policy, s.now);
    if (s.applying == s.actual || s.shutter_down || s.signal_count || s.resync ||
        s.now < s.guard_until) return IDLE;
    return s.now - s.poll_at > 60u ? SIGNAL : CONFIGURE;
}

static FxResult call(const FxServiceModule *api, uint64_t handle, uint32_t sub,
                     const void *data, uint32_t bytes)
{
    return fx_sdk_platform(&s.client, api, FX_BIND_CALL, handle, sub, 0, data, bytes);
}

static FxResult issue(const FxServiceModule *api, Operation op)
{
    switch (op) {
    case PLATFORM: return fx_sdk_platform(&s.client, api, FX_BIND_INFO, 0, 0, 0, 0, 0);
    case OPEN_MENU: return fx_sdk_open(&s.client, api, "z63.menu", 1u);
    case ADD_ROW: return call(api, s.menu, VR_REGISTER, &vr_row, sizeof vr_row);
    case UPDATE_ROW: {
        VrUpdate u;
        s.posted = display();
        vr_update(&u, s.row, s.posted);
        return call(api, s.menu, VR_UPDATE, &u, sizeof u);
    }
    case OPEN_EVENTS: return fx_sdk_open(&s.client, api, FX_Z63_EVENTS_BINDING, FX_Z63_EVENTS_VERSION);
    case OPEN_KEYS: return fx_sdk_open_instance(&s.client, api, FX_Z63_EVENTS_BINDING, FX_Z63_EVENTS_VERSION);
    case SIGNAL: return call(api, s.keys, FX_Z63_EVENTS_NEXT, 0, 0);
    case RESYNC: return call(api, s.keys, FX_Z63_EVENTS_SNAPSHOT, 0, 0);
    case SNAPSHOT: return call(api, s.camera, FX_Z63_EVENTS_SNAPSHOT, 0, 0);
    case SETTING: case SHIFT: {
        const uint32_t key = op == SHIFT ? PIXEL_SHIFT : PHOTO_VR;
        return call(api, s.camera, FX_Z63_EVENTS_SETTING_GET, &key, sizeof key);
    }
    case OPEN_SERVICE: return fx_sdk_open(&s.client, api, SG_SERVICE, SG_VERSION);
    case STATUS: return call(api, s.service, SG_STATUS, 0, 0);
    case CONFIGURE: {
        const SgConfigure c = {.settings = s.applying};
        return call(api, s.service, SG_CONFIGURE, &c, sizeof c);
    }
    case BASELINE: {
        const SgRead page = {.area = SG_AREA_PARAMETERS, .offset = s.read_at, .bytes = SG_READ_MAX};
        return call(api, s.service, SG_READ, &page, sizeof page);
    }
    case EVENTS: {
        const SgNext poll = {0};
        return call(api, s.service, SG_NEXT, &poll, sizeof poll);
    }
    case CLOSE_SERVICE: return fx_sdk_platform(&s.client, api, FX_BIND_CLOSE, s.service, 0, 0, 0, 0);
    case IDLE: break;
    }
    return FX_STATE;
}

/* STOP may erase the last reply. Issue one explicit restore, then acknowledge
 * shutdown by draining the SDK queue (<= 8 events + EMPTY). The owner teardown
 * detaches all leases, including an OPEN whose acknowledgement was lost.
 * sg_stop can wait for a chip; let the Port run it outside the 200 ms grace. */
static void stop(const FxServiceModule *api)
{
    s.client.pending = 0;
    if (!s.stopping && s.service) {
        s.stopping = 1;
        s.applying = 0;
        if (issue(api, CONFIGURE) == FX_OK) return;
    }
    s.stopping = 1;
    (void)fx_sdk_submit(&s.client, api, FX_S_EVENT, 0, 0, 0);
}

int fenestra_module_entry(const FxModuleServices *base)
{
    if (!base || base->abi != FX_ABI || base->bytes != sizeof(FxServiceModule)) return FX_ARGUMENT;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (!api->exchange || api->service_abi != FX_SERVICE_ABI ||
        !api->owner || !api->generation || (api->capabilities & REQUIRED) != REQUIRED)
        return FX_ARGUMENT;
    if (s.generation != api->generation || s.owner != api->owner)
        s = (Runtime){.generation = api->generation, .owner = api->owner};
    if (api->event == FX_EVENT_STOP || s.stopping) { stop(api); return 0; }
    int clock_reset = api->time_ms < s.now;
    s.now = api->time_ms;
    if (s.client.pending) {
        FxResult r = fx_sdk_take(&s.client, api, &answer);
        if (r == FX_BUSY && s.now - s.sent_at < 200u) return 0;
        if (r == FX_OK) reply(s.pending);
        else {
            s.client.pending = 0;
            error(s.pending, FX_INTEGRITY);
        }
    }
    if (clock_reset) {
        /* Preserve an outstanding lease, including a just-completed OPEN.
         * Do not wait for any deadline from the previous clock epoch. */
        s.retry_at = s.view_at = s.acquire_at = s.started = s.status_at = s.now;
        s.guard_until = s.now + 500u;
        s.signal_count = s.shutter_down = 0;
        s.key_at = s.now;
        s.policy = (VrPolicy){0};
        s.last = MSG_WAIT;
        if (s.shift_hint) fail(MSG_ERROR);
        else release(MSG_PAUSE);
    }
    Operation op = next();
    if (op != IDLE) {
        FxResult r = issue(api, op);
        if (r != FX_OK) return (int)r;
        s.pending = op;
        s.sent_at = s.now;
    }
    return 0;
}
