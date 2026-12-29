/* Movie data rate (录像码率) as a portable Fenestra module (vidrate.wlm), Nikon Z6III C2.01.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * H.265 at a part of the camera's own rate, and the smaller grades of ProRes 422. The Port does the work
 * (include/port_video_rates.h); this module has the choices, the menu, the setting and the log.
 *
 * Extensions: enable and status. File type: ProRes grades. H.265 quality: one target for both bit depths.
 * Saved in A:\FENESTRA\VIDRATE.CFG (two digits). Both are the camera's own at first.
 * A:\FENESTRA\VIDRATE.LOG describes the recordings since power-on, for checking on the camera.
 */
#include "fxhost.h"
#include "port_video_rates.h"
#include "h265_quality_record.h"
#include "prores_policy_build.h"

enum { H265, PRORES, KINDS };
static const uint32_t percent[] = {100u, 60u, 45u, 30u, 20u};
static const char *const h265_name[] = {"100%, 原厂", "60%", "45%", "30%", "20%"};
static const char *const prores_name[] = {"HQ, 原厂", "422", "LT", "Proxy"};
static const uint32_t limit[KINDS] = {5u, 4u};
static uint32_t set[KINDS], used[KINDS], saved[KINDS];      /* wanted; what the Port has; what the card has */
static uint32_t failed[KINDS];                              /* the Port's last refusal, 0 none */
static uint32_t sync_capable[KINDS], sync_bound[KINDS], sync_index[KINDS], sync_dirty[KINDS];
static uint32_t clearing[KINDS];                            /* unconfirmed setting must be returned to stock */
static uint64_t port[KINDS];
static RwhqStatus h265;
static ProresGradeStatus prores;
#include "vidrate_log.h"

static int ask(uint32_t kind, uint32_t op, const void *data, uint32_t bytes, void *out, uint32_t room)
{
    const FxServiceReply *r = 0;
    if (fxh_stopping()) return 0;
    if (!port[kind]) { failed[kind] = FX_CAPABILITY; return 0; }
    const FxResult e = fxh_call(port[kind], op, data, bytes, &r);
    if (e == FX_OK && r && r->bytes == room)
        for (uint32_t i = 0; i < room; ++i) ((uint8_t *)out)[i] = r->data[i];
    if (e == FX_OK && (!r || r->bytes != room)) { failed[kind] = FX_INTEGRITY; return 0; }
    if (op == 0u && e == FX_OK) {
        sync_capable[kind] = r->value[3] == VIDEO_MENU_SYNC_V1;
        if (sync_capable[kind] && r->value[2] > limit[kind]) { failed[kind] = FX_INTEGRITY; return 0; }
        sync_index[kind] = sync_capable[kind] ? (uint32_t)r->value[2] : 0u;
    }
    if (kind == H265 && op == RWHQ_OP_STATUS && e == FX_OK) {
        history_available = r->value[0] == RWHQ_COPIES_VERSION && r->value[1] <= UINT32_MAX &&
                            ((const RwhqStatus *)out)->available == 1u;
        copy_head = history_available ? (uint32_t)r->value[1] : 0u;
    }
    failed[kind] = (uint32_t)e;
    return e == FX_OK;
}
static int look(uint32_t kind)
{
    if (kind == H265) {
        RwhqStatus s;
        if (!ask(H265, RWHQ_OP_STATUS, 0, 0u, &s, sizeof s)) return 0;
        if (s.size == sizeof s && s.version == RWHQ_VERSION && s.available <= 1u && s.writable <= 1u) {
            h265 = s;
            return 1;
        }
    } else {
        ProresGradeStatus s;
        if (!ask(PRORES, PRORES_GRADE_STATUS, 0, 0u, &s, sizeof s)) return 0;
        if (s.grade < limit[PRORES] && s.ready <= 1u && s.active <= 1u && s.recording <= 3u) {
            prores = s;
            return 1;
        }
    }
    failed[kind] = FX_INTEGRITY;
    return 0;
}

