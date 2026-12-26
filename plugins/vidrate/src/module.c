/* Movie data rate (录像码率) as a portable Fenestra module (vidrate.wlm), Nikon Z6III C2.01.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * H.265 at a part of the camera's own rate, and the smaller grades of ProRes 422. The Port does the work
 * (include/port_video_rates.h); this module has the choices, the menu, the setting and the log.
 *
 * Rows:   "H.265 码率: ..."      "ProRes 422: ..."      "状态: ..."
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
static uint32_t clearing[KINDS];                            /* unconfirmed setting must be returned to stock */
static uint64_t port[KINDS];
static RwhqStatus h265;
static ProresGradeStatus prores;

static int ask(uint32_t kind, uint32_t op, const void *data, uint32_t bytes, void *out, uint32_t room)
{
    const FxServiceReply *r = 0;
    if (!port[kind]) { failed[kind] = FX_CAPABILITY; return 0; }
    const FxResult e = fxh_call(port[kind], op, data, bytes, &r);
    if (e == FX_OK && r && r->bytes == room)
        for (uint32_t i = 0; i < room; ++i) ((uint8_t *)out)[i] = r->data[i];
    if (e == FX_OK && (!r || r->bytes != room)) { failed[kind] = FX_INTEGRITY; return 0; }
    failed[kind] = (uint32_t)e;
    return e == FX_OK;
}
static int look(uint32_t kind)
{
    if (kind == H265) {
        if (!ask(H265, RWHQ_OP_STATUS, 0, 0u, &h265, sizeof h265)) return 0;
        if (h265.size == sizeof h265 && h265.version == RWHQ_VERSION &&
            h265.available <= 1u && h265.writable <= 1u) return 1;
    } else {
        if (!ask(PRORES, PRORES_GRADE_STATUS, 0, 0u, &prores, sizeof prores)) return 0;
        if (prores.grade < limit[PRORES] && prores.ready <= 1u && prores.active <= 1u &&
            prores.recording <= 3u) return 1;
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
    return (kind != H265 || (after && after != before)) && matches(kind, choice) &&
           look(kind) && matches(kind, choice) && (kind != H265 || h265.revision == after);
}

static void withdraw(uint32_t kind)
{
    clearing[kind] = 1u;
    if (recording(kind)) { failed[kind] = FX_BUSY; return; }
    if (kind == H265 && !h265.writable) { failed[kind] = FX_CAPABILITY; return; }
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
        if (!look(kind)) break;
        if (clearing[kind]) { withdraw(kind); return; }
        if (choice && !available(kind)) { failed[kind] = FX_CAPABILITY; break; }
        if (recording(kind)) { failed[kind] = FX_BUSY; break; }
        if (kind == H265 && !h265.writable) { failed[kind] = FX_CAPABILITY; break; }
        const uint32_t before = h265.revision;
        if (!request(kind, choice)) {
            if (kind == H265 && failed[kind] == FX_STALE) continue;
            if (failed[kind] == FX_INTEGRITY || failed[kind] == FX_IO || failed[kind] == FX_TIMEOUT)
                withdraw(kind);
            break;
        }
        if (!confirmed(kind, choice, before)) {
            /* A successful SET can leave an unconfirmed policy installed. */
            withdraw(kind);
            break;
        }
        used[kind] = choice;
        return;
    }
    if (failed[kind] != FX_BUSY) set[kind] = used[kind];
}

static void load(void)
{
    char b[8] = {0};
    const int n = fxh_load("VIDRATE.CFG", b, sizeof b);
    if (n != 2 && !(n == 3 && b[2] == '\n') && !(n == 4 && b[2] == '\r' && b[3] == '\n')) return;
    for (int i = 0; i < (int)KINDS; ++i)
        if (b[i] >= '0' && (uint32_t)(b[i] - '0') < limit[i]) set[i] = saved[i] = (uint32_t)(b[i] - '0');
}
static void save(uint32_t changed)
{
    /* Only store applied grades. Leave each pending or refused grade unchanged. */
    const uint32_t h = (changed & (1u << H265)) && !failed[H265] ? used[H265] : saved[H265];
    const uint32_t p = (changed & (1u << PRORES)) && !failed[PRORES] ? used[PRORES] : saved[PRORES];
    if (h == saved[H265] && p == saved[PRORES]) return;
    const char b[4] = {(char)('0' + h), (char)('0' + p), '\r', '\n'};
    if (!fxh_save("VIDRATE.CFG", b, sizeof b)) { saved[H265] = h; saved[PRORES] = p; }
}

static void show(void)
{
    static const char *const phase[] = {"等待录像", "准备录像", "正在录像", "正在收尾"};
    fxh_rows2(0, "H.265 码率: ", h265_name[set[H265]]);
    fxh_rows2(1, "ProRes 422: ", prores_name[set[PRORES]]);
    const uint32_t kind = failed[H265] || !port[H265] ? H265 : PRORES;
    if (!port[H265] || !port[PRORES]) fxh_row(2, "状态: 需要新版 Port");
    else if (failed[kind] == FX_BUSY) fxh_row(2, "状态: 录完再生效");
    else if (failed[kind]) fxh_row(2, kind == H265 ? "状态: H.265 用不了" : "状态: ProRes 用不了");
    else if (set[H265] && !h265.available) fxh_row(2, "状态: H.265 用不了");   /* locked in this Port, or no route */
    else if (set[PRORES] && !prores.ready) fxh_row(2, "状态: ProRes 用不了");
    else if (!used[H265] && !used[PRORES]) fxh_row(2, "状态: 关闭, 原厂码率");
    else if (prores.recording) fxh_rows2(2, "状态: ", phase[prores.recording & 3u]);
    else if (used[H265] && h265.row_result == RWHQ_ROW_KEEPS_CLASS) fxh_row(2, "状态: 此格式仍为原厂");
    else fxh_row(2, "状态: 等待录像");
}

