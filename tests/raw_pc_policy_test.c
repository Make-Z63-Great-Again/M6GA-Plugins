#include "raw_pc_policy.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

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

static void check_u64(const char *name, uint64_t actual, uint64_t expected)
{
    ++total;
    if (actual == expected) {
        printf("PASS %s\n", name);
        return;
    }
    ++failed;
    printf("FAIL %s: got 0x%llx, want 0x%llx\n", name,
           (unsigned long long)actual, (unsigned long long)expected);
}

static void check_i32(const char *name, int32_t actual, int32_t expected)
{
    ++total;
    if (actual == expected) {
        printf("PASS %s\n", name);
        return;
    }
    ++failed;
    printf("FAIL %s: got %d, want %d\n", name, (int)actual, (int)expected);
}

static void check_uptr(const char *name, uintptr_t actual, uintptr_t expected)
{
    ++total;
    if (actual == expected) {
        printf("PASS %s\n", name);
        return;
    }
    ++failed;
    printf("FAIL %s: got 0x%llx, want 0x%llx\n", name,
           (unsigned long long)actual, (unsigned long long)expected);
}

static raw_pc_strip_t valid_strip(void)
{
    raw_pc_strip_t strip;
    strip.format0 = RAW_PC_STRIP_FORMAT0;
    strip.format1 = RAW_PC_STRIP_FORMAT1;
    strip.dims = RAW_PC_MAX_WIDTH | (RAW_PC_MAX_HEIGHT << 16);
    strip.bytes = UINT32_C(9186816);
    strip.payload = UINT64_C(0x200000);
    strip.payload_window_ok = 1;
    return strip;
}

static raw_pc_id_list_t raw_ids(void)
{
    raw_pc_id_list_t ids;
    memset(&ids, 0, sizeof(ids));
    ids.groups = 1u;
    ids.counts[0] = 2u;
    ids.ids[0][0] = 0x1000u;
    ids.ids[0][1] = 0x1002u;
    return ids;
}

static raw_pc_frame_view_t valid_view(void)
{
    raw_pc_frame_view_t view;
    memset(&view, 0, sizeof(view));
    view.links_ok = 1;
    view.strip_ok = 1;
    view.strip_reason = RAW_PC_REFUSE_OK;
    view.meta_kind = RAW_PC_FRAME_KIND;
    view.meta_mode = RAW_PC_FRAME_MODE_JPEG;
    view.meta_write = 0u;
    view.request_sequence = 42u;
    view.meta_sequence = 42u;
    return view;
}

static raw_pc_admit_input_t valid_input(void)
{
    raw_pc_admit_input_t input;
    input.control_on = 1;
    input.release = RAW_PC_C15;
    input.quality = RAW_PC_TYPE_RAWJPEG;
    input.compression = RAW_PC_COMP_HE_STAR;
    return input;
}

static void test_constants(void)
{
    check_true("constants: feature id",
               strcmp(RAW_PC_FEATURE_ID, "raw_precapture") == 0);
    check_true("constants: setting keys",
               RAW_PC_KEY_RELEASE == UINT32_C(0x2026) &&
               RAW_PC_KEY_HDR == UINT32_C(0x2100) &&
               RAW_PC_KEY_RAW_LOSSLESS == UINT32_C(0x208c) &&
               RAW_PC_KEY_QUALITY == UINT32_C(0x06000502) &&
               RAW_PC_KEY_COMPRESSION == UINT32_C(0x06000507) &&
               RAW_PC_KEY_JPEG_TIER == UINT32_C(0x06000503) &&
               RAW_PC_KEY_STAR == UINT32_C(0x06000504) &&
               RAW_PC_KEY_EFF_QUALITY == UINT32_C(0x2403));
    check_true("constants: release modes",
               RAW_PC_C30 == 3u && RAW_PC_C120 == 4u &&
               RAW_PC_C60 == 5u && RAW_PC_C15 == 6u);
    check_true("constants: quality and frame modes",
               RAW_PC_TYPE_RAWJPEG == 0u && RAW_PC_TYPE_RAW == 1u &&
               RAW_PC_TYPE_JPEG == 3u &&
               RAW_PC_FRAME_MODE_RAWJPEG == 0u &&
               RAW_PC_FRAME_MODE_RAW == 1u &&
               RAW_PC_FRAME_MODE_JPEG == 3u &&
               RAW_PC_COMBO_JPEG == 3u && RAW_PC_FRAME_KIND == 3u);
    check_true("constants: compression and display",
               RAW_PC_COMP_HE_STAR == 3u && RAW_PC_COMP_HE == 4u &&
               RAW_PC_EFF_RAW == 3u && RAW_PC_EFF_JPEG_BASE == 5u &&
               RAW_PC_JPEG_TIER_MAX == 2u && RAW_PC_STAR_MAX == 1u &&
               RAW_PC_BATCH_SCAN == 8u &&
               RAW_PC_DISPLAY_NONE == UINT32_MAX);
    check_true("constants: geometry",
               RAW_PC_MAX_WIDTH == 6064u && RAW_PC_MAX_HEIGHT == 4040u &&
               RAW_PC_HE_MAX_BYTES == UINT32_C(9186960) &&
               RAW_PC_STRIP_FORMAT0 == 3u &&
               RAW_PC_STRIP_FORMAT1 == 5u &&
               RAW_PC_PAYLOAD_ALIGN == 512u &&
               RAW_PC_PREVIEW_TYPE == 1u);
    check_true("constants: refusal codes",
               RAW_PC_REFUSE_OK == 0u && RAW_PC_REFUSE_FRAME == 1u &&
               RAW_PC_REFUSE_STRIP_ADDRESS == 2u &&
               RAW_PC_REFUSE_STRIP_FORMAT == 3u &&
               RAW_PC_REFUSE_STRIP_DIMS == 4u &&
               RAW_PC_REFUSE_STRIP_LENGTH == 5u &&
               RAW_PC_REFUSE_STRIP_PAYLOAD == 6u);
    check_true("constants: id table and ring slots",
               RAW_PC_ID_GROUPS_MAX == 4u &&
               RAW_PC_IDS_PER_GROUP_MAX == 2u &&
               RAW_PC_RAW_ID_NIBBLE == 2u &&
               RAW_PC_RING_SLOTS == 8u);
}

