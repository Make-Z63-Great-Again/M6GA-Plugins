#include "nefx_merge_core.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint32_t base, reads;
} SampleSource;

static int read_span(void *ctx, uint32_t frame, uint32_t row, uint32_t x,
                     uint32_t samples, uint8_t *bytes)
{
    SampleSource *source = (SampleSource *)ctx;
    (void)row;
    (void)x;
    uint32_t value = source->base + (frame & 1u);
    for (uint32_t i = 0u; i < samples; ++i) {
        bytes[2u * i] = (uint8_t)(value & 0xffu);
        bytes[2u * i + 1u] = (uint8_t)((value >> 8) & 0xffu);
    }
    ++source->reads;
    return 0;
}

typedef struct {
    uint8_t data[65536], published[65536];
    uint32_t length, published_length;
    uint32_t channels, begins, commits, aborts, fail_commit;
} MemorySink;

static int memory_begin(void *ctx, const nefx_output *output)
{
    MemorySink *sink = (MemorySink *)ctx;
    if (output->byte_count > sizeof(sink->data))
        return 1;
    sink->length = 0u;
    sink->channels = output->channels;
    ++sink->begins;
    return 0;
}

static int memory_stage(void *ctx, uint32_t row, uint32_t x, uint32_t pixels,
                        const uint8_t *bytes)
{
    (void)row;
    (void)x;
    MemorySink *sink = (MemorySink *)ctx;
    uint32_t length = pixels * sink->channels * 2u;
    if (sink->length + length > sizeof(sink->data))
        return 1;
    memcpy(sink->data + sink->length, bytes, length);
    sink->length += length;
    return 0;
}

static int memory_commit(void *ctx)
{
    MemorySink *sink = (MemorySink *)ctx;
    if (sink->fail_commit)
        return 1;
    memcpy(sink->published, sink->data, sink->length);
    sink->published_length = sink->length;
    ++sink->commits;
    return 0;
}

static void memory_abort(void *ctx)
{
    MemorySink *sink = (MemorySink *)ctx;
    ++sink->aborts;
    sink->length = 0u;
}

typedef struct {
    uint32_t limit, calls, progress;
} CancelObserver;

static int cancelled_cb(void *ctx)
{
    CancelObserver *observer = (CancelObserver *)ctx;
    ++observer->calls;
    return observer->calls >= observer->limit;
}

static void progress_cb(void *ctx, nefx_progress_phase phase,
                        uint64_t staged, uint64_t total)
{
    CancelObserver *observer = (CancelObserver *)ctx;
    (void)phase;
    (void)staged;
    (void)total;
    ++observer->progress;
}

static void make_job(nefx_job *job, uint32_t frames, uint32_t bits)
{
    memset(job, 0, sizeof(*job));
    job->width = 4200u;
    job->height = 7u;
    job->frame_count = frames;
    job->sample_bits = bits;
    job->cfa = NEFX_RGGB;
    job->layout = NEFX_LAYOUT_BAYER;
    for (uint32_t i = 0u; i < frames; ++i) {
        switch (i & 3u) {
        case 0u: job->shift[i].dx = 0; job->shift[i].dy = 0; break;
        case 1u: job->shift[i].dx = 2; job->shift[i].dy = 0; break;
        case 2u: job->shift[i].dx = 0; job->shift[i].dy = 2; break;
        default: job->shift[i].dx = -2; job->shift[i].dy = 0; break;
        }
    }
}

static void expect_samples(const uint8_t *bytes, uint32_t length,
                           uint32_t expected)
{
    assert((length & 1u) == 0u);
    for (uint32_t i = 0u; i < length; i += 2u) {
        uint32_t value = (uint32_t)bytes[i] | (uint32_t)bytes[i + 1u] << 8;
        assert(value == expected);
    }
}

