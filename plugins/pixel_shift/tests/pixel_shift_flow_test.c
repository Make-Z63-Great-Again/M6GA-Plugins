#include "nefx_merge_core.h"
#include "pixel_shift_file.h"
#include "pixel_shift_policy.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    char name[PXS_PATH_BYTES];
    uint8_t data[1024];
    uint32_t length;
    int used;
} FlowFile;

typedef struct {
    FlowFile files[8];
    int fail_rename;
} FlowFs;

static FlowFile *find_file(FlowFs *fs, const char *name)
{
    for (uint32_t i = 0u; i < 8u; ++i)
        if (fs->files[i].used && strcmp(fs->files[i].name, name) == 0)
            return &fs->files[i];
    return NULL;
}

static int flow_open(void *ctx, const char *path)
{
    FlowFs *fs = (FlowFs *)ctx;
    uint32_t slot = 8u;
    for (uint32_t i = 0u; i < 8u; ++i) {
        if (fs->files[i].used && strcmp(fs->files[i].name, path) == 0) {
            slot = i;
            break;
        }
    }
    if (slot == 8u) {
        for (uint32_t i = 0u; i < 8u; ++i) {
            if (!fs->files[i].used) {
                slot = i;
                break;
            }
        }
    }
    if (slot >= 8u || strlen(path) >= sizeof(fs->files[slot].name))
        return -1;
    memset(&fs->files[slot], 0, sizeof(fs->files[slot]));
    strcpy(fs->files[slot].name, path);
    fs->files[slot].used = 1;
    return (int)slot;
}

static int flow_write(void *ctx, int fd, const uint8_t *bytes, uint32_t length)
{
    FlowFs *fs = (FlowFs *)ctx;
    if (fd < 0 || fd >= 8 || !fs->files[fd].used ||
        fs->files[fd].length + length > sizeof(fs->files[fd].data))
        return -1;
    memcpy(fs->files[fd].data + fs->files[fd].length, bytes, length);
    fs->files[fd].length += length;
    return 0;
}

static int flow_close(void *ctx, int fd)
{
    (void)ctx;
    return fd >= 0 && fd < 8 ? 0 : -1;
}

static int flow_exists(void *ctx, const char *path)
{
    return find_file((FlowFs *)ctx, path) != NULL;
}

static int flow_rename(void *ctx, const char *from, const char *to)
{
    FlowFs *fs = (FlowFs *)ctx;
    if (fs->fail_rename || find_file(fs, to))
        return -1;
    FlowFile *file = find_file(fs, from);
    if (!file || strlen(to) >= sizeof(file->name))
        return -1;
    strcpy(file->name, to);
    return 0;
}

static int flow_remove(void *ctx, const char *path)
{
    FlowFile *file = find_file((FlowFs *)ctx, path);
    if (!file)
        return -1;
    file->used = 0;
    return 0;
}

static int read_span(void *ctx, uint32_t frame, uint32_t row, uint32_t x,
                     uint32_t samples, uint8_t *bytes)
{
    uint32_t *base = (uint32_t *)ctx;
    (void)row;
    (void)x;
    uint32_t value = *base + (frame & 1u);
    for (uint32_t i = 0u; i < samples; ++i) {
        bytes[2u * i] = (uint8_t)(value & 0xffu);
        bytes[2u * i + 1u] = (uint8_t)((value >> 8) & 0xffu);
    }
    return 0;
}

