#include "af_codec_gate_core.h"
#include "af_overlay_menu.h"
#include "af_overlay_policy.h"
#include "af_overlay_scene.h"
#include "af_text.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static void make_valid(afcg_request *q, afcg_profile *p,
                       afcg_budget b[AFCG_RAIL_COUNT], afcg_evidence *e)
{
    memset(q, 0, sizeof(*q));
    memset(p, 0, sizeof(*p));
    memset(b, 0, sizeof(afcg_budget) * AFCG_RAIL_COUNT);
    memset(e, 0, sizeof(*e));
    q->codec = AFCG_CODEC_STOCK;
    q->readout = AFCG_STOCK_READOUT;
    q->af = AFCG_AF_SINGLE_POINT;
    q->subject_overlay = true;
    q->context_id = 42u;
    q->width = 6048u;
    q->height = 3402u;
    q->fps_num = 30u;
    q->fps_den = 1u;
    q->bit_depth = 10u;
    p->mode = *q;
    p->supported = AFCG_YES;
    p->minimum_thermal = AFCG_THERMAL_WARM;
    for (uint32_t i = 0u; i < AFCG_RAIL_COUNT; ++i) {
        p->required_bps[i] = 100u;
        b[i].available = AFCG_YES;
        b[i].sustainable_bps = 1000u;
        b[i].reserved_bps = 100u;
        e->budget[i] = b[i];
    }
    e->context_id = 42u;
    e->fresh = AFCG_YES;
    e->subject_overlay_capability = AFCG_YES;
    e->thermal = AFCG_THERMAL_COOL;
    e->profiles = p;
    e->profile_count = 1u;
}

static void test_core(void)
{
    afcg_request q;
    afcg_profile p;
    afcg_budget b[AFCG_RAIL_COUNT];
    afcg_evidence e;
    afcg_state s;
    static const afcg_reason limits[AFCG_RAIL_COUNT] = {
        AFCG_SENSOR_LIMIT, AFCG_ENCODER_LIMIT, AFCG_MEDIA_LIMIT,
    };
    make_valid(&q, &p, b, &e);
    afcg_init(&s);
    assert(afcg_apply(&s, false, &q, &e).request_reason == AFCG_OK);
    assert(!s.master_enabled && !s.custom_active);
    assert(afcg_apply(&s, true, &q, &e).request_reason == AFCG_OK);
    assert(s.custom_active && s.effective.af == AFCG_AF_SINGLE_POINT);
    q.af = AFCG_AF_OTHER;
    assert(afcg_apply(&s, true, &q, &e).request_reason == AFCG_AF_NOT_SINGLE_POINT);
    assert(s.custom_active);
    q.af = AFCG_AF_SINGLE_POINT;
    e.subject_overlay_capability = AFCG_UNKNOWN;
    assert(afcg_apply(&s, true, &q, &e).request_reason == AFCG_OVERLAY_UNKNOWN);
    e.subject_overlay_capability = AFCG_NO;
    assert(afcg_apply(&s, true, &q, &e).request_reason == AFCG_OVERLAY_UNSUPPORTED);
    e.subject_overlay_capability = AFCG_YES;
    e.thermal = AFCG_THERMAL_HOT;
    assert(afcg_apply(&s, true, &q, &e).request_reason == AFCG_THERMAL_LIMIT);
    e.thermal = AFCG_THERMAL_COOL;
    e.budget[1].available = AFCG_NO;
    assert(afcg_apply(&s, true, &q, &e).request_reason == AFCG_ENCODER_LIMIT);
    e.budget[1].available = AFCG_YES;
    assert(afcg_apply(&s, true, &q, &e).request_reason == AFCG_OK);
    e.context_id = 43u;
    assert(afcg_refresh(&s, &e).fallback_reason == AFCG_EVIDENCE_UNKNOWN);
    assert(!s.custom_active && s.master_enabled);
    for (uint32_t rail = 0u; rail < AFCG_RAIL_COUNT; ++rail) {
        make_valid(&q, &p, b, &e);
        e.budget[rail].available = AFCG_NO;
        assert(afcg_apply(&s, true, &q, &e).request_reason == limits[rail]);
        e.budget[rail].available = AFCG_YES;
        e.budget[rail].reserved_bps = 1000u;
        assert(afcg_apply(&s, true, &q, &e).request_reason == limits[rail]);
        p.required_bps[rail] = 0u;
        assert(afcg_apply(&s, true, &q, &e).request_reason == AFCG_PROFILE_INVALID);
    }
    make_valid(&q, &p, b, &e);
    q.readout = (afcg_readout)9;
    assert(afcg_apply(&s, true, &q, &e).request_reason == AFCG_BAD_MODE);
    make_valid(&q, &p, b, &e);
    assert(afcg_apply(&s, true, &q, NULL).request_reason == AFCG_EVIDENCE_UNKNOWN);
    afcg_profile dup[2] = {p, p};
    e.profiles = dup;
    e.profile_count = 2u;
    assert(afcg_apply(&s, true, &q, &e).request_reason == AFCG_PROFILE_AMBIGUOUS);
    make_valid(&q, &p, b, &e);
    q.subject_overlay = false;
    q.af = AFCG_AF_UNSPECIFIED;
    assert(afcg_apply(&s, true, &q, NULL).request_reason == AFCG_OK);
    assert(s.master_enabled && !s.custom_active);
}