static int available(uint32_t kind)
{
    if (kind == PRORES) return prores.ready == 1u && !prores.reason;
    const uint32_t guarded = RWHQ_UNVERIFIED_IDLE_ROWS | RWHQ_UNVERIFIED_RATE_CLASS;
    return h265.available == 1u && !(h265.unverified & ~guarded) && !h265.restoring &&
           (h265.blocked_by == RWHQ_REASON_NONE || h265.blocked_by == RWHQ_REASON_RECORDING);
}

/* A confirmed setting is for the next row. Only the recorder can report an applied row. */
static int matches(uint32_t kind, uint32_t choice)
{
    if (choice && !available(kind)) return 0;
    if (kind == PRORES)
        return prores.grade == choice && prores.active == (choice != 0u);
    return h265.size == sizeof h265 && h265.version == RWHQ_VERSION && !h265.restoring &&
           h265.percent == percent[choice] && h265.formats == (choice ? RWHQ_FORMATS_ALL : 0u);
}

/* The Port owns accepted menu picks; queued older events carry no authority. */
static int adopt_menu(uint32_t kind)
{
    if (!sync_bound[kind] || !sync_index[kind]) return 0;
    const uint32_t choice = sync_index[kind] - 1u;
    if (!matches(kind, choice)) return 0;
    if (set[kind] == choice && used[kind] == choice && !clearing[kind]) {
        if (failed[kind] == FX_BUSY) failed[kind] = 0u;
        return 0;
    }
    set[kind] = used[kind] = choice;
    clearing[kind] = failed[kind] = 0u;
    sync_dirty[kind] = 1u;
    return 1;
}

static int bind_menu(uint32_t kind)
{
    if (!sync_capable[kind]) return 1;
    RwprPolicyRecord policy;
    rwpr_build_policy(&policy, 15u);
    const void *data = kind == H265 ? (const void *)percent : (const void *)&policy;
    const uint32_t bytes = kind == H265 ? sizeof percent : sizeof policy;
    sync_bound[kind] = ask(kind, VIDEO_MENU_BIND, data, bytes, 0, 0u) ? 1u : 0u;
    return sync_bound[kind] != 0u;
}

static int request(uint32_t kind, uint32_t choice)
{
    if (kind == H265) {
        const RwhqRequest q = {sizeof q, RWHQ_VERSION, h265.revision, percent[choice], RWHQ_FORMATS_ALL, 0u};
        return ask(H265, choice ? RWHQ_OP_SET : RWHQ_OP_CLEAR, choice ? &q : 0,
                   choice ? sizeof q : 0u, &h265, sizeof h265);
    }
    ProresGradeSet q = {.grade = choice};
    RwprPolicyRecord policy;
    rwpr_build_policy(&policy, 15u);
    for (uint32_t i = 0; i < sizeof q.policy; ++i) q.policy[i] = ((const uint8_t *)&policy)[i];
    return ask(PRORES, PRORES_GRADE_SET, &q, sizeof q, &prores, sizeof prores);
}

static int recording(uint32_t kind)
{
    return kind == H265 ? h265.blocked_by == RWHQ_REASON_RECORDING : prores.recording != 0u;
}

static int confirmed(uint32_t kind, uint32_t choice, uint32_t before)
{
    const uint32_t after = h265.revision;
    if ((kind == H265 && (!after || after == before)) || !matches(kind, choice)) return 0;
    /* The recorder shares its lock with the service tick. Retry STATUS once, never the accepted SET. */
    if (!look(kind) && (failed[kind] != FX_BUSY || !look(kind))) return 0;
    return matches(kind, choice) && (kind != H265 || h265.revision == after);
}

static void withdraw(uint32_t kind)
{
    clearing[kind] = 1u;
    if (recording(kind)) { failed[kind] = FX_BUSY; return; }
    /* CLEAR discards a policy even when the Port no longer permits SET. */
    const uint32_t before = h265.revision;
    if (request(kind, 0u) && confirmed(kind, 0u, before)) {
        set[kind] = used[kind] = clearing[kind] = 0u;
    }
    /* A recovery must never save stock in place of the last confirmed preference. */
    if (!failed[kind]) failed[kind] = FX_INTEGRITY;
}

