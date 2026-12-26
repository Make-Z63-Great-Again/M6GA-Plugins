#include "pixel_shift_policy.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static unsigned checks;
static unsigned failures;

#define CHECK(expr)                                                            \
    do {                                                                       \
        ++checks;                                                              \
        if (!(expr)) {                                                         \
            ++failures;                                                        \
            printf("FAIL pixel_shift_policy_test.c:%u: %s\n",                  \
                   (unsigned)__LINE__, #expr);                                 \
        }                                                                      \
    } while (0)

static void test_group_selection(void)
{
    static const uint32_t groups[] = {4u, 8u, 16u, 32u};
    static const uint32_t next[] = {8u, 16u, 32u, 4u};
    for (uint32_t i = 0u; i < 4u; ++i) {
        CHECK(pxs_supported_group(groups[i]));
        CHECK(pxs_effective_group(groups[i]) == groups[i]);
        CHECK(pxs_next_group(groups[i]) == next[i]);
        CHECK(pxs_preferred_group(i) == groups[i]);
    }
    CHECK(!pxs_supported_group(0u));
    CHECK(!pxs_supported_group(7u));
    CHECK(pxs_effective_group(7u) == 4u);
    CHECK(pxs_next_group(7u) == 8u);
    CHECK(pxs_preferred_group(4u) == 0u);
    CHECK(pxs_preferred_group(UINT32_MAX) == 0u);

    CHECK(pxs_selected_count(0u) == 0u);
    CHECK(pxs_selected_count(1u) == 1u);
    CHECK(pxs_selected_count(UINT32_C(0xAAAAAAAA)) == 16u);
    CHECK(pxs_selected_count(UINT32_MAX) == 32u);

    CHECK(!pxs_allowed(0, 1));
    CHECK(!pxs_allowed(1, 0));
    CHECK(pxs_allowed(7, 9));
    CHECK(!pxs_editable(1, 1, 1));
    CHECK(pxs_editable(1, 1, 0));

    uint32_t size = 99u;
    uint32_t mask = 99u;
    CHECK(!pxs_cycle_group(4u, 0, &size, &mask));
    CHECK(size == 99u && mask == 99u);
    CHECK(!pxs_cycle_group(4u, 1, NULL, &mask));
    CHECK(!pxs_cycle_group(4u, 1, &size, NULL));
    CHECK(pxs_cycle_group(32u, 1, &size, &mask));
    CHECK(size == 4u && mask == 0u);
    CHECK(pxs_cycle_group(99u, 1, &size, &mask));
    CHECK(size == 8u && mask == 0u);

    mask = 99u;
    CHECK(!pxs_toggle_frame(UINT32_C(1), 0u, 4u, 0, &mask));
    CHECK(mask == 99u);
    CHECK(!pxs_toggle_frame(UINT32_C(1), 32u, 32u, 1, &mask));
    CHECK(!pxs_toggle_frame(UINT32_C(1), 4u, 4u, 1, &mask));
    CHECK(!pxs_toggle_frame(UINT32_C(1), 0u, 4u, 1, NULL));
    CHECK(pxs_toggle_frame(0u, 0u, 4u, 1, &mask));
    CHECK(mask == 1u);
    CHECK(pxs_toggle_frame(mask, 31u, 32u, 1, &mask));
    CHECK(mask == UINT32_C(0x80000001));
    CHECK(pxs_toggle_frame(mask, 0u, 32u, 1, &mask));
    CHECK(mask == UINT32_C(0x80000000));

    mask = 99u;
    CHECK(!pxs_clear_frames(0, &mask));
    CHECK(mask == 99u);
    CHECK(!pxs_clear_frames(1, NULL));
    CHECK(pxs_clear_frames(1, &mask));
    CHECK(mask == 0u);

    uint32_t selected = 99u;
    CHECK(!pxs_group_valid(0, 4u, UINT32_C(0xf), 4u, &selected));
    CHECK(selected == 0u);
    CHECK(pxs_group_valid(1, 4u, UINT32_C(0xf), 4u, &selected));
    CHECK(selected == 4u);
    CHECK(pxs_group_valid(1, 8u, UINT32_C(0xff), 8u, NULL));
    CHECK(!pxs_group_valid(1, 4u, UINT32_C(0x80000007), 4u, NULL));
    CHECK(!pxs_group_valid(1, 32u, UINT32_MAX, 33u, NULL));
    CHECK(pxs_group_valid(1, 32u, UINT32_MAX, 32u, NULL));
    CHECK(!pxs_group_valid(1, 4u, UINT32_C(0x1f), 8u, &selected));
    CHECK(selected == 5u);
    CHECK(!pxs_group_valid(1, 4u, UINT32_C(0xf), 3u, &selected));
    CHECK(selected == 4u);
    CHECK(pxs_group_valid(1, 7u, UINT32_C(0xf), 4u, &selected));
    CHECK(selected == 4u);
}

static void test_merge_and_run_sequence(void)
{
    uint32_t selected = 99u;
    CHECK(!pxs_merge_request_valid(0, 8u, UINT32_C(0xff), 8u, 8u, &selected));
    CHECK(selected == 0u);
    CHECK(!pxs_merge_request_valid(1, 8u, UINT32_C(0xff), 8u, 4u, &selected));
    CHECK(selected == 8u);
    CHECK(pxs_merge_request_valid(1, 8u, UINT32_C(0xff), 8u, 8u, &selected));
    CHECK(selected == 8u);
    CHECK(!pxs_merge_request_valid(1, 8u, UINT32_C(0x7f), 8u, 7u, NULL));
    CHECK(!pxs_merge_request_valid(1, 8u, UINT32_C(0xff), 7u, 8u, NULL));

    CHECK(pxs_merge_state(1, 0) == PXS_MERGE_DONE);
    CHECK(pxs_merge_state(1, 1) == PXS_MERGE_DONE);
    CHECK(pxs_merge_state(0, 1) == PXS_MERGE_CANCELLED);
    CHECK(pxs_merge_state(0, 0) == PXS_MERGE_FAILED);
    CHECK(pxs_run_state(1) == PXS_MERGE_DONE);
    CHECK(pxs_run_state(0) == PXS_MERGE_FAILED);
    CHECK(pxs_on_complete_state(0u, 0, PXS_MERGE_RUNNING) == PXS_MERGE_IDLE);
    CHECK(pxs_on_complete_state(7u, 0, PXS_MERGE_RUNNING) == PXS_MERGE_FAILED);
    CHECK(pxs_on_complete_state(0u, 1, PXS_MERGE_RUNNING) == PXS_MERGE_RUNNING);
    CHECK(pxs_reset_state(0, PXS_MERGE_DONE) == PXS_MERGE_IDLE);
    CHECK(pxs_reset_state(1, PXS_MERGE_RUNNING) == PXS_MERGE_RUNNING);

    selected = 99u;
    CHECK(pxs_run_preflight(0, 4u, UINT32_C(0xf), 4u, 0, 1, &selected) ==
          PXS_RUN_STATE);
    CHECK(selected == 0u);
    CHECK(pxs_run_preflight(1, 4u, UINT32_C(0x7), 4u, 0, 1, &selected) ==
          PXS_RUN_STATE);
    CHECK(pxs_run_preflight(1, 4u, UINT32_C(0xf), 4u, 1, 1, &selected) ==
          PXS_RUN_STATE);
    CHECK(selected == 0u);
    CHECK(pxs_run_preflight(1, 4u, UINT32_C(0xf), 4u, 0, 0, &selected) ==
          PXS_RUN_CAPABILITY);
    CHECK(selected == 4u);
    CHECK(pxs_run_preflight(1, 4u, UINT32_C(0xf), 4u, 0, 1, &selected) ==
          PXS_RUN_OK);

    uint32_t total = 0u;
    CHECK(!pxs_progress_total(0u, 5u, &total));
    CHECK(!pxs_progress_total(5u, 0u, &total));
    CHECK(!pxs_progress_total(UINT32_MAX, 2u, &total));
    CHECK(!pxs_progress_total(1u, 1u, NULL));
    CHECK(pxs_progress_total(4200u, 5u, &total));
    CHECK(total == 21000u);
}

static void test_frames_paths_and_sort(void)
{
    CHECK(!pxs_is_nef_name(NULL));
    CHECK(!pxs_is_nef_name(""));
    CHECK(!pxs_is_nef_name(".NEF"));
    CHECK(pxs_is_nef_name("a.NEF"));
    CHECK(pxs_is_nef_name("DSC_0001.nef"));
    CHECK(pxs_is_nef_name("DSC_0002.NeF"));
    CHECK(!pxs_is_nef_name("DSC_0001.NEF "));
    CHECK(!pxs_is_nef_name("DSC_0001.NEFX"));
    CHECK(!pxs_is_nef_name("DSC_0001.JPG"));

    char output[200];
    memset(output, 'Q', sizeof(output));
    CHECK(pxs_output_path("A:\\DCIM\\100NIKON\\DSC_0001.NEF",
                          output, (uint32_t)sizeof(output)));
    CHECK(strcmp(output, "A:\\DCIM\\100NIKON\\DSC_0001_MERGED.FNX1") == 0);
    CHECK(pxs_output_path("a.nef", output, 14u));
    CHECK(strcmp(output, "a_MERGED.FNX1") == 0);
    memset(output, 'Q', sizeof(output));
    CHECK(!pxs_output_path("a.nef", output, 13u));
    CHECK(output[0] == 'Q');
    CHECK(!pxs_output_path("A:\\DCIM\\X.JPG", output,
                           (uint32_t)sizeof(output)));
    CHECK(!pxs_output_path(NULL, output, (uint32_t)sizeof(output)));
    CHECK(!pxs_output_path("a.nef", NULL, 64u));
    char long_input[PXS_PATH_BYTES + 2u];
    memset(long_input, 0, sizeof(long_input));
    memset(long_input, 'a', PXS_PATH_BYTES - 1u);
    memcpy(long_input + PXS_PATH_BYTES - 5u, ".NEF", 5u);
    CHECK(pxs_output_path(long_input, output, (uint32_t)sizeof(output)));
    CHECK(strlen(output) == PXS_PATH_BYTES + 7u);
    memset(long_input, 'a', PXS_PATH_BYTES);
    long_input[PXS_PATH_BYTES] = 0;
    memcpy(long_input + PXS_PATH_BYTES - 4u, ".NEF", 4u);
    CHECK(!pxs_output_path(long_input, output, (uint32_t)sizeof(output)));
    CHECK(!pxs_is_nef_name(long_input));

    CHECK(!pxs_frame_path_valid(NULL));
    CHECK(!pxs_frame_path_valid(""));
    char max_path[PXS_PATH_BYTES + 1u];
    memset(max_path, 'b', PXS_PATH_BYTES - 1u);
    max_path[PXS_PATH_BYTES - 1u] = 0;
    CHECK(pxs_frame_path_valid(max_path));
    memset(max_path, 'b', PXS_PATH_BYTES);
    max_path[PXS_PATH_BYTES] = 0;
    CHECK(!pxs_frame_path_valid(max_path));

    pxs_frame frames[PXS_MAX_FRAMES];
    memset(frames, 0, sizeof(frames));
    const char *paths[] = {
        "A:\\DCIM\\DSC_0002.NEF",
        "A:\\DCIM\\DSC_0001.NEF"
    };
    const uint64_t bytes[] = {UINT64_C(222), UINT64_C(111)};
    uint32_t frame_count = 77u;
    CHECK(pxs_set_frames(frames, paths, bytes, 2u, &frame_count));
    CHECK(frame_count == 2u);
    CHECK(strcmp(frames[0].path, paths[0]) == 0 && frames[0].bytes == 222u);
    CHECK(strcmp(frames[1].path, paths[1]) == 0 && frames[1].bytes == 111u);

    const char *bad_paths[] = {
        "A:\\DCIM\\DSC_0003.NEF",
        ""
    };
    const uint64_t bad_bytes[] = {333u, 0u};
    CHECK(!pxs_set_frames(frames, bad_paths, bad_bytes, 2u, &frame_count));
    CHECK(frame_count == 2u);
    CHECK(strcmp(frames[0].path, paths[0]) == 0 && frames[0].bytes == 222u);
    CHECK(!pxs_set_frames(frames, paths, bytes, 33u, &frame_count));
    CHECK(!pxs_set_frames(frames, NULL, NULL, 1u, &frame_count));
    CHECK(!pxs_set_frames(frames, paths, bytes, 2u, NULL));
    CHECK(pxs_set_frames(NULL, NULL, NULL, 0u, &frame_count));
    CHECK(frame_count == 0u);

    const char *sort_paths[] = {
        "A:\\DCIM\\DSC_0003.NEF",
        "A:\\DCIM\\DSC_0001.NEF",
        "A:\\DCIM\\DSC_0002.NEF"
    };
    const uint64_t sort_bytes[] = {3u, 1u, 2u};
    CHECK(pxs_set_frames(frames, sort_paths, sort_bytes, 3u, &frame_count));
    CHECK(pxs_sort_frames(frames, frame_count));
    CHECK(strcmp(frames[0].path, sort_paths[1]) == 0 && frames[0].bytes == 1u);
    CHECK(strcmp(frames[1].path, sort_paths[2]) == 0 && frames[1].bytes == 2u);
    CHECK(strcmp(frames[2].path, sort_paths[0]) == 0 && frames[2].bytes == 3u);
    CHECK(frames[0].scan_index == 1u && frames[1].scan_index == 2u && frames[2].scan_index == 0u);
    memset(frames[1].path, 'a', sizeof(frames[1].path));
    CHECK(!pxs_sort_frames(frames, frame_count));
    CHECK(pxs_sort_frames(NULL, 0u));
    CHECK(!pxs_sort_frames(NULL, 2u));
    CHECK(!pxs_sort_frames(frames, 33u));

    char final_copy[PXS_PATH_BYTES];
    char temp_path[PXS_PATH_BYTES + 5u];
    const char *final_path = "A:\\DCIM\\DSC_0001_MERGED.FNX1";
    CHECK(pxs_sink_prepare_paths(final_path, 8u, final_copy,
                                 (uint32_t)sizeof(final_copy), temp_path,
                                 (uint32_t)sizeof(temp_path)));
    CHECK(strcmp(final_copy, final_path) == 0);
    CHECK(strcmp(temp_path,
                 "A:\\DCIM\\DSC_0001_MERGED.FNX1.TMP") == 0);
    CHECK(!pxs_sink_prepare_paths(final_path, 5u, final_copy,
                                  (uint32_t)sizeof(final_copy), temp_path,
                                  (uint32_t)sizeof(temp_path)));
    CHECK(!pxs_sink_prepare_paths("", 8u, final_copy,
                                  (uint32_t)sizeof(final_copy), temp_path,
                                  (uint32_t)sizeof(temp_path)));
    CHECK(!pxs_sink_prepare_paths(final_path, 8u, final_copy, 16u,
                                  temp_path, (uint32_t)sizeof(temp_path)));
    CHECK(!pxs_sink_prepare_paths(final_path, 8u, final_copy,
                                  (uint32_t)sizeof(final_copy), temp_path,
                                  (uint32_t)strlen(final_path)));
}

static void test_nefx_header_and_sink(void)
{
    static const uint8_t expected[64] = {
        0x46, 0x4e, 0x58, 0x31, 0x01, 0x00, 0x00, 0x00,
        0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x64, 0x10, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00,
        0x08, 0x00, 0x00, 0x00, 0x10, 0x00, 0x01, 0x00,
        0x02, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
        0xe8, 0xa3, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x3a, 0x5f, 0x5d, 0xa1, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
    };
    pxs_nefx_metadata metadata;
    memset(&metadata, 0, sizeof(metadata));
    metadata.width = 4196u;
    metadata.height = 5u;
    metadata.frame_count = 8u;
    metadata.sample_bits = 16u;
    metadata.channels = 1u;
    metadata.ref_x = 2u;
    metadata.ref_y = 0u;
    metadata.cfa = 1u;
    metadata.layout = 0u;
    metadata.byte_count = UINT64_C(41960);

    uint8_t header[PXS_NEFX_HEADER_BYTES];
    CHECK(pxs_nefx_header_encode(&metadata, header));
    CHECK(memcmp(header, expected, sizeof(expected)) == 0);
    CHECK(memcmp(header, "FNX1", 4u) == 0);
    CHECK(header[4] == 1u && header[8] == 64u);
    CHECK(header[16] == 0x64u && header[17] == 0x10u);
    CHECK(header[20] == 5u && header[24] == 8u);

    pxs_nefx_metadata bad = metadata;
    bad.frame_count = 5u;
    CHECK(!pxs_nefx_header_encode(&bad, header));
    bad = metadata;
    bad.width = 0u;
    CHECK(!pxs_nefx_header_encode(&bad, header));
    bad = metadata;
    bad.height = 0u;
    CHECK(!pxs_nefx_header_encode(&bad, header));
    bad = metadata;
    bad.sample_bits = 15u;
    CHECK(!pxs_nefx_header_encode(&bad, header));
    bad = metadata;
    bad.channels = 3u;
    CHECK(!pxs_nefx_header_encode(&bad, header));
    bad = metadata;
    bad.layout = 1u;
    CHECK(!pxs_nefx_header_encode(&bad, header));
    bad = metadata;
    bad.layout = 2u;
    CHECK(!pxs_nefx_header_encode(&bad, header));
    bad.channels = 3u;
    bad.byte_count *= 3u;
    CHECK(!pxs_nefx_header_encode(&bad, header));
    bad.frame_count = 16u;
    CHECK(pxs_nefx_header_encode(&bad, header));
    bad = metadata;
    bad.cfa = 4u;
    CHECK(!pxs_nefx_header_encode(&bad, header));
    bad = metadata;
    bad.ref_x = 65536u;
    CHECK(!pxs_nefx_header_encode(&bad, header));
    bad = metadata;
    bad.ref_y = 65536u;
    CHECK(!pxs_nefx_header_encode(&bad, header));
    bad = metadata;
    bad.byte_count++;
    CHECK(!pxs_nefx_header_encode(&bad, header));
    CHECK(!pxs_nefx_header_encode(NULL, header));
    CHECK(!pxs_nefx_header_encode(&metadata, NULL));

    bad = metadata;
    bad.layout = 1u;
    bad.channels = 3u;
    bad.byte_count = UINT64_C(4196) * 5u * 6u;
    CHECK(pxs_nefx_header_encode(&bad, header));

    CHECK(pxs_sink_can_begin(1, 1, 0u));
    CHECK(!pxs_sink_can_begin(0, 1, 0u));
    CHECK(!pxs_sink_can_begin(1, 0, 0u));
    CHECK(!pxs_sink_can_begin(1, 1, 1u));

    pxs_sink_state state;
    memset(&state, 0, sizeof(state));
    state.state = 1u;
    state.channels = 1u;
    state.fd_valid = 1;
    state.payload_bytes = UINT64_C(41960);
    uint32_t length = 99u;
    CHECK(pxs_sink_stage_length(&state, 1, 1, 4096u, &length));
    CHECK(length == 8192u);
    state.written = UINT64_C(40960);
    length = 99u;
    CHECK(!pxs_sink_stage_length(&state, 1, 1, 501u, &length));
    CHECK(length == 99u);
    CHECK(pxs_sink_stage_length(&state, 1, 1, 500u, &length));
    CHECK(length == 1000u);
    state.written = state.payload_bytes - 2u;
    CHECK(pxs_sink_stage_length(&state, 1, 1, 1u, &length));
    CHECK(length == 2u);
    state.written = UINT64_C(41961);
    CHECK(!pxs_sink_stage_length(&state, 1, 1, 1u, &length));
    state.written = 0u;
    state.channels = 3u;
    CHECK(pxs_sink_stage_length(&state, 1, 1, 10u, &length));
    CHECK(length == 60u);
    state.channels = 0u;
    CHECK(!pxs_sink_stage_length(&state, 1, 1, 10u, &length));
    state.channels = 4u;
    CHECK(!pxs_sink_stage_length(&state, 1, 1, 10u, &length));
    state.channels = 1u;
    CHECK(!pxs_sink_stage_length(&state, 1, 1, 0u, &length));
    CHECK(!pxs_sink_stage_length(&state, 1, 1, UINT32_MAX, &length));
    state.channels = 3u;
    CHECK(!pxs_sink_stage_length(&state, 1, 1, UINT32_MAX, &length));
    state.channels = 1u;
    CHECK(!pxs_sink_stage_length(&state, 1, 0, 1u, &length));
    CHECK(!pxs_sink_stage_length(&state, 0, 1, 1u, &length));
    CHECK(!pxs_sink_stage_length(&state, 1, 1, 1u, NULL));
    CHECK(!pxs_sink_stage_length(NULL, 1, 1, 1u, &length));
    state.state = 0u;
    CHECK(!pxs_sink_stage_length(&state, 1, 1, 1u, &length));
    state.state = 1u;
    state.fd_valid = 0;
    CHECK(!pxs_sink_stage_length(&state, 1, 1, 1u, &length));

    state.fd_valid = 1;
    state.written = state.payload_bytes;
    CHECK(pxs_sink_can_commit(&state, 1, 0));
    CHECK(!pxs_sink_can_commit(&state, 1, 1));
    CHECK(!pxs_sink_can_commit(&state, 0, 0));
    state.written--;
    CHECK(!pxs_sink_can_commit(&state, 1, 0));
    state.written = state.payload_bytes;
    state.state = 0u;
    CHECK(!pxs_sink_can_commit(&state, 1, 0));
    state.state = 1u;
    state.fd_valid = 0;
    CHECK(!pxs_sink_can_commit(&state, 1, 0));
    CHECK(!pxs_sink_can_commit(NULL, 1, 0));

    CHECK(pxs_sink_abort_removes_temp(1u));
    CHECK(!pxs_sink_abort_removes_temp(0u));
    CHECK(!pxs_sink_abort_removes_temp(2u));
}

int main(void)
{
    test_group_selection();
    test_merge_and_run_sequence();
    test_frames_paths_and_sort();
    test_nefx_header_and_sink();
    if (failures) {
        printf("FAIL pixel_shift_policy: %u/%u assertions failed\n",
               failures, checks);
        return 1;
    }
    printf("PASS pixel_shift_policy: %u/%u assertions\n", checks, checks);
    return 0;
}
