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
#include "fenestra_z63_menu3.h"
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
    if (fxh_stopping()) return 0;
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
static int idle_for_write(void)
{
    const uint32_t k = port[PRORES] ? PRORES : H265;
    const uint32_t previous = failed[k];
    const int idle = look(k) && !recording(H265) && !recording(PRORES) &&
                     (k == PRORES || (h265.writable && h265.blocked_by == RWHQ_REASON_NONE));
    failed[k] = previous;
    return idle && !fxh_stopping();
}

static int save(const uint32_t target[KINDS])
{
    const char b[4] = {(char)('0' + target[H265]), (char)('0' + target[PRORES]), '\r', '\n'};
    const int result = fxh_save("VIDRATE.CFG", b, sizeof b);
    if (!result) for (uint32_t k = 0; k < KINDS; ++k) saved[k] = target[k];
    return result;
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

static uint64_t m3_port;
static uint32_t m3_h[4]; /* 0: H.265 subpage on 0x117; 1..3: ProRes 422/LT/Proxy mutex on 0x116 */
static int m3_tried;

static void m3_zero(void *p, uint32_t n) { for (uint32_t i = 0u; i < n; ++i) ((uint8_t *)p)[i] = 0u; }
static void m3_cstr(char *dst, uint32_t cap, const char *src) {
    uint32_t i = 0u;
    while (i + 1u < cap && src && src[i]) { dst[i] = src[i]; ++i; }
    dst[i] = 0;
}
static void m3_u16(uint16_t *dst, uint32_t cap, const uint16_t *src) {
    uint32_t i = 0u;
    while (i + 1u < cap && src && src[i]) { dst[i] = src[i]; ++i; }
    dst[i] = 0u;
}
static void m3_unreg(uint32_t idx) {
    if (!m3_port || !m3_h[idx]) return;
    uint32_t h = m3_h[idx];
    (void)fxh_call(m3_port, FX_Z63_M3_CMD(FX_Z63_MENU3_UNREGISTER), &h, 4u, 0);
    m3_h[idx] = 0u;
}
static void m3_sync(void) {
    if (!m3_port && !m3_tried) {
        m3_tried = 1;
        if (fxh_open_service("z63.menu", 1u, &m3_port) != FX_OK) m3_port = 0u;
    }
    if (!m3_port || fxh_stopping()) return;
    const FxServiceReply *r = 0;
    if (!m3_h[0]) {
        FxZ63Menu3Insert ins;
        m3_zero(&ins, (uint32_t)sizeof ins);
        ins.size = (uint32_t)sizeof ins;
        ins.version = FX_Z63_MENU3_VERSION;
        ins.group = 2u;
        ins.page_id = FX_Z63_M3_PAGE_VIDEO_TONE;
        ins.anchor_row_id = FX_Z63_M3_ROW_H265_NLOG;
        ins.position = FX_Z63_M3_POS_AFTER;
        ins.control = 5u; /* SUBPAGE -> vidrate OWN_PAGE */
        ins.order = 30;
        m3_cstr(ins.id, FX_Z63_MENU3_ID_BYTES, "vidrate.h265");
        m3_u16(ins.title_zh, FX_Z63_MENU3_TITLE_UTF16, u"H.265 码率");
        m3_u16(ins.title_en, FX_Z63_MENU3_TITLE_UTF16, u"H.265 rate");
        m3_u16(ins.help_zh, FX_Z63_MENU3_HELP_UTF16, u"调整 H.265 录像码率百分比。");
        m3_u16(ins.help_en, FX_Z63_MENU3_HELP_UTF16, u"Scale H.265 video bitrate.");
        ins.cond[0].kind = FX_Z63_M3_COND_PARENT_ROW_EQ;
        ins.cond[0].value = FX_Z63_M3_ROW_H265_10;
        if (fxh_call(m3_port, FX_Z63_M3_CMD(FX_Z63_MENU3_INSERT_ROW),
                     &ins, (uint32_t)sizeof ins, &r) == FX_OK && r && r->value[0])
            m3_h[0] = (uint32_t)r->value[0];
    }
    const int pr_ok = port[PRORES] && available(PRORES);
    if (pr_ok) {
        static const char *const ids[3] = {"vidrate.pr422", "vidrate.prlt", "vidrate.prproxy"};
        static const char *const badges[3] = {"422", "LT", "PXY"};
        static const uint16_t *const tzh[3] = {u"ProRes 422", u"ProRes 422 LT", u"ProRes 422 Proxy"};
        for (uint32_t i = 0u; i < 3u; ++i) {
            if (m3_h[1u + i]) continue;
            FxZ63Menu3Mutex mx;
            m3_zero(&mx, (uint32_t)sizeof mx);
            mx.size = (uint32_t)sizeof mx;
            mx.version = FX_Z63_MENU3_VERSION;
            mx.group = 2u;
            mx.page_id = FX_Z63_M3_PAGE_VIDEO_FILE;
            mx.group_key = 1u;
            mx.option_id = FX_Z63_M3_FILE_GRADE_BASE + i;
            mx.flags = FX_Z63_M3_FLAG_KEEP_GATE;
            mx.order = (int32_t)(10u + i);
            m3_cstr(mx.id, FX_Z63_MENU3_ID_BYTES, ids[i]);
            m3_cstr(mx.badge, FX_Z63_MENU3_BADGE_BYTES, badges[i]);
            m3_u16(mx.title_zh, FX_Z63_MENU3_TITLE_UTF16, tzh[i]);
            m3_u16(mx.title_en, FX_Z63_MENU3_TITLE_UTF16, tzh[i]);
            m3_u16(mx.help_zh, FX_Z63_MENU3_HELP_UTF16, u"切换 ProRes 422 压缩档位。");
            m3_u16(mx.help_en, FX_Z63_MENU3_HELP_UTF16, u"Pick ProRes 422 grade.");
            if (fxh_call(m3_port, FX_Z63_M3_CMD(FX_Z63_MENU3_MUTEX_OPTION),
                         &mx, (uint32_t)sizeof mx, &r) == FX_OK && r && r->value[0])
                m3_h[1u + i] = (uint32_t)r->value[0];
        }
    } else {
        for (uint32_t i = 1u; i < 4u; ++i) m3_unreg(i);
    }
}
static uint32_t m3_poll_pick(void) {
    if (!m3_port || (!m3_h[1] && !m3_h[2] && !m3_h[3])) return 0u;
    const FxServiceReply *r = 0;
    if (fxh_call(m3_port, FX_Z63_M3_CMD(FX_Z63_MENU3_POLL_EVENT), 0, 0u, &r) != FX_OK ||
        !r || r->bytes != sizeof(FxZ63Menu3Event)) return 0u;
    FxZ63Menu3Event ev;
    for (uint32_t i = 0u; i < sizeof ev; ++i) ((uint8_t *)&ev)[i] = r->data[i];
    if (ev.kind == FX_Z63_M3_EV_MUTEX_SELECT &&
        ev.row_or_option >= FX_Z63_M3_FILE_GRADE_BASE &&
        ev.row_or_option < FX_Z63_M3_FILE_GRADE_BASE + 3u) {
        set[PRORES] = 1u + (ev.row_or_option - FX_Z63_M3_FILE_GRADE_BASE);
        apply(PRORES);
        return 1u << PRORES;
    }
    if (ev.kind == FX_Z63_M3_EV_STOCK_SELECT && ev.row_or_option == FX_Z63_M3_ROW_PRORES_HQ) {
        set[PRORES] = 0u;
        apply(PRORES);
        return 1u << PRORES;
    }
    return 0u;
}
static void m3_close(void) {
    for (uint32_t i = 0u; i < 4u; ++i) m3_unreg(i);
    m3_port = 0u;
    m3_tried = 0;
}

static void body(void)
{
    if (!fxh_wait_ui(180000u) || fxh_stopping()) return;
    const int editable = load();
    if (fxh_stopping()) return;
    uint32_t target[KINDS] = {saved[H265], saved[PRORES]};
    int uncertain = 0;
    (void)fxh_open_service(H265_RATE_NAME, H265_RATE_VERSION, &port[H265]);
    (void)fxh_open_service(PRORES_GRADE_NAME, PRORES_GRADE_VERSION, &port[PRORES]);
    end = fxh_put(end, "VIDRATE 0.1.2\r\n"
                       "# ms=system counter timestamp (ms, low 32 bits), ready/reason=ProRes 422 non-HQ support\r\n"
                       "# used=encoder row target (bit/s), row_applied=copy scaled, file bitrate unknown\r\n");
    for (uint32_t k = 0; k < KINDS; ++k) if (set[k]) apply(k); else (void)look(k);
    note();
    show();
    (void)fxh_rows_show();
    m3_sync();
    uint32_t presses[KINDS], log_due = 0, save_tries = 0, turn = 0;
    for (uint32_t k = 0; k < KINDS; ++k) presses[k] = fxh_presses(k);
    while (!fxh_stopping()) {
        const uint32_t on = set[H265] || set[PRORES] || used[H265] || used[PRORES] ||
                            clearing[H265] || clearing[PRORES] || save_tries || log_due;
        fxh_sleep(200u);
        if (fxh_stopping()) break;
        const uint32_t was = prores.recording, result = h265.row_result, ready = prores.ready;
        uint32_t changed = m3_poll_pick();
        for (uint32_t k = 0; k < KINDS; ++k) {
            const uint32_t p = fxh_presses(k), n = p - presses[k];
            if (!n) continue;
            if (!used[k] && !clearing[k] && (!look(k) || !available(k))) {
                if (failed[k] == FX_BUSY) continue; /* Leave the press pending until STATUS answers. */
                /* Without verified hardware evidence, keep stock rate locked. */
                set[k] = 0u;
                if (!failed[k]) failed[k] = FX_CAPABILITY;
            } else {
                set[k] = (set[k] + n) % limit[k];
                apply(k);
            }
            presses[k] = p;
            changed |= 1u << k;
        }
        if (!changed && (!on || ++turn % 2u)) continue;
        int sampled[KINDS] = {0};
        if (!changed) for (uint32_t k = 0; k < KINDS; ++k) {
            if (fxh_presses(k) != presses[k]) continue; /* Do not apply the older choice while a press waits. */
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
        if (fxh_stopping()) break;
        if (sampled[H265] && sampled[PRORES]) {
            if (line_phase && !prores.recording) log_due = 1u;
            note();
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
        if (save_tries && idle_for_write()) {
            const int status = save(target);
            if (status == FXH_BUSY) --save_tries; /* only a busy OPEN can be retried without another edit */
            else {
                save_tries = 0u;
                uncertain = status != 0; /* a failed write or close may already have changed the file */
            }
            if (status && !save_tries) log_due = 0;
        }
        if (log_due && !save_tries && idle_for_write()) { log_due = 0; write_log(); }
        if (changed || !sampled[H265] || !sampled[PRORES] || prores.recording != was || h265.row_result != result || prores.ready != ready) {
            if (prores.ready != ready) m3_sync();
            show();
        }
    }
    m3_close();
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
    static const FxhConfig c = {.id = "vidrate", .body = body, .rows = 3u, .status_rows = 1u << 2, .place = 0u,
                                .title = "录像码率", .title_en = "Movie data rate",
        .help_zh = "调整 H.265 与 ProRes 录像码率。", .help_en = "Adjust video recording rate.",
        .gate_place = FXH_PLACE_VIDEO,
        .row_help_zh = k_help_zh, .row_help_en = k_help_en,
        .no_menu2_page = 1u,
    };
    return fxh_entry(base, &c);
}
