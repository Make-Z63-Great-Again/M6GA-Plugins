/* Project LuoTianyi 0.2.0: Haibiancheng 1.00 + Summer Blue 1.0.0 in one WLM.
 * Only this worker runs here. Haibiancheng opens camera.audio.record (v1);
 * the read-only dBFS meter only opens camera.display.scene (v1). */
#include "fxhost.h"
#include "port_record_sound.h"
#include "nf018.h"
#include "digits.h"

extern FxResult sb_close(uint64_t);

/* ---- Haibiancheng 1.00 ---- */
static uint64_t nf_port;
static NfStatus state;
static uint32_t polls, sets, opens, saves, failures, open_rc, query_rc, set_rc;
static int nf_valid, save_failed, open_failed;

static int snapshot(const uint32_t *id, NfStatus *out)
{
    const FxServiceReply *r = 0;
    ++polls;
    query_rc = fxh_call(nf_port, NF_QUERY, id, id ? 4u : 0u, &r);
    if (query_rc != FX_OK || !r || r->bytes != sizeof state) return 0;
    NfStatus next;
    for (unsigned i = 0; i < sizeof next; ++i) ((uint8_t *)&next)[i] = r->data[i];
    if (next.magic != NF_MAGIC || next.active > 1u) return 0;
    if (id && *id != next.sequence) return 0;
    *out = next;
    return 1;
}

static int query(void) { return snapshot(0, &state); }

static void nf_close(void)
{
    if (!nf_port) return;
    NfRequest off = {NF_MAGIC, 0u};
    (void)fxh_call(nf_port, NF_SWITCH, &off, (uint32_t)sizeof off, 0);
    if (sb_close(nf_port) == FX_OK) nf_port = 0;
    state.active = 0u;
}

static int nf_apply(uint32_t on)
{
    if (!on) {
        nf_close();
        nf_valid = 1;
        return 1;
    }
    if (!nf_port) {
        ++opens;
        open_rc = fxh_open_service(RECORD_NAME, RECORD_VERSION, &nf_port);
        if (open_rc != FX_OK || !nf_port) { nf_port = 0; return 0; }
    }
    if (!query()) return 0;
    if (state.active == on) return 1;
    NfRequest req = {NF_MAGIC, on};
    ++sets;
    set_rc = fxh_call(nf_port, NF_SWITCH, &req, (uint32_t)sizeof req, 0);
    return set_rc == FX_OK && query() && state.active == on;
}

#include "haibiancheng_reports.h"

/* ---- Summer Blue 1.0.0 ---- */
static uint64_t meter_binding;
static unsigned meter_shown, meter_reason_code, meter_enabled, meter_wanted;
static const char *meter_state_text;

static void meter_hide(void){
    if (meter_shown && fxh_call(meter_binding, FX_SCENE_HIDE, 0, 0, 0) == FX_OK) meter_shown = 0;
}
static void meter_release(void){
    if (meter_binding) {
        meter_hide();
        if (sb_close(meter_binding) == FX_OK) { meter_binding = 0; meter_shown = 0; }
    }
}

static void show(void)
{
    fxh_rows2(0, "海边城底噪滤波", (nf_valid && state.active) ? "开启" : "关闭");
    fxh_row(1, !nf_port ? "底噪状态: 已关闭（接口空闲）" :
             !nf_valid ? "底噪状态: 未确认" :
             !state.active ? "底噪状态: 已关闭" :
             state.refused ? "底噪状态: 存在拒绝块" :
             state.filtered ? "底噪状态: 已处理" : "底噪状态: 等待录音");
    fxh_rows2(2, "夏日无尽蓝电平表", meter_enabled ? "开启" : "关闭");
    fxh_row(3, meter_state_text);
    fxh_row(4, (nf_valid && state.active) ? "末级保护: -1.8 dBTP 联动" : "末级保护: 关闭");
    fxh_row(5, open_failed ? "提示: 录音接口被其他插件占用" :
             save_failed ? "提示: 设置保存失败" : "提示: 两项独立，默认均关闭");
}