static void test_ring(void)
{
    raw_pc_ring_t ring;
    uint32_t i;

    memset(&ring, 0x7f, sizeof(ring));
    raw_pc_ring_init(&ring);
    check_true("ring init: clears counters and pins",
               ring.used == 0u && ring.rejected == 0u &&
               ring.admitted == 0u && ring.kept == 0u &&
               ring.published == 0u && ring.refused == 0u &&
               ring.last_refused == 0u &&
               ring.pins[0].strip == 0u && ring.pins[7].tag == 0u);
    raw_pc_ring_init(0);

    check_true("ring pin: null ring invalid",
               raw_pc_ring_pin(0, 0x1000u, 1u) == RAW_PC_RING_INVALID);
    check_true("ring pin: zero strip invalid",
               raw_pc_ring_pin(&ring, 0u, 1u) == RAW_PC_RING_INVALID &&
               ring.used == 0u && ring.rejected == 0u);
    check_true("ring holds: null or zero is false",
               raw_pc_ring_holds(0, 0x1000u) == 0 &&
               raw_pc_ring_holds(&ring, 0u) == 0);

    check_true("ring pin: first strip admitted",
               raw_pc_ring_pin(&ring, 0x1000u, 7u) == RAW_PC_RING_OK &&
               ring.used == 1u && ring.pins[0].strip == 0x1000u &&
               ring.pins[0].tag == 7u &&
               raw_pc_ring_holds(&ring, 0x1000u) == 1);
    check_true("ring pin: duplicate is a no-op",
               raw_pc_ring_pin(&ring, 0x1000u, 8u) ==
                   RAW_PC_RING_DUPLICATE &&
               ring.used == 1u && ring.pins[0].tag == 7u);

    for (i = 1u; i < RAW_PC_RING_SLOTS; ++i) {
        char name[64];
        snprintf(name, sizeof(name), "ring pin: slot %u fills", i);
        check_true(name,
                   raw_pc_ring_pin(&ring, 0x1000u + i, i) ==
                       RAW_PC_RING_OK);
    }
    check_true("ring pin: ledger full",
               ring.used == RAW_PC_RING_SLOTS &&
               raw_pc_ring_pin(&ring, 0x2000u, 99u) == RAW_PC_RING_FULL &&
               ring.rejected == 1u &&
               ring.used == RAW_PC_RING_SLOTS &&
               !raw_pc_ring_holds(&ring, 0x2000u));

    check_uptr("ring unpin: returns strip",
               raw_pc_ring_unpin(&ring, 0x1000u), 0x1000u);
    check_true("ring unpin: releases slot exactly once",
               ring.used == RAW_PC_RING_SLOTS - 1u &&
               !raw_pc_ring_holds(&ring, 0x1000u) &&
               raw_pc_ring_unpin(&ring, 0x1000u) == 0u &&
               ring.used == RAW_PC_RING_SLOTS - 1u);
    check_true("ring unpin: null or zero harmless",
               raw_pc_ring_unpin(0, 0x1000u) == 0u &&
               raw_pc_ring_unpin(&ring, 0u) == 0u);
    check_true("ring pin: freed slot reused",
               raw_pc_ring_pin(&ring, 0x2000u, 99u) == RAW_PC_RING_OK &&
               ring.used == RAW_PC_RING_SLOTS &&
               raw_pc_ring_holds(&ring, 0x2000u) == 1);

    raw_pc_ring_init(&ring);
    ring.admitted = UINT32_MAX;
    ring.kept = UINT32_MAX;
    ring.published = UINT32_MAX;
    ring.refused = UINT32_MAX;
    raw_pc_ring_note_admitted(&ring);
    raw_pc_ring_note_kept(&ring);
    raw_pc_ring_note_published(&ring);
    raw_pc_ring_note_refused(&ring, RAW_PC_REFUSE_STRIP_LENGTH);
    check_true("ring counters: saturate and keep last reason",
               ring.admitted == UINT32_MAX && ring.kept == UINT32_MAX &&
               ring.published == UINT32_MAX && ring.refused == UINT32_MAX &&
               ring.last_refused == RAW_PC_REFUSE_STRIP_LENGTH);
    raw_pc_ring_init(&ring);
    raw_pc_ring_note_admitted(&ring);
    raw_pc_ring_note_kept(&ring);
    raw_pc_ring_note_published(&ring);
    raw_pc_ring_note_refused(&ring, RAW_PC_REFUSE_FRAME);
    check_true("ring counters: increment from zero",
               ring.admitted == 1u && ring.kept == 1u &&
               ring.published == 1u && ring.refused == 1u &&
               ring.last_refused == RAW_PC_REFUSE_FRAME);
    raw_pc_ring_note_admitted(0);
    raw_pc_ring_note_kept(0);
    raw_pc_ring_note_published(0);
    raw_pc_ring_note_refused(0, 1u);
}

