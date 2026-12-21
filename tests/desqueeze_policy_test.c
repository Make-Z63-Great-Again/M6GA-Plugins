#include "desqueeze_policy.h"

#include <stdint.h>
#include <stdio.h>

static int total;
static int failed;

static void check_true(const char *name, int ok)
{
    ++total;
    if (ok) {
        printf("PASS %s\n", name);
        return;
    }
    ++failed;
    printf("FAIL %s\n", name);
}

static void check_u32(const char *name, uint32_t actual, uint32_t expected)
{
    ++total;
    if (actual == expected) {
        printf("PASS %s\n", name);
        return;
    }
    ++failed;
    printf("FAIL %s: got 0x%08x, want 0x%08x\n", name, actual, expected);
}

int main(void)
{
    static const uint16_t fitted[7][2] = {
        {112u, 572u}, {120u, 564u}, {124u, 558u}, {150u, 534u},
        {162u, 522u}, {182u, 502u}, {198u, 486u},
    };
    static const uint16_t open_fitted[7][2] = {
        {68u, 614u}, {78u, 602u}, {84u, 596u}, {114u, 568u},
        {128u, 554u}, {152u, 530u}, {170u, 510u},
    };
    uint32_t packed = 0u;
    uint16_t y0;
    uint16_t y1;
    uint16_t ny0;
    uint16_t ny1;
    uint16_t sy0;
    uint16_t sy1;
    FxZ63DesqRect rect;
    FxZ63DesqRect bad;
    FxZ63DesqLitRect lit[2] = {
        {100, 100, 200, 200},
        {300, 200, 400, 300},
    };
    FxZ63DesqLitRect unchanged = {100, 100, 200, 200};
    FxZ63DesqLitRect edge = {100, 100, 200, 200};
    FxZ63DesqLitRect applies = {100, 100, 200, 200};
    FxZ63DesqLitRect negative = {100, 100, 200, 200};
    FxZ63DesqLitRect many[301];
    uint32_t native_pack = 54u | (630u << 16);
    uint32_t shown_pack = 198u | (486u << 16);
    uint32_t reversed_pack = 630u | (54u << 16);
    uint32_t seen = FX_Z63_DESQ_OFF;
    uint64_t fitted_rows;
    uint64_t rows;
    FxZ63DesqWindowAction action;

    check_true("constants: ratio enum",
               FX_Z63_DESQ_OFF == 0u && FX_Z63_DESQ_125 == 1u &&
               FX_Z63_DESQ_130 == 2u && FX_Z63_DESQ_133 == 3u &&
               FX_Z63_DESQ_150 == 4u && FX_Z63_DESQ_160 == 5u &&
               FX_Z63_DESQ_180 == 6u && FX_Z63_DESQ_200 == 7u &&
               FX_Z63_DESQ_COUNT == 8u);
    check_true("constants: movie scope and lit limits",
               FX_Z63_DESQ_OUTPUT_LCD == 0u && FX_Z63_DESQ_MOVIE_CLASS == 1u &&
               FX_Z63_DESQ_MOVIE_WIDTH == 1024u &&
               FX_Z63_DESQ_MOVIE_Y0 == 54u && FX_Z63_DESQ_MOVIE_Y1 == 630u &&
               FX_Z63_DESQ_BASE_HEIGHT == 576u &&
               FX_Z63_DESQ_LIT_MAX_POINTS == 0x12bu &&
               FX_Z63_DESQ_MASK_CHANGE_BITS == 5u);

    check_true("ratio numerators: off and seven active steps",
               fx_z63_desq_ratio_numerator(FX_Z63_DESQ_OFF) == 100u &&
               fx_z63_desq_ratio_numerator(FX_Z63_DESQ_125) == 125u &&
               fx_z63_desq_ratio_numerator(FX_Z63_DESQ_130) == 130u &&
               fx_z63_desq_ratio_numerator(FX_Z63_DESQ_133) == 133u &&
               fx_z63_desq_ratio_numerator(FX_Z63_DESQ_150) == 150u &&
               fx_z63_desq_ratio_numerator(FX_Z63_DESQ_160) == 160u &&
               fx_z63_desq_ratio_numerator(FX_Z63_DESQ_180) == 180u &&
               fx_z63_desq_ratio_numerator(FX_Z63_DESQ_200) == 200u);
    check_true("ratio numerator: out of range is zero",
               fx_z63_desq_ratio_numerator(FX_Z63_DESQ_COUNT) == 0u &&
               fx_z63_desq_ratio_numerator(UINT32_MAX) == 0u);

    for (uint32_t ratio = FX_Z63_DESQ_125; ratio <= FX_Z63_DESQ_200; ++ratio) {
        char name[48];
        snprintf(name, sizeof(name), "fit_height ratio %u",
                 (unsigned int)ratio);
        y0 = 54u;
        y1 = 630u;
        check_true(name,
                   fx_z63_desq_fit_height(&y0, &y1, ratio) == 1 &&
                   y0 == fitted[ratio - 1u][0] &&
                   y1 == fitted[ratio - 1u][1]);
        snprintf(name, sizeof(name), "fit_open_rows ratio %u",
                 (unsigned int)ratio);
        check_true(name,
                   fx_z63_desq_fit_open_rows(ratio, &y0, &y1) == 1 &&
                   y0 == open_fitted[ratio - 1u][0] &&
                   y1 == open_fitted[ratio - 1u][1]);
    }
    check_true("fit_open_rows: off/count/null rejected",
               fx_z63_desq_fit_open_rows(FX_Z63_DESQ_OFF, &y0, &y1) == 0 &&
               fx_z63_desq_fit_open_rows(FX_Z63_DESQ_COUNT, &y0, &y1) == 0 &&
               fx_z63_desq_fit_open_rows(FX_Z63_DESQ_200, NULL, &y1) == 0 &&
               fx_z63_desq_fit_open_rows(FX_Z63_DESQ_200, &y0, NULL) == 0);
    check_true("pack_selection: packs normal and open rows",
               fx_z63_desq_pack_selection(198u, 486u, 170u, 510u, &packed) == 1 &&
               packed == UINT32_C(0x7fd579e3) &&
               fx_z63_desq_pack_selection(150u, 534u, 114u, 568u, &packed) == 1 &&
               packed == UINT32_C(0x8e3985cb) &&
               fx_z63_desq_pack_selection(112u, 572u, 68u, 614u, &packed) == 1 &&
               packed == UINT32_C(0x99a28f38) &&
               fx_z63_desq_pack_selection(54u, 630u, 0u, 682u, &packed) == 1 &&
               packed == UINT32_C(0xaa809d9b));
    check_true("pack_selection: rejects malformed rows and null output",
               fx_z63_desq_pack_selection(198u, 486u, 170u, 510u, NULL) == 0 &&
               fx_z63_desq_pack_selection(197u, 486u, 170u, 510u, &packed) == 0 &&
               fx_z63_desq_pack_selection(198u, 487u, 170u, 510u, &packed) == 0 &&
               fx_z63_desq_pack_selection(198u, 486u, 169u, 510u, &packed) == 0 &&
               fx_z63_desq_pack_selection(198u, 486u, 170u, 511u, &packed) == 0 &&
               fx_z63_desq_pack_selection(52u, 630u, 0u, 682u, &packed) == 0 &&
               fx_z63_desq_pack_selection(54u, 632u, 0u, 682u, &packed) == 0 &&
               fx_z63_desq_pack_selection(54u, 630u, 0u, 684u, &packed) == 0 &&
               fx_z63_desq_pack_selection(486u, 198u, 0u, 682u, &packed) == 0);

    y0 = 54u;
    y1 = 630u;
    check_true("fit_height: off/count rejected and rows preserved",
               fx_z63_desq_fit_height(&y0, &y1, FX_Z63_DESQ_OFF) == 0 &&
               y0 == 54u && y1 == 630u &&
               fx_z63_desq_fit_height(&y0, &y1, FX_Z63_DESQ_COUNT) == 0 &&
               y0 == 54u && y1 == 630u);
    check_true("fit_height: null output pointers rejected",
               fx_z63_desq_fit_height(NULL, &y1, FX_Z63_DESQ_200) == 0 &&
               y1 == 630u &&
               fx_z63_desq_fit_height(&y0, NULL, FX_Z63_DESQ_200) == 0 &&
               y0 == 54u);
    y0 = 630u;
    y1 = 54u;
    check_true("fit_height: reversed rows rejected",
               fx_z63_desq_fit_height(&y0, &y1, FX_Z63_DESQ_200) == 0 &&
               y0 == 630u && y1 == 54u);
    y0 = 54u;
    y1 = 54u;
    check_true("fit_height: empty rows rejected",
               fx_z63_desq_fit_height(&y0, &y1, FX_Z63_DESQ_200) == 0 &&
               y0 == 54u && y1 == 54u);
    y0 = 0u;
    y1 = 1u;
    check_true("fit_height: 1-row window rejected",
               fx_z63_desq_fit_height(&y0, &y1, FX_Z63_DESQ_200) == 0 &&
               y0 == 0u && y1 == 1u);
    y0 = 54u;
    y1 = 56u;
    check_true("fit_height: 2-row window next>=height rejected",
               fx_z63_desq_fit_height(&y0, &y1, FX_Z63_DESQ_125) == 0 &&
               y0 == 54u && y1 == 56u);
    y0 = 54u;
    y1 = 62u;
    check_true("fit_height: even half tie stays even",
               fx_z63_desq_fit_height(&y0, &y1, FX_Z63_DESQ_160) == 1 &&
               y0 == 56u && y1 == 60u);
    y0 = 54u;
    y1 = 78u;
    check_true("fit_height: odd half tie rounds to even",
               fx_z63_desq_fit_height(&y0, &y1, FX_Z63_DESQ_160) == 1 &&
               y0 == 58u && y1 == 74u);

    check_true("map_y: anchors endpoints and midpoint",
               fx_z63_desq_map_y(198u, 198u, 486u, 54u, 630u) == 54u &&
               fx_z63_desq_map_y(342u, 198u, 486u, 54u, 630u) == 342u &&
               fx_z63_desq_map_y(486u, 198u, 486u, 54u, 630u) == 629u);
    check_true("map_y: clamps outside shown range",
               fx_z63_desq_map_y(0u, 198u, 486u, 54u, 630u) == 54u &&
               fx_z63_desq_map_y(65535u, 198u, 486u, 54u, 630u) == 629u);
    check_true("map_y: invalid ranges return original row",
               fx_z63_desq_map_y(342u, 198u, 198u, 54u, 630u) == 342u &&
               fx_z63_desq_map_y(342u, 486u, 198u, 630u, 54u) == 342u &&
               fx_z63_desq_map_y(342u, 198u, 486u, 54u, 54u) == 342u);
    check_true("map_y: half rounds away from zero",
               fx_z63_desq_map_y(3u, 2u, 4u, 2u, 5u) == 4u);

    check_true("scale_height: doubles and rounds half away",
               fx_z63_desq_scale_height(100u, 288u, 576u) == 200u &&
               fx_z63_desq_scale_height(5u, 4u, 6u) == 8u);
    check_true("scale_height: clamps minimum to 2",
               fx_z63_desq_scale_height(1u, 288u, 576u) == 2u &&
               fx_z63_desq_scale_height(1u, 500u, 100u) == 2u);
    check_true("scale_height: zero inputs return original height",
               fx_z63_desq_scale_height(0u, 288u, 576u) == 0u &&
               fx_z63_desq_scale_height(100u, 0u, 576u) == 100u &&
               fx_z63_desq_scale_height(100u, 288u, 0u) == 100u);

    rect.x0 = 0u;
    rect.y0 = 54u;
    rect.x1 = 1024u;
    rect.y1 = 630u;
    check_true("window_in_scope: accepts exact movie rect",
               fx_z63_desq_window_in_scope(0u, 1u, &rect) == 1);
    check_true("window_in_scope: rejects other output/class/null",
               fx_z63_desq_window_in_scope(1u, 1u, &rect) == 0 &&
               fx_z63_desq_window_in_scope(UINT64_C(0x100000000), 1u, &rect) == 0 &&
               fx_z63_desq_window_in_scope(0u, 0u, &rect) == 0 &&
               fx_z63_desq_window_in_scope(0u, 2u, &rect) == 0 &&
               fx_z63_desq_window_in_scope(0u, 1u, NULL) == 0);
    bad = rect;
    bad.x0 = 1u;
    check_true("window_in_scope: rejects x0 mutation",
               fx_z63_desq_window_in_scope(0u, 1u, &bad) == 0);
    bad = rect;
    bad.x1 = 1023u;
    check_true("window_in_scope: rejects x1 mutation",
               fx_z63_desq_window_in_scope(0u, 1u, &bad) == 0);
    bad = rect;
    bad.y0 = 0u;
    check_true("window_in_scope: rejects y0 mutation",
               fx_z63_desq_window_in_scope(0u, 1u, &bad) == 0);
    bad = rect;
    bad.y1 = 682u;
    check_true("window_in_scope: rejects y1 mutation",
               fx_z63_desq_window_in_scope(0u, 1u, &bad) == 0);

    rect.x0 = 0u;
    rect.y0 = 54u;
    rect.x1 = 1024u;
    rect.y1 = 630u;
    rows = 0u;
    action = fx_z63_desq_window_policy(0u, 1u, &rect, FX_Z63_DESQ_200, &rows);
    fitted_rows = ((uint64_t)native_pack << 32) | shown_pack;
    check_true("window_policy: apply fits rect and packs native/shown",
               action == FX_Z63_DESQ_WINDOW_APPLY && rows == fitted_rows &&
               rect.x0 == 0u && rect.y0 == 198u &&
               rect.x1 == 1024u && rect.y1 == 486u);

    rect.x0 = 0u;
    rect.y0 = 54u;
    rect.x1 = 1024u;
    rect.y1 = 630u;
    rows = 0u;
    action = fx_z63_desq_window_policy(0u, 1u, &rect, FX_Z63_DESQ_OFF, &rows);
    check_true("window_policy: off applies stock mapping unchanged",
               action == FX_Z63_DESQ_WINDOW_APPLY &&
               rows == (((uint64_t)native_pack << 32) | native_pack) &&
               rect.y0 == 54u && rect.y1 == 630u);

    rect.x0 = 0u;
    rect.y0 = 54u;
    rect.x1 = 1024u;
    rect.y1 = 630u;
    rows = 0u;
    action = fx_z63_desq_window_policy(0u, 1u, &rect, FX_Z63_DESQ_COUNT, &rows);
    check_true("window_policy: invalid ratio normalizes to off",
               action == FX_Z63_DESQ_WINDOW_APPLY &&
               rows == (((uint64_t)native_pack << 32) | native_pack) &&
               rect.y0 == 54u && rect.y1 == 630u);

    rect.x0 = 0u;
    rect.y0 = 0u;
    rect.x1 = 1024u;
    rect.y1 = 682u;
    rows = 123u;
    action = fx_z63_desq_window_policy(0u, 1u, &rect, FX_Z63_DESQ_200, &rows);
    check_true("window_policy: LCD photo rect clears mapping unchanged",
               action == FX_Z63_DESQ_WINDOW_CLEAR && rows == 0u &&
               rect.y0 == 0u && rect.y1 == 682u);

    rect.x0 = 0u;
    rect.y0 = 54u;
    rect.x1 = 1024u;
    rect.y1 = 630u;
    rows = 123u;
    action = fx_z63_desq_window_policy(1u, 1u, &rect, FX_Z63_DESQ_200, &rows);
    check_true("window_policy: non-LCD output ignores without touching state",
               action == FX_Z63_DESQ_WINDOW_IGNORE && rows == 123u &&
               rect.y0 == 54u && rect.y1 == 630u);
    rect.x0 = 0u;
    rect.y0 = 54u;
    rect.x1 = 1024u;
    rect.y1 = 630u;
    rows = 123u;
    action = fx_z63_desq_window_policy(0u, 1u, &rect, FX_Z63_DESQ_200, NULL);
    check_true("window_policy: LCD without output buffer clears",
               action == FX_Z63_DESQ_WINDOW_CLEAR &&
               rect.y0 == 54u && rect.y1 == 630u);
    action = fx_z63_desq_window_policy(0u, 1u, NULL, FX_Z63_DESQ_200, &rows);
    check_true("window_policy: LCD null rect clears",
               action == FX_Z63_DESQ_WINDOW_CLEAR && rows == 0u);

    check_true("active_mapping: unpacks fitted rows",
               fx_z63_desq_active_mapping(FX_Z63_DESQ_200, fitted_rows,
                                          &ny0, &ny1, &sy0, &sy1) == 1 &&
               ny0 == 54u && ny1 == 630u && sy0 == 198u && sy1 == 486u);
    check_true("active_mapping: rejects off/count ratios",
               fx_z63_desq_active_mapping(FX_Z63_DESQ_OFF, fitted_rows,
                                          &ny0, &ny1, &sy0, &sy1) == 0 &&
               fx_z63_desq_active_mapping(FX_Z63_DESQ_COUNT, fitted_rows,
                                          &ny0, &ny1, &sy0, &sy1) == 0);
    check_true("active_mapping: rejects empty and unfitted rows",
               fx_z63_desq_active_mapping(FX_Z63_DESQ_200, 0u,
                                          &ny0, &ny1, &sy0, &sy1) == 0 &&
               fx_z63_desq_active_mapping(
                   FX_Z63_DESQ_200,
                   ((uint64_t)native_pack << 32) | native_pack,
                   &ny0, &ny1, &sy0, &sy1) == 0);
    check_true("active_mapping: rejects reversed row ranges",
               fx_z63_desq_active_mapping(
                   FX_Z63_DESQ_200,
                   ((uint64_t)native_pack << 32) | reversed_pack,
                   &ny0, &ny1, &sy0, &sy1) == 0 &&
               fx_z63_desq_active_mapping(
                   FX_Z63_DESQ_200,
                   ((uint64_t)reversed_pack << 32) | shown_pack,
                   &ny0, &ny1, &sy0, &sy1) == 0);
    check_true("active_mapping: rejects null outputs",
               fx_z63_desq_active_mapping(FX_Z63_DESQ_200, fitted_rows,
                                          NULL, &ny1, &sy0, &sy1) == 0 &&
               fx_z63_desq_active_mapping(FX_Z63_DESQ_200, fitted_rows,
                                          &ny0, NULL, &sy0, &sy1) == 0 &&
               fx_z63_desq_active_mapping(FX_Z63_DESQ_200, fitted_rows,
                                          &ny0, &ny1, NULL, &sy1) == 0 &&
               fx_z63_desq_active_mapping(FX_Z63_DESQ_200, fitted_rows,
                                          &ny0, &ny1, &sy0, NULL) == 0);

    check_true("adjust_lit_points: matches fixture geometry",
               fx_z63_desq_adjust_lit_points(lit, 2u, 2, 198u, 486u) == 1 &&
               lit[0].x0 == 100 && lit[0].y0 == 51 &&
               lit[0].x1 == 200 && lit[0].y1 == 100 &&
               lit[1].x0 == 300 && lit[1].y0 == 101 &&
               lit[1].x1 == 400 && lit[1].y1 == 150);
    check_true("adjust_lit_points: skips stock height gap",
               fx_z63_desq_adjust_lit_points(&unchanged, 1u, 2, 54u, 630u) == 0 &&
               unchanged.y0 == 100 && unchanged.y1 == 200);
    check_true("adjust_lit_points: skips gap 8",
               fx_z63_desq_adjust_lit_points(&edge, 1u, 2, 0u, 568u) == 0 &&
               edge.y0 == 100 && edge.y1 == 200);
    check_true("adjust_lit_points: applies gap 10",
               fx_z63_desq_adjust_lit_points(&applies, 1u, 2, 0u, 566u) == 1 &&
               applies.y0 == 98 && applies.y1 == 197);
    for (int i = 0; i < 301; ++i) {
        many[i].x0 = 0;
        many[i].y0 = 100;
        many[i].x1 = 10;
        many[i].y1 = 200;
    }
    check_true("adjust_lit_points: clamps count to 299",
               fx_z63_desq_adjust_lit_points(many, 301u, 2, 198u, 486u) == 1 &&
               many[0].y0 == 51 && many[298].y0 == 51 &&
               many[299].y0 == 100 && many[300].y0 == 100);
    check_true("adjust_lit_points: rejects null/zero/reversed window",
               fx_z63_desq_adjust_lit_points(NULL, 1u, 2, 198u, 486u) == 0 &&
               fx_z63_desq_adjust_lit_points(many, 0u, 2, 198u, 486u) == 0 &&
               fx_z63_desq_adjust_lit_points(many, 1u, 2, 486u, 198u) == 0);
    check_true("adjust_lit_points: negative inset truncates toward zero",
               fx_z63_desq_adjust_lit_points(&negative, 1u, -4, 198u, 486u) == 1 &&
               negative.y0 == 50 && negative.y1 == 101);

    check_true("mask_delta: unchanged off returns zero",
               fx_z63_desq_mask_delta(FX_Z63_DESQ_OFF, &seen) == 0u &&
               seen == FX_Z63_DESQ_OFF);
    check_u32("mask_delta: change returns nudge bits",
              fx_z63_desq_mask_delta(FX_Z63_DESQ_200, &seen),
              FX_Z63_DESQ_MASK_CHANGE_BITS);
    check_true("mask_delta: stores ratio and suppresses repeat",
               seen == FX_Z63_DESQ_200 &&
               fx_z63_desq_mask_delta(FX_Z63_DESQ_200, &seen) == 0u);
    check_true("mask_delta: off change detected",
               fx_z63_desq_mask_delta(FX_Z63_DESQ_OFF, &seen) ==
                   FX_Z63_DESQ_MASK_CHANGE_BITS &&
               seen == FX_Z63_DESQ_OFF &&
               fx_z63_desq_mask_delta(FX_Z63_DESQ_OFF, &seen) == 0u);
    seen = FX_Z63_DESQ_200;
    check_true("mask_delta: invalid ratio normalizes to off",
               fx_z63_desq_mask_delta(FX_Z63_DESQ_COUNT + 5u, &seen) ==
                   FX_Z63_DESQ_MASK_CHANGE_BITS &&
               seen == FX_Z63_DESQ_OFF &&
               fx_z63_desq_mask_delta(FX_Z63_DESQ_200, NULL) == 0u);

    printf("SUMMARY %d/%d passed\n", total - failed, total);
    return failed == 0 ? 0 : 1;
}