static void log_status(uint32_t nf_wanted)
{
    fxh_log_clear();
    fxh_log("Project LuoTianyi 0.2.0 / Haibiancheng 1.00 + SummerBlue 1.0.0\r\n");
    fxh_log_num("nf_wanted ", nf_wanted); fxh_log_num("nf_valid ", (uint32_t)nf_valid);
    fxh_log_num("nf_active ", (nf_valid && state.active)); fxh_log_num("reason ", state.reason);
    fxh_log_num("opens ", opens); fxh_log_num("open_rc ", open_rc);
    fxh_log_num("polls ", polls); fxh_log_num("query_rc ", query_rc);
    fxh_log_num("sets ", sets); fxh_log_num("set_rc ", set_rc);
    fxh_log_num("meter_enabled ", meter_enabled); fxh_log_num("meter_code ", meter_reason_code);
    fxh_log_save();
}

static void meter_toggle(void)
{
    meter_wanted = !meter_wanted;
    meter_enabled = meter_wanted;
    if (meter_enabled && !meter_binding) {
        FxResult o = fxh_open_service("camera.display.scene", 1u, &meter_binding);
        if (o != FX_OK || !meter_binding) {
            meter_enabled = meter_wanted = 0; meter_binding = 0;
            meter_state_text = "电平表: 场景服务不可用";
            meter_reason_code = 1u;
        } else meter_state_text = "电平表: 等待输入";
    } else if (!meter_enabled) {
        meter_release();
        meter_state_text = "电平表: 已关闭";
    }
    fxh_save("LTY02.CFG", meter_wanted ? "S11\n" : "S10\n", 4u);
}

static void meter_step(void)
    {
    static uint32_t last_draw, last_poll;
    const uint32_t now = fxh_ms();
    if (!meter_enabled) { meter_release(); return; }
    if (now - last_poll < 80u) return;
    last_poll = now;
    const FxServiceReply *a = 0;
    FxResult res = fxh_call(meter_binding, 0x534204u, 0, 0, &a);
    if (res == FX_BUSY) { if (now - last_draw > 250u) meter_hide(); return; }
    if (res != FX_OK || !a || a->value[0] != 0x534204u) {
        meter_enabled = meter_wanted = 0; meter_release();
        meter_state_text = "电平表: 读取失败已关闭";
        meter_reason_code = (res == FX_OK) ? 99u : (uint32_t)res;
        fxh_save("LTY02.CFG", "S10\n", 4u);
        show();
        return;
    }
    if (!a->value[1]) {
        meter_hide();
        meter_state_text = "电平表: 等待录像输入";
        return;
    }
    if (a->value[1] != 2u) return;
    const unsigned left = attenuation((uint32_t)a->value[2]), right = attenuation((uint32_t)a->value[3]);
    FxSceneSubmission sub = sb_frame(left, right);
    FxResult submitted = sub.count <= 32u ? fxh_call(meter_binding, FX_SCENE_SUBMIT, &sub, (uint32_t)sizeof sub, &a) : FX_BUDGET;
    if (submitted == FX_OK) {
        meter_shown = 1; last_draw = now;
        meter_state_text = "电平表: 运行中";
        meter_reason_code = 0u;
    } else {
        meter_hide();
        if (submitted != FX_STATE && submitted != FX_BUSY) {
            meter_state_text = "电平表: 绘制失败";
            meter_reason_code = (uint32_t)submitted;
        }
    }
}