static void apply(uint32_t kind)
{
    const uint32_t choice = set[kind];
    for (uint32_t tries = 0; tries < 2u; ++tries) {
        if (!look(kind)) {
            if (used[kind] && failed[kind] != FX_BUSY) clearing[kind] = 1u;
            break;
        }
        if (sync_bound[kind] && sync_index[kind]) {
            if (matches(kind, sync_index[kind] - 1u)) (void)adopt_menu(kind);
            else failed[kind] = FX_BUSY;
            return;
        }
        if (clearing[kind] || (used[kind] && !matches(kind, used[kind]))) { withdraw(kind); return; }
        if (sync_bound[kind] && choice && matches(kind, choice)) {
            used[kind] = choice;
            return;
        }
        if (choice && !available(kind)) { failed[kind] = FX_CAPABILITY; break; }
        if (recording(kind)) { failed[kind] = FX_BUSY; break; }
        if (kind == H265 && choice && !h265.writable) { failed[kind] = FX_CAPABILITY; break; }
        const uint32_t before = h265.revision;
        if (!request(kind, choice)) {
            if ((kind == H265 || sync_bound[kind]) && failed[kind] == FX_STALE) continue;
            if (failed[kind] == FX_INTEGRITY || failed[kind] == FX_IO || failed[kind] == FX_TIMEOUT)
                withdraw(kind);
            break;
        }
        if (!confirmed(kind, choice, before)) {
            if (sync_bound[kind] && sync_index[kind] && matches(kind, sync_index[kind] - 1u)) {
                (void)adopt_menu(kind);
                return;
            }
            if (sync_bound[kind] && failed[kind] == FX_BUSY) return;
            /* A successful SET can leave an unconfirmed policy installed. */
            withdraw(kind);
            break;
        }
        used[kind] = choice;
        return;
    }
    if (failed[kind] != FX_BUSY) set[kind] = used[kind];
}

/* A busy binding is retried without withdrawing its peer's controls. */
static int start_sync(uint32_t kind)
{
    if (!bind_menu(kind)) return failed[kind] == FX_BUSY ? -1 : 0;
    if (set[kind]) apply(kind);
    return !failed[kind] || failed[kind] == FX_BUSY;
}

/* Only a known missing file or a complete record gives us a safe base for edits. */
static int load(void)
{
    char b[8] = {0};
    const int n = fxh_load("VIDRATE.CFG", b, sizeof b);
    if (n == FXH_MISSING) return 1;
    if (n != 2 && !(n == 3 && b[2] == '\n') && !(n == 4 && b[2] == '\r' && b[3] == '\n')) return 0;
    for (uint32_t k = 0; k < KINDS; ++k) if ((uint32_t)(b[k] - '0') >= limit[k]) return 0;
    for (uint32_t k = 0; k < KINDS; ++k) set[k] = saved[k] = (uint32_t)(b[k] - '0');
    return 1;
}

/* ProRes reports the phase for every format. A missing peer must not consume
 * the other service's busy retry, or turn an unavailable H.265 status into idle. */
static int idle_for_write(const uint32_t *target)
{
    const uint32_t phase = port[PRORES] ? PRORES : H265;
    for (uint32_t k = 0; k < KINDS; ++k) {
        const int edited = target && target[k] != saved[k];
        if (!edited && k != phase) continue;
        const uint32_t previous = failed[k];
        const int sampled = look(k);
        if (target && sampled && sync_bound[k] && sync_index[k] &&
            sync_index[k] - 1u != target[k]) { failed[k] = previous; return 0; }
        if (edited && (sampled ? !matches(k, target[k]) : failed[k] != FX_BUSY)) clearing[k] = 1u;
        failed[k] = previous;
        if (!sampled || recording(k) || (edited && clearing[k])) return 0;
    }
    return !fxh_stopping() && !recording(H265) &&
           (phase == PRORES || (h265.writable && h265.blocked_by == RWHQ_REASON_NONE));
}