static void test_groups(void)
{
    static const uint32_t sizes[] = {4u, 8u, 16u, 32u};
    static nefx_workspace workspace;
    for (uint32_t index = 0u; index < 4u; ++index) {
        uint32_t size = sizes[index];
        uint32_t bits = index < 2u ? 14u : 16u;
        uint32_t base = bits == 14u ? 8000u : 40000u;
        nefx_job job;
        make_job(&job, size, bits);
        nefx_output output;
        assert(nefx_merge_plan(&job, &output) == NEFX_OK);
        assert(output.width == 4196u && output.height == 5u);
        SampleSource source = {base, 0u};
        nefx_source reader = {&source, read_span, NULL};
        MemorySink state;
        memset(&state, 0, sizeof(state));
        nefx_sink sink = {&state, memory_begin, memory_stage,
                          memory_commit, memory_abort};
        assert(nefx_merge_run(&job, &reader, &sink, NULL, &workspace) ==
               NEFX_OK);
        assert(state.begins == 1u && state.commits == 1u &&
               state.aborts == 0u);
        assert(state.length == 4196u * 5u * 2u);
        expect_samples(state.published, state.published_length, base + 1u);
        assert(source.reads >= size * 2u);
    }
    puts("PASS groups 4/8/16/32 and 14/16-bit");
}

static void test_rgb(void)
{
    static nefx_workspace workspace;
    nefx_job job;
    make_job(&job, 4u, 16u);
    job.width = 4u;
    job.height = 4u;
    job.layout = NEFX_LAYOUT_RGB;
    job.shift[1].dx = 1;
    job.shift[2].dy = 1;
    job.shift[3].dx = 1;
    job.shift[3].dy = 1;
    SampleSource source = {1000u, 0u};
    nefx_source reader = {&source, read_span, NULL};
    MemorySink state;
    memset(&state, 0, sizeof(state));
    nefx_sink sink = {&state, memory_begin, memory_stage,
                      memory_commit, memory_abort};
    assert(nefx_merge_run(&job, &reader, &sink, NULL, &workspace) == NEFX_OK);
    assert(state.length == 3u * 3u * 3u * 2u);
    job.frame_count = 8;
    memcpy(job.shift + 4, job.shift, 4 * sizeof(job.shift[0]));
    nefx_output out;
    assert(nefx_merge_plan(&job, &out) == NEFX_OK);
    /* All colors are still present but one phase is overrepresented. */
    job.shift[5] = job.shift[6];
    assert(nefx_merge_run(&job, &reader, &sink, NULL, &workspace) == NEFX_INCOMPLETE_COLOR);
    assert(state.begins == 1);
    job.layout = NEFX_LAYOUT_RGB_2X;
    assert(nefx_merge_plan(&job, &out) == NEFX_INCOMPLETE_COLOR);
    puts("PASS RGB direct CFA fusion");
}

/* A spatial ramp per primary distinguishes phase swaps from color swaps. */
static int shifted_span(void *ctx, uint32_t frame, uint32_t y, uint32_t x,
                        uint32_t n, uint8_t *bytes)
{
    const nefx_job *job = ctx;
    assert(frame < job->frame_count && y < job->height && x < job->width && n && n <= job->width - x);
    for (uint32_t i = 0; i < n; ++i) {
        int32_t u = (int32_t)(2u * (x + i)) - job->shift[frame].dx;
        int32_t v = (int32_t)(2u * y) - job->shift[frame].dy;
        assert(u >= 0 && v >= 0);
        uint32_t cfa = (uint32_t)job->cfa;
        uint32_t color = (((x + i) ^ cfa) & 1u) + ((y ^ (cfa >> 1)) & 1u);
        uint32_t value = 1000u + 5000u * color + (uint32_t)u + 16u * (uint32_t)v + frame / 16u;
        bytes[2u*i] = (uint8_t)value;
        bytes[2u*i+1u] = (uint8_t)(value >> 8);
    }
    return 0;
}