static void test_policy(void)
{
    AfOverlayPolicy p;
    afcg_request q;
    afcg_profile prof;
    afcg_budget b[AFCG_RAIL_COUNT];
    afcg_evidence e;
    make_valid(&q, &prof, b, &e);
    af_overlay_policy_init(&p);
    assert(!af_overlay_policy_active(&p, 1, 0));
    af_overlay_policy_selected(&p, 1, 1);
    assert(!af_overlay_policy_active(&p, 1, 1));
    assert(af_overlay_policy_reason(&p) == AFCG_EVIDENCE_UNKNOWN);
    assert(af_overlay_policy_apply(&p, 1, &q, &e).request_reason == AFCG_OK);
    assert(af_overlay_policy_active(&p, 1, 1));
    assert(af_overlay_policy_reason(&p) == AFCG_OK);
    assert(!af_overlay_policy_active(&p, 0, 1));
    assert(af_overlay_policy_refresh(&p, NULL).fallback_reason == AFCG_EVIDENCE_UNKNOWN);
    assert(!af_overlay_policy_active(&p, 1, 1));
    assert(af_overlay_policy_reason(&p) == AFCG_EVIDENCE_UNKNOWN);
    af_overlay_policy_rollback(&p);
    assert(af_overlay_policy_reason(&p) == AFCG_OK);
    af_overlay_policy_selected(&p, 1, 1);
    af_overlay_policy_selected(&p, 1, 0);
    assert(af_overlay_policy_reason(&p) == AFCG_OK);
    assert(af_overlay_policy_reason(NULL) == AFCG_BAD_ARGUMENT);
}

static int u16eq(const uint16_t *a, const uint16_t *b)
{
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}