static int save(const uint32_t target[KINDS])
{
    const char b[4] = {(char)('0' + target[H265]), (char)('0' + target[PRORES]), '\r', '\n'};
    const int result = fxh_save("VIDRATE.CFG", b, sizeof b);
    if (!result) for (uint32_t k = 0; k < KINDS; ++k) saved[k] = target[k];
    return result;
}

static void show_rate(const char *label)
{
    char rate[20];
    char *p = fxh_num(rate, observed_bps / 1000000u);
    uint32_t part = observed_bps % 1000000u;
    if (part) *p++ = '.';
    for (uint32_t d = 100000u; part && d; d /= 10u) {
        *p++ = (char)('0' + part / d);
        part %= d;
    }
    fxh_put(p, "Mb/s");
    fxh_rows2(2, label, rate);
}

static void show(void)
{
    static const char *const phase[] = {"等待录像", "准备录像", "正在录像", "正在结束"};
    fxh_rows2(0, "H.265 目标: ", h265_name[set[H265]]);
    fxh_rows2(1, "ProRes 目标: ", prores_name[set[PRORES]]);
    const uint32_t kind = failed[H265] || !port[H265] ? H265 : PRORES;
    if (clearing[H265] || clearing[PRORES]) fxh_row(2, "状态: 等待恢复原厂");
    else if (!port[H265] && !port[PRORES] && !failed[H265] && !failed[PRORES]) fxh_row(2, "状态: 正在读取");
    else if (!port[H265] || !port[PRORES]) fxh_row(2, "状态: 需要新版 Port");
    else if (!h265.available && h265.blocked_by == RWHQ_REASON_UNVERIFIED &&
             !prores.ready && prores.reason == FX_CAPABILITY && !used[H265] && !used[PRORES]) {
        if (observed_bps) show_rate(prores.recording ? "状态: 原厂目标" : "状态: 上次目标");
        else fxh_row(2, "状态: 仅原厂码率");
    }
    else if (failed[kind] == FX_BUSY) fxh_row(2, recording(kind) ? "状态: 停录后重试" : "状态: 等待确认");
    else if (failed[kind]) fxh_row(2, kind == H265 ? "状态: H.265 用不了" : "状态: ProRes 用不了");
    else if (set[H265] && !h265.available) fxh_row(2, "状态: H.265 用不了");   /* locked in this Port, or no route */
    else if (set[PRORES] && !prores.ready) fxh_row(2, "状态: ProRes 用不了");
    else if (used[H265] && h265.row_result == RWHQ_ROW_KEEPS_CLASS) fxh_row(2, "状态: 此格式仍为原厂");
    else if (observed_bps && observed_limit) show_rate(prores.recording ? "状态: 下限" : "状态: 上次下限");
    else if (observed_bps) show_rate(prores.recording ? "状态: 目标" : "状态: 上次目标");
    else if (!used[H265] && !used[PRORES]) fxh_row(2, "状态: 原厂码率");
    else if (prores.recording) fxh_rows2(2, "状态: ", phase[prores.recording & 3u]);
    else fxh_row(2, "状态: 等待录像");
}

/* Two recorder snapshots bound the encoder read. A menu can also be opened
 * after the clip, so keep the last confirmed target in RAM until the next take. */
static void observe_stock(void)
{
    if (look(PRORES)) {
        if (!prores.recording || prores.recording == 3u) return;
        const uint32_t take = prores.recordings;
        if (take && look(H265) && look(PRORES) && prores.recordings == take &&
            (prores.recording == 1u || prores.recording == 2u) && !h265.applied &&
            !h265.available && h265.blocked_by == RWHQ_REASON_UNVERIFIED &&
            h265.row_result == RWHQ_ROW_FULL_RATE && h265.percent == 100u &&
            h265.target_bps == h265.stock_bps && h265.stock_bps < 1000000000u &&
            !(h265.stock_bps % 1000000u)) {
            observed_bps = h265.stock_bps;
            note();
            return;
        }
    }
    observed_bps = 0u;
}