static void test_policy_and_file_flow(void)
{
    static const char *const inputs[4] = {
        "A:\\DCIM\\DSC_0002.NEF", "A:\\DCIM\\DSC_0001.NEF",
        "A:\\DCIM\\DSC_0004.NEF", "A:\\DCIM\\DSC_0003.NEF"
    };
    static const uint64_t sizes[4] = {200u, 100u, 400u, 300u};
    pxs_frame frames[4];
    uint32_t count = 0u;
    assert(pxs_set_frames(frames, inputs, sizes, 4u, &count) &&
           count == 4u && pxs_sort_frames(frames, count));
    assert(strcmp(frames[0].path, "A:\\DCIM\\DSC_0001.NEF") == 0);
    assert(strcmp(frames[3].path, "A:\\DCIM\\DSC_0004.NEF") == 0);
    uint32_t selected = 0u;
    assert(pxs_run_preflight(1, 4u, 0xfu, count, 0, 1, &selected) ==
               PXS_RUN_OK && selected == 4u);

    char output[PXS_PATH_BYTES];
    assert(pxs_output_path(inputs[1], output, (uint32_t)sizeof(output)));
    assert(strcmp(output, "A:\\DCIM\\DSC_0001_MERGED.FNX1") == 0);
    char temp[PXS_PATH_BYTES + 8u];
    strcpy(temp, output);
    strcat(temp, ".TMP");

    FlowFs fs;
    memset(&fs, 0, sizeof(fs));
    const FxPixelNefxFileOps ops = {
        &fs, flow_open, flow_write, flow_close,
        flow_exists, flow_rename, flow_remove
    };
    int stale = flow_open(&fs, temp);
    uint8_t garbage[3] = {1u, 2u, 3u};
    assert(stale >= 0 && flow_write(&fs, stale, garbage, 3u) == 0);

    nefx_job job;
    memset(&job, 0, sizeof(job));
    job.width = 4u;
    job.height = 4u;
    job.frame_count = 4u;
    job.sample_bits = 16u;
    job.cfa = NEFX_RGGB;
    job.layout = NEFX_LAYOUT_BAYER;
    uint32_t base = 40000u;
    nefx_source source = {&base, read_span, NULL};
    FxPixelNefxFileSink file_sink;
    nefx_sink sink;
    assert(fx_pixel_nefx_file_sink_prepare(&file_sink, &ops, output, 4u));
    fx_pixel_nefx_file_sink_bind(&file_sink, &sink);
    static nefx_workspace workspace;
    assert(nefx_merge_run(&job, &source, &sink, NULL, &workspace) == NEFX_BEGIN_FAILED);
    assert(find_file(&fs, temp) == &fs.files[stale] && fs.files[stale].length == 3u);
    assert(memcmp(fs.files[stale].data, garbage, sizeof(garbage)) == 0);
    assert(flow_remove(&fs, temp) == 0);
    assert(nefx_merge_run(&job, &source, &sink, NULL, &workspace) == NEFX_OK);
    FlowFile *final = find_file(&fs, output);
    assert(final != NULL && find_file(&fs, temp) == NULL);
    assert(final->length == PXS_NEFX_HEADER_BYTES + 32u);
    assert(memcmp(final->data, "FNX1", 4u) == 0);
    assert(final->data[16] == 4u && final->data[20] == 4u &&
           final->data[24] == 4u && final->data[28] == 16u &&
           final->data[30] == 1u);
    for (uint32_t i = PXS_NEFX_HEADER_BYTES; i < final->length; i += 2u) {
        uint32_t value = (uint32_t)final->data[i] |
                         (uint32_t)final->data[i + 1u] << 8;
        assert(value == 40001u);
    }
    assert(pxs_merge_state(1, 0) == PXS_MERGE_DONE);

    uint32_t saved_length = final->length;
    uint8_t saved_head[PXS_NEFX_HEADER_BYTES];
    memcpy(saved_head, final->data, sizeof(saved_head));
    FxPixelNefxFileSink second;
    nefx_sink second_sink;
    assert(fx_pixel_nefx_file_sink_prepare(&second, &ops, output, 4u));
    fx_pixel_nefx_file_sink_bind(&second, &second_sink);
    assert(nefx_merge_run(&job, &source, &second_sink, NULL, &workspace) ==
               NEFX_COMMIT_FAILED);
    final = find_file(&fs, output);
    assert(final && final->length == saved_length &&
           memcmp(final->data, saved_head, sizeof(saved_head)) == 0);
    assert(find_file(&fs, temp) == NULL);

    fs.fail_rename = 1;
    char second_output[PXS_PATH_BYTES];
    assert(pxs_output_path(inputs[0], second_output,
                           (uint32_t)sizeof(second_output)));
    FxPixelNefxFileSink third;
    nefx_sink third_sink;
    assert(fx_pixel_nefx_file_sink_prepare(&third, &ops, second_output, 4u));
    fx_pixel_nefx_file_sink_bind(&third, &third_sink);
    assert(nefx_merge_run(&job, &source, &third_sink, NULL, &workspace) ==
               NEFX_COMMIT_FAILED);
    assert(find_file(&fs, second_output) == NULL);
    assert(find_file(&fs, third.temp_path) == NULL);
    puts("PASS pixel-shift selection, FNX1 sink and merge flow");
}

int main(void)
{
    test_policy_and_file_flow();
    return 0;
}