static void test_menu_and_text(void)
{
    AfOverlayMenuPlan plan;
    static const uint32_t good[7] = {
        0x2d7fu, 0x2d80u, 0x2d81u, 0x2e75u, 0x2d82u, 0x2e76u, 0x2d83u,
    };
    uint32_t bad[7];
    memcpy(bad, good, sizeof(good));
    bad[3] = 0x2e74u;
    af_overlay_menu_plan(&plan);
    assert(plan.stock_page_id == 0x92u && plan.option_page_id == 0x7031u);
    assert(plan.row_text_base == 3424u && plan.menu_row_id == 0x7f88u);
    assert(plan.setting_af_area_key == 0x0600056du);
    assert(plan.setting_subject_key == 0x0600058du);
    assert(af_overlay_menu_stock_valid(7u, good, 1u));
    assert(!af_overlay_menu_stock_valid(7u, bad, 1u));
    assert(!af_overlay_menu_stock_valid(6u, good, 1u));
    assert(!af_overlay_menu_stock_valid(7u, good, 0u));
    for (uint32_t lang = 0u; lang < 2u; ++lang) {
        uint32_t count = 0u;
        const AfTextEntry *e = af_text_entries(lang, &count);
        assert(e && count == 10u);
        for (uint32_t i = 0u; i < count; ++i) {
            uint32_t n = 0u;
            assert(e[i].slot == i);
            while (e[i].text[n] && n < 40u) ++n;
            assert(n > 0u && n < 40u);
        }
    }
    uint32_t count = 0u;
    const AfTextEntry *hans = af_text_entries(0u, &count);
    const AfTextEntry *hant = af_text_entries(1u, &count);
    assert(u16eq(hans[0].text, u"单点 AF 主体叠加: 关闭"));
    assert(u16eq(hans[1].text, u"单点 AF 主体叠加: 开启"));
    assert(u16eq(hans[3].text, u"✓ 关闭"));
    assert(u16eq(hans[5].text, u"✓ 开启"));
    assert(u16eq(hans[7].text, u"返回"));
    assert(u16eq(hant[1].text, u"單點 AF 主體疊加: 開啟"));
}

static void test_stock_freshness(void)
{
    AfOverlayPolicy p;
    af_overlay_policy_init(&p);
    uint8_t c[4] = {3, 0, 1, 2};
    assert(!af_overlay_policy_observe(&p, 1, c, 100));
    af_overlay_policy_selected(&p, 1, 1);
    assert(!af_overlay_policy_observe(&p, 1, c, 100));
    c[0] = 0; c[1] = 1; c[2] = 2;
    assert(!af_overlay_policy_observe(&p, 1, c, 300));
    c[3] = 3;
    assert(af_overlay_policy_observe(&p, 1, c, 500));
    assert(af_overlay_policy_fresh(&p, 1, 999));
    assert(!af_overlay_policy_fresh(&p, 1, 1000));
    assert(!af_overlay_policy_fresh(&p, 2, 501));
    assert(!af_overlay_policy_fresh(&p, 1, 499));
    for (uint64_t t = 700; t <= 2100; t += 200)
        assert(af_overlay_policy_observe(&p, 1, c, t));
    assert(af_overlay_policy_fresh(&p, 1, 2299));
    assert(!af_overlay_policy_fresh(&p, 1, 2300)); /* Oldest rail expires. */
    assert(!af_overlay_policy_observe(&p, 2, c, 2301));
    c[0] = 2; /* Skipped a position during a short polling interval. */
    assert(!af_overlay_policy_observe(&p, 2, c, 2400) && !p.stock_context);
    c[0] = 4;
    assert(!af_overlay_policy_observe(&p, 2, c, 2500));
    assert(!p.gate.custom_active);
    af_overlay_policy_rollback(&p);
    assert(!af_overlay_policy_fresh(&p, 2, 2500));
}