static void reflect_choices(uint32_t *allowed, int initial)
{
    if ((*allowed & (1u << H265)) && (!sync_bound[H265] || (initial && !sync_index[H265])) && !fxh_confirm_rate(used[H265])) {
        *allowed = fxh_rate_controls(*allowed & ~(1u << H265));
        if (used[H265]) withdraw(H265);
        failed[H265] = FX_CAPABILITY;
    }
    if ((*allowed & (1u << PRORES)) && (!sync_bound[PRORES] || (initial && !sync_index[PRORES])) && failed[PRORES] != FX_BUSY && !fxh_confirm_grade(used[PRORES])) {
        *allowed = fxh_rate_controls(*allowed & ~(1u << PRORES));
        if (used[PRORES]) withdraw(PRORES);
        failed[PRORES] = FX_CAPABILITY;
    }
}

static void run_enabled(void)
{
    reset_log();
    /* The previous take can still be draining when the switch is reopened.
     * Retry before restoring either policy and recheck the switch on each turn. */
    if (fxh_open_service(H265_RATE_NAME, H265_RATE_VERSION, &port[H265]) == FX_BUSY ||
        fxh_open_service(PRORES_GRADE_NAME, PRORES_GRADE_VERSION, &port[PRORES]) == FX_BUSY) {
        fxh_sleep(200u);
        return;
    }
    uint32_t allowed = 0u;
    for (uint32_t k = 0; k < KINDS; ++k) {
        if (look(k) && available(k)) allowed |= 1u << k;
        if (failed[k] == FX_BUSY) { fxh_sleep(200u); return; }
    }
    const int synchronous = sync_capable[H265] || sync_capable[PRORES];
    uint32_t binding_wait = 0u;
    int editable;
    if (synchronous) {
        editable = allowed && load();
        if (fxh_stopping() || (editable && !fxh_gate_enabled())) return;
        for (uint32_t k = 0; k < KINDS; ++k) {
            if (!(allowed & (1u << k))) continue;
            if (!sync_capable[k]) {
                if (set[k]) apply(k);
                continue;
            }
            const int started = start_sync(k);
            if (started <= 0) {
                allowed &= ~(1u << k);
                if (started < 0) binding_wait |= 1u << k;
                if (used[k]) withdraw(k);
            }
        }
        const uint32_t offered = allowed;
        allowed = fxh_rate_controls(allowed);
        for (uint32_t k = 0; k < KINDS; ++k)
            if ((offered & (1u << k)) && !(allowed & (1u << k)) && used[k]) withdraw(k);
    } else {
        /* Legacy Port: do not restore policies without their native controls. */
        allowed = fxh_rate_controls(allowed);
        if (fxh_stopping() || !fxh_gate_enabled()) return;
        editable = allowed && load();
        if (fxh_stopping() || (editable && !fxh_gate_enabled())) return;
        for (uint32_t k = 0; k < KINDS; ++k)
            if ((allowed & (1u << k)) && set[k]) apply(k);
    }
    uint32_t target[KINDS] = {saved[H265], saved[PRORES]};
    int uncertain = 0;
    begin_log();
    for (uint32_t k = 0; k < KINDS; ++k) {
        if (!((allowed | binding_wait) & (1u << k))) {
            if (!failed[k] && (set[k] || available(k))) failed[k] = FX_CAPABILITY;
            set[k] = 0u;
        }
    }
    for (uint32_t k = 0; k < KINDS; ++k)
        if (sync_bound[k] && look(k)) (void)adopt_menu(k);
    reflect_choices(&allowed, 1);
    note();
    show();
    uint32_t presses[KINDS], log_due = 0, save_tries = 0, turn = 0;
    for (uint32_t k = 0; k < KINDS; ++k) presses[k] = fxh_presses(k);
    while (!fxh_stopping()) {
        const uint32_t on = set[H265] || set[PRORES] || used[H265] || used[PRORES] ||
                            clearing[H265] || clearing[PRORES] || save_tries || log_due ||
                            (history_available && (allowed & (1u << H265))) ||
                            sync_bound[H265] || sync_bound[PRORES] || binding_wait;
        fxh_sleep(200u);
        if (fxh_stopping() || !fxh_gate_enabled()) break;
        const uint32_t was = prores.recording, result = h265.row_result, ready = prores.ready;
        uint32_t changed = 0;
        for (uint32_t k = 0; k < KINDS; ++k) {
            const uint32_t p = fxh_presses(k), n = p - presses[k];
            if (!n || !(allowed & (1u << k))) continue;
            if (sync_bound[k]) {
                if (look(k) && adopt_menu(k)) changed |= 1u << k;
                presses[k] = p;
                continue;
            }
            if (!used[k] && !clearing[k] && (!look(k) || !available(k))) {
                if (failed[k] == FX_BUSY) continue; /* Leave the press pending until STATUS answers. */
                /* Ignore queued clicks after the Port withdraws a capability. */
                set[k] = 0u;
                if (!failed[k]) failed[k] = FX_CAPABILITY;
            } else {
                set[k] = k == PRORES ? fxh_grade() : fxh_rate();
                apply(k);
            }
            presses[k] = p;
            changed |= 1u << k;
        }
        if (changed) observed_bps = 0u;
        if (!changed && !on && !allowed && port[H265] && port[PRORES]) {
            /* Stock observation is display-only. Never enter the save path. */
            if (++turn % 5u) continue;
            observe_stock();
            show();
            continue;
        }
        if (!changed && (!on || ++turn % 2u)) continue;
        int sampled[KINDS] = {0};
        int reflect_startup = 0;
        if (!changed) for (uint32_t k = 0; k < KINDS; ++k) {
            if (binding_wait & (1u << k)) {
                const int status_ok = look(k);
                if (!status_ok && failed[k] == FX_BUSY) continue;
                const int started = status_ok && available(k) ? start_sync(k) : 0;
                if (started < 0) continue;
                binding_wait &= ~(1u << k);
                if (started) {
                    allowed = fxh_rate_controls(allowed | (1u << k));
                    presses[k] = fxh_presses(k);
                    if (allowed & (1u << k)) {
                        if (look(k)) (void)adopt_menu(k);
                        reflect_startup = 1;
                    } else if (used[k]) withdraw(k);
                }
                if (!(allowed & (1u << k))) {
                    set[k] = 0u;
                    if (!failed[k]) failed[k] = FX_CAPABILITY;
                }
                changed |= 1u << k;
                continue;
            }
            if (fxh_presses(k) != presses[k]) continue; /* Do not apply the older choice while a press waits. */
            const int pending = (failed[k] == FX_BUSY || sync_bound[k]) && used[k] != set[k];
            sampled[k] = look(k);
            if (!sampled[k]) {
                if (failed[k] != FX_BUSY && (used[k] || pending)) {
                    if (used[k]) clearing[k] = 1u;
                    set[k] = used[k];
                    changed |= 1u << k;
                }
                continue;
            }
            if (sync_bound[k] && sync_index[k] && !matches(k, sync_index[k] - 1u)) {
                failed[k] = FX_BUSY; /* A transient snapshot must not revoke a newer pick. */
                continue;
            }
            if (sync_bound[k] && adopt_menu(k)) changed |= 1u << k;
            if (clearing[k] || (used[k] && !matches(k, used[k]))) {
                withdraw(k);
                changed |= 1u << k;
            } else if (pending && (!sync_bound[k] || !sync_index[k])) {
                if (recording(k)) failed[k] = FX_BUSY;
                else {
                    apply(k);
                    if (sync_bound[k] && !failed[k]) reflect_startup = 1;
                    changed |= 1u << k;
                }
            }
        }
        if (fxh_stopping()) break;
        for (uint32_t k = 0; k < KINDS; ++k)
            if (sync_dirty[k]) { changed |= 1u << k; sync_dirty[k] = 0u; }
        for (uint32_t k = 0; k < KINDS; ++k) {
            if ((allowed & (1u << k)) && (sampled[k] || (changed & (1u << k))) && !available(k))
                allowed = fxh_rate_controls(allowed & ~(1u << k));
        }
        if (changed) reflect_choices(&allowed, reflect_startup);
        const uint32_t previous_bps = observed_bps;
        if (sampled[H265] && sampled[PRORES]) {
            if (line_phase && !prores.recording && (!history_available || prores.grade)) log_due = 2u;
            note();
            if ((allowed & (1u << H265)) && collect_copies()) log_due = 2u;
        }
        /* Keep confirmed edits across a failed save. A refusal or an automatic
         * rollback must never replace either preference with stock. */
        if (editable && changed) {
            for (uint32_t k = 0; k < KINDS; ++k) {
                if (!(changed & (1u << k))) continue;
                if (!failed[k]) {
                    target[k] = used[k];
                    save_tries = 2u;
                } else if (clearing[k] || target[k] != used[k]) target[k] = saved[k];
            }
            if (!uncertain && target[H265] == saved[H265] && target[PRORES] == saved[PRORES]) save_tries = 0u;
        }
        if (save_tries && idle_for_write(target)) {
            const int status = save(target);
            if (status == FXH_BUSY) {
                if (sync_bound[H265] || sync_bound[PRORES]) save_tries = 1u;
                else --save_tries;
            }
            else {
                save_tries = 0u;
                uncertain = status != 0; /* a failed write or close may already have changed the file */
            }
            if (status && !save_tries) continue; /* Do not open another file on this turn. */
        }
        if (log_due && !save_tries && idle_for_write(0)) {
            if (fxh_save("VIDRATE.LOG", text, (uint32_t)(end - text)) == FXH_BUSY) --log_due;
            else log_due = 0u;
        }
        if (changed || observed_bps != previous_bps || !sampled[H265] || !sampled[PRORES] || prores.recording != was || h265.row_result != result || prores.ready != ready) show();
    }
}