static void test_selection_and_hsfc(void)
{
    raw_pc_quality_shadow_t shadow;
    raw_pc_ring_t ring;
    raw_pc_strip_t strip;
    raw_pc_admit_input_t input;
    raw_pc_frame_view_t view;
    raw_pc_admit_decision_t decision;
    uintptr_t slot;
    uint32_t i;

    check_true("release in hsfc: 3..6",
               raw_pc_release_in_hsfc(3u) &&
               raw_pc_release_in_hsfc(4u) &&
               raw_pc_release_in_hsfc(5u) &&
               raw_pc_release_in_hsfc(6u));
    check_true("release in hsfc: outside window",
               !raw_pc_release_in_hsfc(0u) &&
               !raw_pc_release_in_hsfc(2u) &&
               !raw_pc_release_in_hsfc(7u) &&
               !raw_pc_release_in_hsfc(UINT32_MAX));
    check_true("he release: HE* and HE only",
               raw_pc_he_release(3u, 3u) && raw_pc_he_release(4u, 4u) &&
               raw_pc_he_release(5u, 3u) && raw_pc_he_release(6u, 4u) &&
               !raw_pc_he_release(6u, 2u) && !raw_pc_he_release(6u, 0u) &&
               !raw_pc_he_release(2u, 4u) && !raw_pc_he_release(7u, 3u));

    for (uint32_t release = 0u; release <= 7u; ++release) {
        for (uint32_t quality = 0u; quality <= 3u; ++quality) {
            for (uint32_t compression = 0u; compression <= 5u;
                 ++compression) {
                uint32_t mode = 77u;
                int expected =
                    (release >= 3u && release <= 6u) &&
                    (compression == 3u || compression == 4u) &&
                    (quality == 0u || quality == 1u);
                int selected = raw_pc_selection(release, quality, compression,
                                                &mode);
                char name[96];
                snprintf(name, sizeof(name),
                         "selection r%u q%u c%u", release, quality,
                         compression);
                check_true(name,
                           selected == expected &&
                           (expected ? mode == quality
                                     : selected == 0 && mode == 77u));
            }
        }
    }
    check_true("selection: null output rejected",
               raw_pc_selection(6u, 0u, 4u, 0) == 0);

    check_u32("stock hsfc: C15 hdr raw",
              raw_pc_stock_hsfc(1u, 0u, 6u), 1u);
    check_u32("stock hsfc: C60 dx",
              raw_pc_stock_hsfc(1u, 0u, 5u), 1u);
    check_u32("stock hsfc: hdr off",
              raw_pc_stock_hsfc(0u, 0u, 6u), 0u);
    check_u32("stock hsfc: raw lossless",
              raw_pc_stock_hsfc(1u, 1u, 6u), 0u);
    check_u32("stock hsfc: release outside",
              raw_pc_stock_hsfc(1u, 0u, 2u), 0u);
    check_u32("port hsfc: opens HE release",
              raw_pc_hsfc(1u, 1, 6u, 4u), 0u);
    check_u32("port hsfc: opens C60 HE*",
              raw_pc_hsfc(1u, 1, 5u, 3u), 0u);
    check_u32("port hsfc: control off keeps stock",
              raw_pc_hsfc(1u, 0, 6u, 4u), 1u);
    check_u32("port hsfc: lossless keeps stock",
              raw_pc_hsfc(1u, 1, 6u, 2u), 1u);
    check_u32("port hsfc: release outside keeps stock",
              raw_pc_hsfc(1u, 1, 2u, 4u), 1u);

    check_u32("combo: hsfc forces 3 from 0",
              raw_pc_combo(1u, 0u), RAW_PC_COMBO_JPEG);
    check_u32("combo: hsfc forces 3 from 1",
              raw_pc_combo(1u, 1u), RAW_PC_COMBO_JPEG);
    check_u32("combo: hsfc forces 3 from 2",
              raw_pc_combo(1u, 2u), RAW_PC_COMBO_JPEG);
    check_u32("combo: hsfc forces 3 from 3",
              raw_pc_combo(1u, 3u), RAW_PC_COMBO_JPEG);
    check_u32("combo: no hsfc passes 0",
              raw_pc_combo(0u, 0u), 0u);
    check_u32("combo: no hsfc passes 1",
              raw_pc_combo(0u, 1u), 1u);
    check_u32("combo: no hsfc passes arbitrary",
              raw_pc_combo(0u, 9u), 9u);

    check_true("exit restore: inside 3..6 needs none",
               raw_pc_exit_restore_needed(3u, 0u) == 0 &&
               raw_pc_exit_restore_needed(4u, 1u) == 0 &&
               raw_pc_exit_restore_needed(5u, 0u) == 0 &&
               raw_pc_exit_restore_needed(6u, 1u) == 0);
    check_true("exit restore: outside RAW needs restore",
               raw_pc_exit_restore_needed(0u, 0u) == 1 &&
               raw_pc_exit_restore_needed(2u, 1u) == 1 &&
               raw_pc_exit_restore_needed(7u, 0u) == 1);
    check_true("exit restore: outside JPEG-only needs none",
               raw_pc_exit_restore_needed(1u, 3u) == 0 &&
               raw_pc_exit_restore_needed(7u, 3u) == 0);

    shadow.type = RAW_PC_TYPE_RAWJPEG;
    shadow.compression = RAW_PC_COMP_HE_STAR;
    shadow.jpeg_tier = 0u;
    shadow.star = 0u;
    check_true("combo enabled: C15 HE* RAW+JPEG tier 0 plain",
               raw_pc_combo_enabled(6u, &shadow, 1) == 1);
    shadow.compression = RAW_PC_COMP_HE;
    shadow.jpeg_tier = 2u;
    shadow.star = 1u;
    check_true("combo enabled: C15 HE RAW+JPEG tier 2 star",
               raw_pc_combo_enabled(6u, &shadow, 1) == 1);
    check_true("combo enabled: C30/C60/C120 accepted",
               raw_pc_combo_enabled(3u, &shadow, 1) == 1 &&
               raw_pc_combo_enabled(4u, &shadow, 1) == 1 &&
               raw_pc_combo_enabled(5u, &shadow, 1) == 1);
    check_true("combo enabled: control off rejected",
               raw_pc_combo_enabled(6u, &shadow, 0) == 0);
    check_true("combo enabled: null shadow rejected",
               raw_pc_combo_enabled(6u, 0, 1) == 0);
    shadow.type = RAW_PC_TYPE_RAW;
    check_true("combo enabled: RAW type rejected",
               raw_pc_combo_enabled(6u, &shadow, 1) == 0);
    shadow.type = RAW_PC_TYPE_JPEG;
    check_true("combo enabled: JPEG type rejected",
               raw_pc_combo_enabled(6u, &shadow, 1) == 0);
    shadow.type = RAW_PC_TYPE_RAWJPEG;
    shadow.compression = 2u;
    check_true("combo enabled: non-HE compression rejected",
               raw_pc_combo_enabled(6u, &shadow, 1) == 0);
    shadow.compression = RAW_PC_COMP_HE;
    shadow.jpeg_tier = 3u;
    check_true("combo enabled: tier 3 rejected",
               raw_pc_combo_enabled(6u, &shadow, 1) == 0);
    shadow.jpeg_tier = 0u;
    shadow.star = 2u;
    check_true("combo enabled: star 2 rejected",
               raw_pc_combo_enabled(6u, &shadow, 1) == 0);
    shadow.star = 0u;
    check_true("combo enabled: release outside rejected",
               raw_pc_combo_enabled(2u, &shadow, 1) == 0 &&
               raw_pc_combo_enabled(7u, &shadow, 1) == 0);

    check_u32("display: RAW is 3",
              raw_pc_display_quality(6u, RAW_PC_TYPE_RAW, 4u, 0u, 1), 3u);
    check_u32("display: RAW+JPEG tier 0",
              raw_pc_display_quality(6u, RAW_PC_TYPE_RAWJPEG, 4u, 0u, 1), 0u);
    check_u32("display: RAW+JPEG tier 1",
              raw_pc_display_quality(6u, RAW_PC_TYPE_RAWJPEG, 4u, 1u, 1), 1u);
    check_u32("display: RAW+JPEG tier 2",
              raw_pc_display_quality(6u, RAW_PC_TYPE_RAWJPEG, 4u, 2u, 1), 2u);
    check_u32("display: JPEG tier 0",
              raw_pc_display_quality(6u, RAW_PC_TYPE_JPEG, 3u, 0u, 1), 5u);
    check_u32("display: JPEG tier 1",
              raw_pc_display_quality(6u, RAW_PC_TYPE_JPEG, 3u, 1u, 1), 6u);
    check_u32("display: JPEG tier 2",
              raw_pc_display_quality(6u, RAW_PC_TYPE_JPEG, 3u, 2u, 1), 7u);
    check_u32("display: type 2 invalid",
              raw_pc_display_quality(6u, 2u, 4u, 0u, 1),
              RAW_PC_DISPLAY_NONE);
    check_u32("display: tier 3 invalid",
              raw_pc_display_quality(6u, 0u, 4u, 3u, 1),
              RAW_PC_DISPLAY_NONE);
    check_u32("display: control off invalid",
              raw_pc_display_quality(6u, 1u, 4u, 0u, 0),
              RAW_PC_DISPLAY_NONE);
    check_u32("display: compression off invalid",
              raw_pc_display_quality(6u, 1u, 2u, 0u, 1),
              RAW_PC_DISPLAY_NONE);
    check_u32("display: release outside invalid",
              raw_pc_display_quality(2u, 1u, 4u, 0u, 1),
              RAW_PC_DISPLAY_NONE);

    check_u32("quality read: 0x2403 display valid",
              raw_pc_quality_read(RAW_PC_KEY_EFF_QUALITY, 5u, 2u), 2u);
    check_u32("quality read: 0x2403 display none keeps stock",
              raw_pc_quality_read(RAW_PC_KEY_EFF_QUALITY, 5u,
                                  RAW_PC_DISPLAY_NONE), 5u);
    check_u32("quality read: other key untouched",
              raw_pc_quality_read(0x2404u, 0x77u, 2u), 0x77u);

    {
        const uint32_t keys[6] = {0x2400u, 0x2401u, 0x2402u,
                                  0x2403u, 0x2404u, 0x2405u};
        const int32_t untouched = 0x5a5a5a5a;
        int32_t values[6];
        int32_t result;

        memset(values, 0x5a, sizeof(values));
        result = raw_pc_quality_batch(0, keys, values, 6u, 2u);
        check_true("quality batch: patches 0x2403 in place",
                   result == 0 && values[3] == 2 &&
                   values[0] == untouched && values[2] == untouched &&
                   values[4] == untouched);

        memset(values, 0x5a, sizeof(values));
        result = raw_pc_quality_batch(0, keys + 1u, values, 5u, 1u);
        check_true("quality batch: i-menu shifted list patches",
                   result == 0 && values[2] == 1 &&
                   values[0] == untouched);

        memset(values, 0x5a, sizeof(values));
        result = raw_pc_quality_batch(0, keys, values, 3u, 2u);
        check_true("quality batch: short count leaves list unchanged",
                   result == 0 && values[3] == untouched);

        memset(values, 0x5a, sizeof(values));
        result = raw_pc_quality_batch(-1, keys, values, 6u, 2u);
        check_i32("quality batch: stock failure result", result, -1);
        check_true("quality batch: stock failure returned untouched",
                   values[3] == untouched);

        memset(values, 0x5a, sizeof(values));
        result = raw_pc_quality_batch(0, keys, values, 6u,
                                      RAW_PC_DISPLAY_NONE);
        check_true("quality batch: invalid display keeps stock",
                   result == 0 && values[3] == untouched);

        {
            const uint32_t late_keys[9] = {0x2400u, 0x2401u, 0x2402u,
                                           0x2404u, 0x2405u, 0x2406u,
                                           0x2407u, 0x2408u, 0x2403u};
            int32_t late_values[9];
            memset(late_values, 0x5a, sizeof(late_values));
            result = raw_pc_quality_batch(0, late_keys, late_values, 9u, 2u);
            check_true("quality batch: scans only first 8 keys",
                       result == 0 && late_values[8] == untouched);
        }
        check_true("quality batch: null keys/values harmless",
                   raw_pc_quality_batch(0, 0, values, 6u, 2u) == 0 &&
                   raw_pc_quality_batch(0, keys, 0, 6u, 2u) == 0);
    }

    {
        raw_pc_id_list_t ids = raw_ids();
        check_true("ids: raw nibble found",
                   raw_pc_has_raw(&ids) == 1);
        ids.ids[0][1] = 0x1005u;
        check_true("ids: no raw nibble",
                   raw_pc_has_raw(&ids) == 0);
        ids.groups = 2u;
        ids.counts[1] = 1u;
        ids.ids[1][0] = 0x2002u;
        check_true("ids: raw found in second group",
                   raw_pc_has_raw(&ids) == 1);
        ids.groups = 0u;
        check_true("ids: zero groups rejected", raw_pc_has_raw(&ids) == 0);
        ids.groups = 5u;
        check_true("ids: five groups rejected", raw_pc_has_raw(&ids) == 0);
        ids = raw_ids();
        ids.counts[0] = 3u;
        check_true("ids: group over 2 ids rejected",
                   raw_pc_has_raw(&ids) == 0);
        check_true("ids: null list rejected", raw_pc_has_raw(0) == 0);
    }

    check_true("frame meta: valid JPEG mode write 0",
               raw_pc_frame_meta_ok(3u, 3u, 0u) == 1);
    check_true("frame meta: wrong kind/mode/write rejected",
               raw_pc_frame_meta_ok(2u, 3u, 0u) == 0 &&
               raw_pc_frame_meta_ok(3u, 1u, 0u) == 0 &&
               raw_pc_frame_meta_ok(3u, 3u, 1u) == 0);
    check_true("sequence: nonzero matching accepted",
               raw_pc_sequence_ok(42u, 42u) == 1);
    check_true("sequence: zero or mismatch rejected",
               raw_pc_sequence_ok(0u, 0u) == 0 &&
               raw_pc_sequence_ok(1u, 2u) == 0);
    check_true("marked: requires has_raw",
               raw_pc_marked_ok(3u, 3u, 0u, 1) == 1 &&
               raw_pc_marked_ok(3u, 3u, 0u, 0) == 0);

    strip = valid_strip();
    {
        uint32_t reason = 99u;
        check_u32("strip: FX valid returns bytes",
                  raw_pc_strip_check(&strip, &reason), UINT32_C(9186816));
        check_u32("strip: FX valid clears reason",
                  reason, RAW_PC_REFUSE_OK);
    }
    strip.dims = 4000u | (2664u << 16);
    strip.bytes = UINT32_C(3995856);
    check_u32("strip: DX valid returns bytes",
              raw_pc_strip_check(&strip, 0), UINT32_C(3995856));
    strip.bytes = UINT32_C(9186816);
    {
        uint32_t reason = 0u;
        check_true("strip: stale FX length on DX rejected",
                   raw_pc_strip_check(&strip, &reason) == 0u &&
                   reason == RAW_PC_REFUSE_STRIP_LENGTH);
    }

    strip = valid_strip();
    strip.bytes = RAW_PC_HE_MAX_BYTES;
    check_u32("strip: max packed length accepted",
              raw_pc_strip_check(&strip, 0), RAW_PC_HE_MAX_BYTES);
    strip.bytes = RAW_PC_HE_MAX_BYTES - 1u;
    check_u32("strip: length just below max accepted",
              raw_pc_strip_check(&strip, 0), RAW_PC_HE_MAX_BYTES - 1u);
    strip.bytes = RAW_PC_HE_MAX_BYTES + 1u;
    {
        uint32_t reason = 0u;
        check_true("strip: over max length rejected",
                   raw_pc_strip_check(&strip, &reason) == 0u &&
                   reason == RAW_PC_REFUSE_STRIP_LENGTH);
    }
    strip = valid_strip();
    strip.bytes = 0u;
    check_true("strip: zero length rejected",
               raw_pc_strip_check(&strip, 0) == 0u);
    strip = valid_strip();
    strip.format0 = 4u;
    {
        uint32_t reason = 0u;
        check_true("strip: wrong format pair rejected",
                   raw_pc_strip_check(&strip, &reason) == 0u &&
                   reason == RAW_PC_REFUSE_STRIP_FORMAT);
    }
    strip = valid_strip();
    strip.format1 = 4u;
    check_true("strip: second format word rejected",
               raw_pc_strip_check(&strip, 0) == 0u);
    strip = valid_strip();
    strip.dims = 0u;
    {
        uint32_t reason = 0u;
        check_true("strip: zero dims rejected",
                   raw_pc_strip_check(&strip, &reason) == 0u &&
                   reason == RAW_PC_REFUSE_STRIP_DIMS);
    }
    strip = valid_strip();
    strip.dims = RAW_PC_MAX_WIDTH | (UINT32_C(4041) << 16);
    check_true("strip: height 4041 rejected",
               raw_pc_strip_check(&strip, 0) == 0u);
    strip = valid_strip();
    strip.dims = UINT32_C(6065) | (RAW_PC_MAX_HEIGHT << 16);
    check_true("strip: width 6065 rejected",
               raw_pc_strip_check(&strip, 0) == 0u);
    strip = valid_strip();
    strip.dims = UINT32_C(6065) | (UINT32_C(2000) << 16);
    check_true("strip: over-width short frame rejected",
               raw_pc_strip_check(&strip, 0) == 0u);
    strip = valid_strip();
    strip.dims = 0u | (UINT32_C(4040) << 16);
    check_true("strip: zero width rejected",
               raw_pc_strip_check(&strip, 0) == 0u);
    strip = valid_strip();
    strip.dims = RAW_PC_MAX_WIDTH;
    check_true("strip: zero height rejected",
               raw_pc_strip_check(&strip, 0) == 0u);
    strip = valid_strip();
    strip.payload = 0u;
    {
        uint32_t reason = 0u;
        check_true("strip: zero payload rejected",
                   raw_pc_strip_check(&strip, &reason) == 0u &&
                   reason == RAW_PC_REFUSE_STRIP_PAYLOAD);
    }
    strip = valid_strip();
    strip.payload = UINT64_C(0x200001);
    check_true("strip: unaligned payload rejected",
               raw_pc_strip_check(&strip, 0) == 0u);
    strip = valid_strip();
    strip.payload_window_ok = 0;
    check_true("strip: payload outside window rejected",
               raw_pc_strip_check(&strip, 0) == 0u);
    {
        uint32_t reason = 0u;
        check_true("strip: null header reports address",
                   raw_pc_strip_check(0, &reason) == 0u &&
                   reason == RAW_PC_REFUSE_STRIP_ADDRESS);
    }
    strip = valid_strip();
    strip.payload = UINT64_C(0x200200);
    check_u32("strip: 512-aligned payload at +0x200 accepted",
              raw_pc_strip_check(&strip, 0), UINT32_C(9186816));

    input = valid_input();
    view = valid_view();
    raw_pc_admit_plan(&input, &view, &decision);
    check_true("admit: RAW+JPEG selected",
               decision.admitted == 1 &&
               decision.frame_mode == RAW_PC_FRAME_MODE_RAWJPEG &&
               decision.refuse_reason == RAW_PC_REFUSE_OK);
    input.quality = RAW_PC_TYPE_RAW;
    raw_pc_admit_plan(&input, &view, &decision);
    check_true("admit: RAW selected",
               decision.admitted == 1 &&
               decision.frame_mode == RAW_PC_FRAME_MODE_RAW &&
               decision.refuse_reason == RAW_PC_REFUSE_OK);

    input = valid_input();
    input.control_on = 0;
    raw_pc_admit_plan(&input, &view, &decision);
    check_true("admit: control off no admission no refusal",
               decision.admitted == 0 &&
               decision.refuse_reason == RAW_PC_REFUSE_OK);
    input = valid_input();
    input.quality = RAW_PC_TYPE_JPEG;
    raw_pc_admit_plan(&input, &view, &decision);
    check_true("admit: JPEG selection no refusal",
               decision.admitted == 0 &&
               decision.refuse_reason == RAW_PC_REFUSE_OK);
    input = valid_input();
    input.compression = 2u;
    raw_pc_admit_plan(&input, &view, &decision);
    check_true("admit: lossless selection no refusal",
               decision.admitted == 0 &&
               decision.refuse_reason == RAW_PC_REFUSE_OK);

    view = valid_view();
    view.links_ok = 0;
    input = valid_input();
    raw_pc_admit_plan(&input, &view, &decision);
    check_true("admit: broken links refuse frame",
               decision.admitted == 0 &&
               decision.refuse_reason == RAW_PC_REFUSE_FRAME);
    view = valid_view();
    view.meta_kind = 2u;
    raw_pc_admit_plan(&input, &view, &decision);
    check_true("admit: bad meta kind refuse frame",
               decision.admitted == 0 &&
               decision.refuse_reason == RAW_PC_REFUSE_FRAME);
    view = valid_view();
    view.meta_mode = 1u;
    raw_pc_admit_plan(&input, &view, &decision);
    check_true("admit: bad meta mode refuse frame",
               decision.admitted == 0 &&
               decision.refuse_reason == RAW_PC_REFUSE_FRAME);
    view = valid_view();
    view.meta_write = 1u;
    raw_pc_admit_plan(&input, &view, &decision);
    check_true("admit: non-zero write refuse frame",
               decision.admitted == 0 &&
               decision.refuse_reason == RAW_PC_REFUSE_FRAME);
    view = valid_view();
    view.request_sequence = 0u;
    view.meta_sequence = 0u;
    raw_pc_admit_plan(&input, &view, &decision);
    check_true("admit: zero sequence refuse frame",
               decision.admitted == 0 &&
               decision.refuse_reason == RAW_PC_REFUSE_FRAME);
    view = valid_view();
    view.request_sequence = 1u;
    view.meta_sequence = 2u;
    raw_pc_admit_plan(&input, &view, &decision);
    check_true("admit: sequence mismatch refuse frame",
               decision.admitted == 0 &&
               decision.refuse_reason == RAW_PC_REFUSE_FRAME);

    view = valid_view();
    view.strip_ok = 0;
    view.strip_reason = RAW_PC_REFUSE_STRIP_DIMS;
    raw_pc_admit_plan(&input, &view, &decision);
    check_true("admit: strip dims refusal preserved",
               decision.admitted == 0 &&
               decision.refuse_reason == RAW_PC_REFUSE_STRIP_DIMS);
    view = valid_view();
    view.strip_ok = 0;
    view.strip_reason = RAW_PC_REFUSE_OK;
    raw_pc_admit_plan(&input, &view, &decision);
    check_true("admit: strip refusal without reason maps to address",
               decision.admitted == 0 &&
               decision.refuse_reason == RAW_PC_REFUSE_STRIP_ADDRESS);
    view = valid_view();
    view.links_ok = 0;
    view.strip_ok = 0;
    view.strip_reason = RAW_PC_REFUSE_STRIP_LENGTH;
    raw_pc_admit_plan(&input, &view, &decision);
    check_true("admit: frame failure wins over strip reason",
               decision.admitted == 0 &&
               decision.refuse_reason == RAW_PC_REFUSE_FRAME);

    memset(&decision, 0x7f, sizeof(decision));
    raw_pc_admit_plan(0, 0, &decision);
    check_true("admit: null inputs clear decision",
               decision.admitted == 0 &&
               decision.refuse_reason == RAW_PC_REFUSE_OK);
    raw_pc_admit_plan(&input, &view, 0);

    check_true("mark mode: override JPEG to RAW+JPEG",
               raw_pc_mark_mode_action(1, RAW_PC_FRAME_MODE_RAWJPEG,
                                       3u) ==
                   RAW_PC_MODE_TEMPORARY_OVERRIDE);
    check_true("mark mode: override JPEG to RAW",
               raw_pc_mark_mode_action(1, RAW_PC_FRAME_MODE_RAW, 3u) ==
                   RAW_PC_MODE_TEMPORARY_OVERRIDE);
    check_true("mark mode: not admitted keeps stock",
               raw_pc_mark_mode_action(0, RAW_PC_FRAME_MODE_RAW, 3u) ==
                   RAW_PC_MODE_STOCK);
    check_true("mark mode: observed non-JPEG keeps stock",
               raw_pc_mark_mode_action(1, RAW_PC_FRAME_MODE_RAW, 0u) ==
                   RAW_PC_MODE_STOCK &&
               raw_pc_mark_mode_action(1, RAW_PC_FRAME_MODE_RAW, 1u) ==
                   RAW_PC_MODE_STOCK);
    check_true("mark mode: invalid frame mode keeps stock",
               raw_pc_mark_mode_action(1, RAW_PC_FRAME_MODE_JPEG, 3u) ==
                   RAW_PC_MODE_STOCK &&
               raw_pc_mark_mode_action(1, 2u, 3u) ==
                   RAW_PC_MODE_STOCK);

    raw_pc_ring_init(&ring);
    slot = 99u;
    check_true("keep: eligible strip pinned",
               raw_pc_keep_plan(&ring, 1, 1, 1, 1, 0x1000u, 7u, &slot) ==
                   RAW_PC_KEEP_PINNED &&
               slot == 0x1000u && ring.used == 1u &&
               ring.kept == 1u && ring.pins[0].tag == 7u &&
               raw_pc_ring_holds(&ring, 0x1000u));
    check_true("keep: duplicate stays pinned and counted",
               raw_pc_keep_plan(&ring, 1, 1, 1, 1, 0x1000u, 8u, &slot) ==
                   RAW_PC_KEEP_PINNED &&
               slot == 0x1000u && ring.used == 1u &&
               ring.kept == 2u && ring.pins[0].tag == 7u);

    slot = 99u;
    check_true("keep: ineligible falls back to stock free",
               raw_pc_keep_plan(&ring, 0, 1, 1, 1, 0x1000u, 7u, &slot) ==
                   RAW_PC_KEEP_STOCK_FREE &&
               raw_pc_keep_plan(&ring, 1, 0, 1, 1, 0x1000u, 7u, &slot) ==
                   RAW_PC_KEEP_STOCK_FREE &&
               raw_pc_keep_plan(&ring, 1, 1, 0, 1, 0x1000u, 7u, &slot) ==
                   RAW_PC_KEEP_STOCK_FREE &&
               raw_pc_keep_plan(&ring, 1, 1, 1, 0, 0x1000u, 7u, &slot) ==
                   RAW_PC_KEEP_STOCK_FREE &&
               slot == 99u && ring.kept == 2u);
    check_true("keep: null ring or slot falls back",
               raw_pc_keep_plan(0, 1, 1, 1, 1, 0x1000u, 7u, &slot) ==
                   RAW_PC_KEEP_STOCK_FREE &&
               raw_pc_keep_plan(&ring, 1, 1, 1, 1, 0x1000u, 7u, 0) ==
                   RAW_PC_KEEP_STOCK_FREE &&
               slot == 99u);
    check_true("keep: zero strip does not touch rejected",
               raw_pc_keep_plan(&ring, 1, 1, 1, 1, 0u, 7u, &slot) ==
                   RAW_PC_KEEP_STOCK_FREE &&
               ring.used == 1u && ring.rejected == 0u);

    raw_pc_ring_init(&ring);
    for (i = 0u; i < RAW_PC_RING_SLOTS; ++i)
        check_true("keep: fill ring for degradation",
                   raw_pc_ring_pin(&ring, 0x9000u + i, i) ==
                       RAW_PC_RING_OK);
    slot = 99u;
    check_true("keep: full ledger degrades to stock free",
               raw_pc_keep_plan(&ring, 1, 1, 1, 1, 0x1000u, 7u, &slot) ==
                   RAW_PC_KEEP_STOCK_FREE &&
               slot == 99u && ring.rejected == 1u && ring.kept == 0u &&
               !raw_pc_ring_holds(&ring, 0x1000u));

    check_true("restore: pinned strip needed when field empty",
               raw_pc_restore_needed(0x1000u, 1, 0u) == 1);
    check_true("restore: not needed without slot/marked/empty",
               raw_pc_restore_needed(0u, 1, 0u) == 0 &&
               raw_pc_restore_needed(0x1000u, 0, 0u) == 0 &&
               raw_pc_restore_needed(0x1000u, 1, 0x1000u) == 0);

    raw_pc_ring_init(&ring);
    check_true("fill: pins current strip",
               raw_pc_ring_pin(&ring, 0x2000u, 42u) == RAW_PC_RING_OK);
    strip = valid_strip();
    check_true("fill ready: all gates true",
               raw_pc_fill_ready(1, 1, 1, 1, 1, 1, &strip, &ring, 0x2000u) ==
                   1);
    check_true("fill ready: each gate fails closed",
               raw_pc_fill_ready(0, 1, 1, 1, 1, 1, &strip, &ring,
                                 0x2000u) == 0 &&
               raw_pc_fill_ready(1, 0, 1, 1, 1, 1, &strip, &ring,
                                 0x2000u) == 0 &&
               raw_pc_fill_ready(1, 1, 0, 1, 1, 1, &strip, &ring,
                                 0x2000u) == 0 &&
               raw_pc_fill_ready(1, 1, 1, 0, 1, 1, &strip, &ring,
                                 0x2000u) == 0 &&
               raw_pc_fill_ready(1, 1, 1, 1, 0, 1, &strip, &ring,
                                 0x2000u) == 0 &&
               raw_pc_fill_ready(1, 1, 1, 1, 1, 0, &strip, &ring,
                                 0x2000u) == 0);
    {
        raw_pc_strip_t bad = valid_strip();
        bad.bytes = 0u;
        check_true("fill ready: invalid strip rejected",
                   raw_pc_fill_ready(1, 1, 1, 1, 1, 1, &bad, &ring,
                                     0x2000u) == 0 &&
                   raw_pc_fill_ready(1, 1, 1, 1, 1, 1, 0, &ring,
                                     0x2000u) == 0);
    }
    check_true("fill ready: ring must hold strip",
               raw_pc_fill_ready(1, 1, 1, 1, 1, 1, &strip, 0,
                                 0x2000u) == 0 &&
               raw_pc_fill_ready(1, 1, 1, 1, 1, 1, &strip, &ring,
                                 0x2001u) == 0 &&
               raw_pc_fill_ready(1, 1, 1, 1, 1, 1, &strip, &ring,
                                 0u) == 0);

    {
        raw_pc_raw_desc_t desc;
        raw_pc_strip_t bad = valid_strip();
        memset(&desc, 0, sizeof(desc));
        check_true("fill descriptor: packs format/dims/payload/bytes",
                   raw_pc_fill_descriptor(&strip, &desc) == 1 &&
                   desc.format == UINT64_C(0x0000000500000003) &&
                   desc.dims == UINT64_C(0x0fc817b0) &&
                   desc.payload == UINT64_C(0x200000) &&
                   desc.bytes == UINT32_C(9186816));
        check_u64("fill descriptor: format qword", desc.format,
                  UINT64_C(0x0000000500000003));
        memset(&desc, 0x7f, sizeof(desc));
        bad.format0 = 9u;
        check_true("fill descriptor: invalid strip rejected untouched",
                   raw_pc_fill_descriptor(&bad, &desc) == 0 &&
                   desc.format == UINT64_C(0x7f7f7f7f7f7f7f7f));
        check_true("fill descriptor: null args rejected",
                   raw_pc_fill_descriptor(0, &desc) == 0 &&
                   raw_pc_fill_descriptor(&strip, 0) == 0);
    }

    check_true("previews enabled: all three required",
               raw_pc_previews_enabled(1, 1, 1) == 1 &&
               raw_pc_previews_enabled(0, 1, 1) == 0 &&
               raw_pc_previews_enabled(1, 0, 1) == 0 &&
               raw_pc_previews_enabled(1, 1, 0) == 0);
    {
        const uint32_t full_dims = 6064u | (4040u << 16);
        const uint32_t fhd_dims = 1620u | (1080u << 16);
        const uint32_t vga_dims = 640u | (424u << 16);
        check_true("preview ready: full valid",
                   raw_pc_preview_ready(1, 1u, full_dims, 0x120u, 0x400u,
                                        UINT64_C(0x2000), 1) == 1);
        check_true("preview ready: fhd/vga dims valid",
                   raw_pc_preview_ready(1, 1u, fhd_dims, 0x220u, 0x400u,
                                        UINT64_C(0x2000), 1) == 1 &&
                   raw_pc_preview_ready(1, 1u, vga_dims, 0x320u, 0x400u,
                                        UINT64_C(0x2000), 1) == 1);
        check_true("preview ready: destination must be empty",
                   raw_pc_preview_ready(0, 1u, full_dims, 0x120u, 0x400u,
                                        UINT64_C(0x2000), 1) == 0);
        check_true("preview ready: source type 1 required",
                   raw_pc_preview_ready(1, 0u, full_dims, 0x120u, 0x400u,
                                        UINT64_C(0x2000), 1) == 0 &&
                   raw_pc_preview_ready(1, 2u, full_dims, 0x120u, 0x400u,
                                        UINT64_C(0x2000), 1) == 0);
        check_true("preview ready: zero dims rejected",
                   raw_pc_preview_ready(1, 1u, 0u, 0x120u, 0x400u,
                                        UINT64_C(0x2000), 1) == 0 &&
                   raw_pc_preview_ready(1, 1u, full_dims & 0xffff0000u,
                                        0x120u, 0x400u,
                                        UINT64_C(0x2000), 1) == 0);
        check_true("preview ready: length bounds enforced",
                   raw_pc_preview_ready(1, 1u, full_dims, 0u, 0x400u,
                                        UINT64_C(0x2000), 1) == 0 &&
                   raw_pc_preview_ready(1, 1u, full_dims, 0x401u, 0x400u,
                                        UINT64_C(0x2000), 1) == 0 &&
                   raw_pc_preview_ready(1, 1u, full_dims, 0x400u, 0x400u,
                                        UINT64_C(0x2000), 1) == 1);
        check_true("preview ready: address alignment and window",
                   raw_pc_preview_ready(1, 1u, full_dims, 0x120u, 0x400u,
                                        0u, 1) == 0 &&
                   raw_pc_preview_ready(1, 1u, full_dims, 0x120u, 0x400u,
                                        UINT64_C(0x2001), 1) == 0 &&
                   raw_pc_preview_ready(1, 1u, full_dims, 0x120u, 0x400u,
                                        UINT64_C(0x2000), 0) == 0);
    }

    check_true("fill complete: publishes and unpins once",
               raw_pc_fill_complete(&ring, 0x2000u) == 1 &&
               ring.published == 1u && ring.used == 0u &&
               !raw_pc_ring_holds(&ring, 0x2000u) &&
               raw_pc_fill_complete(&ring, 0x2000u) == 0 &&
               ring.published == 1u);
    check_true("fill complete: null or unheld harmless",
               raw_pc_fill_complete(0, 0x2000u) == 0 &&
               raw_pc_fill_complete(&ring, 0u) == 0 &&
               raw_pc_fill_complete(&ring, 0x9999u) == 0);
}