static void test_scene_overlay_budget(void)
{
    Subject subs[6];
    memset(subs, 0, sizeof(subs));
    /* Subject 0: blocked (must be skipped) */
    subs[0].birth = 1u; subs[0].id = 10; subs[0].blocked = 1u;
    subs[0].parts = 1u; subs[0].part[0] = (SubjectPart){100, 100, 40, 40, 0u};
    /* Subject 1: small head */
    subs[1].birth = 2u; subs[1].id = 11;
    subs[1].parts = 1u << 2; subs[1].part[2] = (SubjectPart){40, 60, 24, 24, 0u};
    /* Subject 2: face */
    subs[2].birth = 3u; subs[2].id = 12;
    subs[2].parts = 1u; subs[2].part[0] = (SubjectPart){120, 80, 50, 60, 0u};
    /* Subject 3: active AF target (face) */
    subs[3].birth = 4u; subs[3].id = 13;
    subs[3].parts = 1u; subs[3].part[0] = (SubjectPart){200, 120, 60, 70, 0u};
    /* Subject 4: another face */
    subs[4].birth = 5u; subs[4].id = 14;
    subs[4].parts = 1u; subs[4].part[0] = (SubjectPart){260, 140, 45, 45, 0u};
    /* Subject 5: eye-only (no face/head/body -> skipped) */
    subs[5].birth = 6u; subs[5].id = 15;
    subs[5].parts = (1u << 4) | (1u << 5);
    subs[5].part[4] = (SubjectPart){10, 10, 5, 5, 0u};
    subs[5].part[5] = (SubjectPart){20, 10, 5, 5, 0u};

    const AfOverlayViewArea view = {0u, 54u, 1024u, 576u};
    AfOverlayRect rects[AF_OVERLAY_MAX_RECTS];
    AfOverlayDrawStats stats;
    uint32_t n = af_overlay_build_scene(subs, 6u, 320, 240, 13, &view,
                                        AF_OVERLAY_MAX_RECTS, AF_OVERLAY_DS_PIXELS,
                                        rects, &stats);
    assert(n == stats.rects);
    assert(stats.subjects_drawn == AF_OVERLAY_MAX_SUBJECTS);
    assert(stats.rects + 1u <= AF_OVERLAY_DS_COMMANDS);
    assert(stats.pixels <= AF_OVERLAY_DS_PIXELS);
    /* Active target comes first in green corner brackets. */
    assert(rects[0].rgb == AF_OVERLAY_COLOR_ACTIVE);
    for (uint32_t i = 0u; i < n; ++i) {
        assert(rects[i].w > 0u && rects[i].h > 0u);
        assert(rects[i].x < 1024u && rects[i].x + rects[i].w <= 1024u);
        assert(rects[i].y >= 54u && rects[i].y + rects[i].h <= 54u + 576u);
    }

    /* Tight pixel budget must never be exceeded. */
    n = af_overlay_build_scene(subs, 6u, 320, 240, 13, &view,
                               AF_OVERLAY_MAX_RECTS, 200u, rects, &stats);
    assert(n == stats.rects);
    assert(stats.pixels <= 200u);

    /* Tight command budget (e.g. 5 commands total -> 4 rects) must still work safely. */
    n = af_overlay_build_scene(subs, 6u, 320, 240, 13, &view,
                               4u, AF_OVERLAY_DS_PIXELS, rects, &stats);
    assert(n <= 4u && stats.subjects_drawn == 1u);

    /* An observer draws one validated detection. Include chroma-pair rounding. */
    assert(!af_overlay_build_stock_box(subs, 6, 320, 240, 13, &view, 8, 2048, rects, &stats));
    assert(!stats.subjects_drawn);
    subs[1].part[2].source = 1; subs[3].part[0].source = 2;
    n = af_overlay_build_stock_box(subs, 6, 320, 240, 13, &view, 8, 2048, rects, &stats);
    assert(n == 8 && stats.subjects_drawn == 1 && stats.pixels <= 2048);
    assert(rects[0].rgb == AF_OVERLAY_COLOR_ACTIVE);
    subs[3].blocked = 1;
    n = af_overlay_build_stock_box(subs, 6, 320, 240, 13, &view, 8, 2048, rects, &stats);
    assert(n == 4 && stats.subjects_drawn == 1 && rects[0].rgb == AF_OVERLAY_COLOR_OTHER);
    subs[1].part[2].x = 0;
    const AfOverlayViewArea odd = {1u, 0u, 1022u, 682u};
    assert(!af_overlay_build_stock_box(subs, 6, 320, 240, 13, &odd, 8, 2048, rects, &stats));
    assert(!stats.rects && !stats.pixels);
    subs[1].part[2].x = -1;
    assert(!af_overlay_build_stock_box(subs, 6, 320, 240, 13, &view, 8, 2048, rects, &stats));
}

int main(void)
{
    test_core();
    test_policy();
    test_stock_freshness();
    test_menu_and_text();
    test_scene_overlay_budget();
    printf("ALL AF OVERLAY POLICY TESTS PASSED!\n");
    return 0;
}