static void body(void)
{
    if (!fxh_wait_ui(180000u) || fxh_stopping()) return;
    show();
    if (!fxh_rows_show()) return;
    while (!fxh_stopping()) {
        if (!fxh_gate_enabled()) { fxh_sleep(200u); continue; }
        run_enabled();
        if (fxh_stopping()) return;
        /* Detach now, including during recording. The Port drains the current
         * take and prevents the following take from inheriting either policy. */
        while (!fxh_stopping() && (port[H265] || port[PRORES])) {
            for (uint32_t k = 0; k < KINDS; ++k) {
                if (!port[k]) continue;
                const FxResult r = fxh_close_service(port[k]);
                if (r == FX_OK || r == FX_STALE) port[k] = 0u;
            }
            if (port[H265] || port[PRORES]) fxh_sleep(200u);
        }
        (void)fxh_rate_controls(0u);
        for (uint32_t k = 0; k < KINDS; ++k) set[k] = used[k] = saved[k] = failed[k] = clearing[k] = 0u;
        for (uint32_t k = 0; k < KINDS; ++k)
            sync_capable[k] = sync_bound[k] = sync_index[k] = sync_dirty[k] = 0u;
        h265 = (RwhqStatus){0};
        prores = (ProresGradeStatus){0};
        reset_log();
        show();
    }
}

static void run_and_release(void)
{
    body();
    /* Detach through the service so a take in progress drains normally.
     * Core will retire any remaining leases even if a close is busy. */
    for (uint32_t k = 0; k < KINDS; ++k)
        if (port[k]) (void)fxh_close_service(port[k]);
}

int fenestra_module_entry(const FxModuleServices *base)
{
    static const FxhConfig c = {.id = "vidrate", .body = run_and_release, .gate_place = FXH_PLACE_VIDEO,
        .title = "录像码率", .title_en = "Movie data rate",
        .help_zh = "调整 H.265 目标码率和 ProRes 422 档位。", .help_en = "Set H.265 or ProRes 422 rate."};
    return fxh_entry(base, &c);
}