/* The encoder can request its row after the first PREPARE sample. */
static char text[4096], *end = text;
static uint32_t line_phase = UINT32_MAX, line_take, line_result;
static void number(const char *name, uint32_t v) { end = fxh_num(fxh_put(end, name), v); }
static void note(void)
{
    if (prores.recording == line_phase && prores.recordings == line_take && h265.row_result == line_result) return;
    line_phase = prores.recording;
    line_take = prores.recordings;
    line_result = h265.row_result;
    /* Allow ten digits per field plus the optional HQ note and terminator. */
    if (end - text > (long)sizeof text - 352) return;
    number("ms ", fxh_ms()); number(" take ", line_take); number(" phase ", line_phase);
    number(" h265 ", h265.percent); number(" row ", h265.row); number(" result ", h265.row_result);
    number(" size ", h265.width); number("x", h265.height); number(" fps ", h265.fps_num); number("/", h265.fps_den);
    number(" stock ", h265.stock_bps); number(" used ", h265.target_bps);
    number(" row_applied ", h265.applied); number(" blocked ", h265.blocked_by); number(" unverified ", h265.unverified);
    number(" prores ", prores.grade); number(" ready ", prores.ready); number(" reason ", prores.reason);
    if (!prores.ready && prores.reason == FX_CAPABILITY) end = fxh_put(end, " (FX_CAPABILITY, HQ only)");
    end = fxh_put(end, "\r\n");
}
static void write_log(void) { (void)fxh_save("VIDRATE.LOG", text, (uint32_t)(end - text)); }

static void body(void)
{
    if (!fxh_wait_ui(180000u)) return;
    load();
    (void)fxh_open_service(H265_RATE_NAME, H265_RATE_VERSION, &port[H265]);
    (void)fxh_open_service(PRORES_GRADE_NAME, PRORES_GRADE_VERSION, &port[PRORES]);
    end = fxh_put(end, "VIDRATE 0.1.2\r\n"
                       "# ms=system counter timestamp (ms, low 32 bits), ready/reason=ProRes 422 non-HQ support\r\n"
                       "# used=encoder row target (bit/s), row_applied=copy scaled, file bitrate unknown\r\n");
    for (uint32_t k = 0; k < KINDS; ++k) if (set[k]) apply(k); else (void)look(k);
    note();
    write_log();
    show();
    (void)fxh_rows_show();
    uint32_t presses[KINDS], logged = 0, turn = 0;
    for (uint32_t k = 0; k < KINDS; ++k) presses[k] = fxh_presses(k);
    while (!fxh_stopping()) {
        const uint32_t on = set[H265] || set[PRORES] || used[H265] || used[PRORES] || clearing[H265] || clearing[PRORES];
        fxh_sleep(200u);
        uint32_t changed = 0;
        for (uint32_t k = 0; k < KINDS; ++k) {
            const uint32_t p = fxh_presses(k), n = p - presses[k];
            if (!n) continue;
            presses[k] = p;
            set[k] = (set[k] + n) % limit[k];
            apply(k);
            changed |= 1u << k;
        }
        if (changed) { save(changed); show(); continue; }
        if (!on || ++turn % 2u) continue;
        const uint32_t was = prores.recording, result = h265.row_result, ready = prores.ready;
        int sampled[KINDS];
        for (uint32_t k = 0; k < KINDS; ++k) {
            const int pending = failed[k] == FX_BUSY && used[k] != set[k];
            sampled[k] = look(k);
            if (!sampled[k]) {
                if (pending) failed[k] = FX_BUSY;
                continue;
            }
            if (clearing[k] || (used[k] && !matches(k, used[k]))) {
                withdraw(k);
                changed |= 1u << k;
            } else if (pending) {
                if (recording(k)) failed[k] = FX_BUSY;
                else { apply(k); changed |= 1u << k; }
            }
        }
        if (sampled[H265] && sampled[PRORES]) note();
        if (changed) save(changed);
        if (changed || !sampled[H265] || !sampled[PRORES] || prores.recording != was || h265.row_result != result || prores.ready != ready) show();
        if (!prores.recording && was) logged = 1;
        if (logged && !prores.recording) { logged = 0; write_log(); }
    }
}

int fenestra_module_entry(const FxModuleServices *base)
{
    static const char *const k_help_zh[] = {
        "按百分比调整 H.265 录像码率。",
        "选择 ProRes 422 压缩质量档位。",
        "显示录像码率当前状态与限制。"
    };
    static const char *const k_help_en[] = {
        "Scale H.265 video bitrate.",
        "Pick ProRes 422 grade.",
        "Video bitrate status."
    };
    static const FxhConfig c = {.id = "vidrate", .body = body, .rows = 3u, .status_rows = 1u << 2, .place = FXH_PLACE_NATIVE_VIDEO_FILE,
                                .title = "录像码率", .title_en = "Movie data rate",
        .help_zh = "调整 H.265 与 ProRes 录像码率。", .help_en = "Adjust video recording rate.",
        .row_help_zh = k_help_zh, .row_help_en = k_help_en,
    };
    return fxh_entry(base, &c);
}