static void test_half_grid(void)
{
    static nefx_workspace workspace;
    assert(sizeof(workspace) == 72u * 1024u);
    for (uint32_t n = 16; n <= 32; n *= 2) {
        for (uint32_t cfa = 0; cfa < 4; ++cfa) {
            nefx_job job = {.frame_count = n, .sample_bits = 14, .layout = NEFX_LAYOUT_RGB_2X,
                            .cfa = (nefx_cfa)cfa, .width = cfa < 2 ? 2050u : 11u,
                            .height = cfa < 2 ? 2u : 7u};
            for (uint32_t i = 0; i < n; ++i) {
                uint32_t phase = (7u * i) % 16u;
                int32_t dx = (int32_t)(phase % 4u), dy = (int32_t)(phase / 4u);
                job.shift[i].dx = (cfa & 1u) && dx >= 2 ? dx - 4 : dx;
                job.shift[i].dy = (cfa & 1u) && dy >= 2 ? dy - 4 : dy;
            }
            nefx_output out;
            assert(nefx_merge_plan(&job, &out) == NEFX_OK);
            assert(out.ref_x == (cfa & 1u) && out.ref_y == (cfa & 1u));
            assert(out.width == 2u * job.width - 3u + out.ref_x);
            assert(out.height == 2u * job.height - 3u + out.ref_y);
            nefx_source src = {&job, shifted_span, NULL};
            MemorySink state = {0};
            nefx_sink sink = {&state, memory_begin, memory_stage, memory_commit, memory_abort};
            assert(nefx_merge_run(&job, &src, &sink, NULL, &workspace) == NEFX_OK);
            assert(state.published_length == 6u * out.width * out.height);
            for (uint32_t y = 0; y < out.height; ++y)
                for (uint32_t x = 0; x < out.width; ++x)
                    for (uint32_t ch = 0; ch < 3; ++ch) {
                        uint32_t k = 6u * (y * out.width + x) + 2u * ch;
                        uint32_t expected = 1000u + 5000u * ch + out.ref_x + x +
                                            16u * (out.ref_y + y) + (n == 32u);
                        expect_samples(state.published + k, 2, expected);
                    }
            job.shift[1] = job.shift[2];
            assert(nefx_merge_run(&job, &src, &sink, NULL, &workspace) == NEFX_INCOMPLETE_COLOR);
            assert(state.begins == 1);
            job.width = UINT32_MAX;
            assert(nefx_merge_plan(&job, &out) == NEFX_SIZE_OVERFLOW);
        }
    }
    puts("PASS shuffled signed half-pixel phases, exact RGB, 16/32 frames, all CFA patterns");
}

static int bad_tail(void *ctx) { (void)ctx; return -1; }

static void test_failure_and_cancel(void)
{
    static nefx_workspace workspace;
    nefx_job job;
    make_job(&job, 8u, 16u);
    SampleSource source = {40000u, 0u};
    nefx_source reader = {&source, read_span, NULL};
    MemorySink state;
    memset(&state, 0, sizeof(state));
    state.published_length = 4u;
    uint8_t old[4] = {9u, 8u, 7u, 6u};
    memcpy(state.published, old, 4u);
    state.fail_commit = 1u;
    nefx_sink sink = {&state, memory_begin, memory_stage,
                      memory_commit, memory_abort};
    assert(nefx_merge_run(&job, &reader, &sink, NULL, &workspace) ==
           NEFX_COMMIT_FAILED);
    assert(state.commits == 0u && state.aborts == 1u &&
           state.published_length == 4u);
    assert(memcmp(state.published, old, 4u) == 0);

    state.fail_commit = 0u;
    reader.finish = bad_tail;
    assert(nefx_merge_run(&job, &reader, &sink, NULL, &workspace) == NEFX_READ_FAILED);
    assert(!state.commits && state.aborts == 2 && !memcmp(state.published, old, 4u));
    reader.finish = NULL;
    state.aborts = 0u;
    CancelObserver observer = {2u, 0u, 0u};
    nefx_observer watch = {&observer, cancelled_cb, progress_cb};
    assert(nefx_merge_run(&job, &reader, &sink, &watch, &workspace) ==
           NEFX_CANCELLED);
    assert(state.aborts == 1u && state.commits == 0u &&
           observer.progress > 0u);
    puts("PASS commit rollback and cancellation");
}

static void test_validation(void)
{
    nefx_job job;
    nefx_output output;
    make_job(&job, 4u, 14u);
    job.shift[1].dx = 1;
    assert(nefx_merge_plan(&job, &output) == NEFX_UNSUPPORTED_SHIFT);
    make_job(&job, 5u, 14u);
    assert(nefx_merge_plan(&job, &output) == NEFX_UNSUPPORTED_FORMAT);
    make_job(&job, 4u, 14u);
    job.shift[3].dx = -5000;
    assert(nefx_merge_plan(&job, &output) == NEFX_NO_COMMON_AREA);
    puts("PASS plan validation");
}

int main(void)
{
    test_groups();
    test_rgb();
    test_half_grid();
    test_failure_and_cancel();
    test_validation();
    return 0;
}