static void body(void)
{
    if (!fxh_wait_ui(180000u)) return;
    char cfg[5];
    uint32_t nf_wanted = fxh_load("LTY01.CFG", cfg, (uint32_t)sizeof cfg) == 4 &&
        cfg[0] == 'L' && cfg[1] == '1' && cfg[2] == '1' && cfg[3] == '\n';
    const uint32_t meter_saved = fxh_load("LTY02.CFG", cfg, (uint32_t)sizeof cfg) == 4 &&
        cfg[0] == 'S' && cfg[1] == '1' && cfg[2] == '1' && cfg[3] == '\n';
    if (nf_wanted) {
        nf_valid = nf_apply(1u);
        if (!nf_valid && !state.active) { nf_wanted = 0u; (void)fxh_save("LTY01.CFG", "L10\n", 4u); nf_close(); }
    } else {
        nf_valid = 1; nf_close();
    }
    if (meter_saved) {
        meter_wanted = meter_enabled = 1u;
        if (fxh_open_service("camera.display.scene", 1u, &meter_binding) != FX_OK || !meter_binding) {
            meter_enabled = meter_wanted = 0u; meter_binding = 0;
            meter_state_text = "电平表: 场景服务不可用";
            meter_reason_code = 1u;
        } else meter_state_text = "电平表: 等待输入";
    } else meter_state_text = "电平表: 已关闭";
    show();
    (void)fxh_rows_show();
    log_status(nf_wanted);
    int unsaved = 0;
    uint32_t seen0 = fxh_presses(0), seen2 = fxh_presses(2), last_poll = fxh_ms();
    while (!fxh_stopping()) {
        fxh_sleep(meter_enabled ? 80u : 200u);
        if (fxh_stopping()) break;
        const uint32_t p0 = fxh_presses(0), p2 = fxh_presses(2);
        const uint32_t toggle_nf = (p0 - seen0) & 1u, toggle_m = (p2 - seen2) & 1u;
        seen0 = p0; seen2 = p2;
        if (toggle_m) { meter_toggle(); show(); log_status(nf_wanted); }
        meter_step();
        if (toggle_nf) {
            nf_wanted = !nf_wanted;
            unsaved = 1;
            if (!nf_wanted) {
                nf_close();
                unsaved = 0;
                save_failed = fxh_save("LTY01.CFG", "L10\n", 4u) != 0;
                nf_valid = 1;
                show();
                log_status(nf_wanted);
                continue;
            }
            open_failed = 0;
            if (!nf_port) {
                ++opens;
                open_rc = fxh_open_service(RECORD_NAME, RECORD_VERSION, &nf_port);
                if (open_rc != FX_OK || !nf_port) {
                    nf_port = 0; nf_wanted = 0u; unsaved = 0;
                    nf_valid = 1;
                    save_failed = fxh_save("LTY01.CFG", "L10\n", 4u) != 0;
                    open_failed = 1;
                    show();
                    log_status(nf_wanted);
                    continue;
                }
            }
        }
        if (!nf_port) continue;
        if (!toggle_nf && !unsaved && !state.active && !pending && fxh_ms() - last_poll < 1000u) continue;
        last_poll = fxh_ms();
        const int prior = nf_valid;
        const uint32_t bad = state.refused, good = state.filtered;
        const int ok = nf_apply(nf_wanted);
        const int persist = unsaved && ok;
        if (persist) {
            unsaved = 0;
            save_failed = fxh_save("LTY01.CFG", nf_wanted ? "L11\n" : "L10\n", 4u) != 0;
        }
        if (!ok && query_rc == FX_BUSY && !toggle_nf) continue;
        nf_valid = ok;
        if (nf_valid) flush_reports(0);
        if (toggle_nf || persist || nf_valid != prior || (!bad && state.refused) || (!good && state.filtered)) {
            show();
            if (toggle_nf || persist || nf_valid != prior) log_status(nf_wanted);
        }
    }
    meter_release();
    if (nf_port && query()) flush_reports(1);
    nf_close();
}

int fenestra_module_entry(const FxModuleServices *base)
{
    static const FxhConfig config = {
        .id = "luotianyi", .body = body, .rows = 6u,
        .status_rows = (1u << 1) | (1u << 3) | (1u << 4) | (1u << 5),
        .place = FXH_PLACE_VIDEO, .title = "Project LuoTianyi", .title_en = "Project LuoTianyi"
    };
    return fxh_entry(base, &config);
}