static void test_end_to_end_pure_flow(void)
{
    raw_pc_ring_t ring;
    raw_pc_admit_input_t input = valid_input();
    raw_pc_frame_view_t view = valid_view();
    raw_pc_admit_decision_t decision;
    raw_pc_id_list_t ids = raw_ids();
    raw_pc_strip_t strip = valid_strip();
    raw_pc_id_list_t after;
    raw_pc_frame_view_t bad_view;
    raw_pc_admit_decision_t bad_decision;
    raw_pc_ring_t full_ring;
    raw_pc_raw_desc_t desc;
    uintptr_t slot = 0u;
    uint32_t i;

    raw_pc_ring_init(&ring);
    raw_pc_admit_plan(&input, &view, &decision);
    check_true("flow: admit RAW+JPEG",
               decision.admitted == 1 &&
               decision.frame_mode == RAW_PC_FRAME_MODE_RAWJPEG &&
               raw_pc_mark_mode_action(decision.admitted, decision.frame_mode,
                                       RAW_PC_FRAME_MODE_JPEG) ==
                   RAW_PC_MODE_TEMPORARY_OVERRIDE);
    if (raw_pc_has_raw(&ids))
        raw_pc_ring_note_admitted(&ring);
    check_true("flow: stock mark produced RAW id",
               ring.admitted == 1u);
    check_true("flow: marked frame keeps strip",
               raw_pc_keep_plan(&ring, 1, 1,
                                raw_pc_marked_ok(3u, 3u, 0u,
                                                 raw_pc_has_raw(&ids)),
                                1, 0x2000u, 42u, &slot) ==
                   RAW_PC_KEEP_PINNED &&
               slot == 0x2000u && ring.kept == 1u &&
               raw_pc_ring_holds(&ring, 0x2000u));
    check_uptr("flow: keep writes strip into slot", slot, 0x2000u);
    check_true("flow: restore sees empty frame strip",
               raw_pc_restore_needed(slot, 1, 0u) == 1);
    check_true("flow: fill gate and descriptor",
               raw_pc_fill_ready(1, 1, 1, 1, 1, 1, &strip, &ring,
                                 0x2000u) == 1 &&
               raw_pc_fill_descriptor(&strip, &desc) == 1 &&
               desc.format == UINT64_C(0x0000000500000003) &&
               desc.bytes == UINT32_C(9186816));
    check_true("flow: complete hands strip back to stock",
               raw_pc_fill_complete(&ring, 0x2000u) == 1 &&
               ring.published == 1u && ring.used == 0u &&
               ring.kept == 1u && ring.admitted == 1u);

    bad_view = valid_view();
    bad_view.strip_ok = 0;
    bad_view.strip_reason = RAW_PC_REFUSE_STRIP_PAYLOAD;
    raw_pc_admit_plan(&input, &bad_view, &bad_decision);
    if (bad_decision.refuse_reason)
        raw_pc_ring_note_refused(&ring, bad_decision.refuse_reason);
    check_true("flow: bad strip refused fail-closed",
               bad_decision.admitted == 0 &&
               bad_decision.refuse_reason == RAW_PC_REFUSE_STRIP_PAYLOAD &&
               ring.refused == 1u &&
               ring.last_refused == RAW_PC_REFUSE_STRIP_PAYLOAD);

    raw_pc_ring_init(&full_ring);
    for (i = 0u; i < RAW_PC_RING_SLOTS; ++i)
        check_true("flow: saturate ledger",
                   raw_pc_ring_pin(&full_ring, 0x9000u + i, i) ==
                       RAW_PC_RING_OK);
    slot = 0u;
    check_true("flow: full ledger degrades without leak",
               raw_pc_keep_plan(&full_ring, 1, 1, 1, 1, 0x2000u, 42u,
                                &slot) == RAW_PC_KEEP_STOCK_FREE &&
               slot == 0u && full_ring.rejected == 1u &&
               raw_pc_fill_ready(1, 1, 1, 1, 1, 1, &strip, &full_ring,
                                 0x2000u) == 0);

    raw_pc_ring_init(&ring);
    after = raw_ids();
    check_true("flow: marked frame finishes after switch off",
               raw_pc_hsfc(1u, 0, 6u, 4u) == 1u &&
               raw_pc_display_quality(6u, 0u, 4u, 0u, 0) ==
                   RAW_PC_DISPLAY_NONE &&
               raw_pc_keep_plan(&ring, 1, 1, 1, 1, 0x2001u, 43u,
                                &slot) == RAW_PC_KEEP_PINNED &&
               raw_pc_marked_ok(3u, 3u, 0u, raw_pc_has_raw(&after)) == 1 &&
               raw_pc_restore_needed(0x2001u, 1, 0u) == 1 &&
               raw_pc_fill_ready(1, 1, 1, 1, 1, 1, &strip, &ring,
                                 0x2001u) == 1 &&
               raw_pc_fill_complete(&ring, 0x2001u) == 1);

    check_true("flow: exit restore matrix",
               raw_pc_exit_restore_needed(6u, 0u) == 0 &&
               raw_pc_exit_restore_needed(2u, 0u) == 1 &&
               raw_pc_exit_restore_needed(7u, 1u) == 1 &&
               raw_pc_exit_restore_needed(2u, 3u) == 0);
}

int main(void)
{
    test_constants();
    test_ring();
    test_selection_and_hsfc();
    test_end_to_end_pure_flow();

    printf("\n%d/%d checks passed\n", total - failed, total);
    return failed == 0 && total > 0 ? 0 : 1;
}
