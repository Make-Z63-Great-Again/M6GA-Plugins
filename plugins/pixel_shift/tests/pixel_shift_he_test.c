#include "pixel_shift_he.h"
#include "pixel_shift_nef_fixture.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void sample(pxs_he_workspace *w, const char *path, const char *reference)
{
    FILE *file = fopen(path, "rb"), *ref = reference ? fopen(reference, "rb") : NULL;
    uint8_t input[PXS_NEF_CHUNK], expected[2u * PXS_HE_WIDTH];
    pxs_nef_probe probe;
    assert(file && (!reference || ref) && !fseek(file, 0, SEEK_END));
    int rc = pxs_nef_start(&probe, (uint64_t)ftell(file));
    while (rc == PXS_NEF_MORE) {
        assert(probe.bytes <= sizeof(input) && !fseek(file, (long)probe.offset, SEEK_SET));
        assert(fread(input, 1, probe.bytes, file) == probe.bytes);
        rc = pxs_nef_feed(&probe, input, probe.bytes);
    }
    assert(rc == PXS_NEF_READY && !fseek(file, (long)probe.frame.strip, SEEK_SET));
    uint32_t at = probe.frame.strip, y = 0, reads = 0, max_read = 0, low = 16383, high = 0;
    rc = pxs_he_start(w, &probe.frame);
    while (rc == PXS_HE_MORE || rc == PXS_HE_ROW) {
        if (rc == PXS_HE_MORE) {
            assert(w->offset == at && w->bytes && w->bytes <= sizeof(input));
            assert(w->bytes <= probe.frame.length - (at - probe.frame.strip));
            assert(fread(input, 1, w->bytes, file) == w->bytes);
            at += w->bytes;
            ++reads;
            if (w->bytes > max_read) max_read = w->bytes;
            rc = pxs_he_feed(w, input, w->bytes);
            continue;
        }
        assert(w->row == y && y < PXS_HE_HEIGHT);
        if (ref) assert(fread(expected, 1, sizeof(expected), ref) == sizeof(expected));
        for (uint32_t x = 0; x < PXS_HE_WIDTH; ++x) {
            uint32_t v = w->samples[x];
            assert(v < 16384u);
            if (v < low) low = v;
            if (v > high) high = v;
            if (ref) {
                uint32_t want = expected[2u*x] | ((uint32_t)expected[2u*x+1u] << 8);
                if (v != want) fprintf(stderr, "(%u,%u) got %u expected %u\n", x, y, v, want);
                assert(v == want);
            }
        }
        ++y;
        rc = pxs_he_advance(w);
    }
    if (rc != PXS_HE_DONE) fprintf(stderr, "rejected at %u, precinct %u, row %u\n", at, w->precinct, y);
    assert(rc == PXS_HE_DONE && y == PXS_HE_HEIGHT && at == probe.frame.strip + probe.frame.length);
    if (ref) {
        assert(fgetc(ref) == EOF && !ferror(ref));
        fclose(ref);
    }
    fclose(file);
    printf("PASS VCGH %u bytes, %u reads <= %u, %u samples [%u,%u]%s\n",
           probe.frame.length, reads, max_read, y * PXS_HE_WIDTH, low, high,
           reference ? ", identical to reference" : "");
}

/* Flat field with a single signed Cb detail in the last, short slice. */
enum { BLOCK = 800, LENGTH = 149 + 64 * 6 + 1010 * (12 + BLOCK) + 2 };

typedef struct {
    const uint8_t *stream;
    uint32_t count, ordinal, tail, cancel, starts, aborts, commits;
    uint64_t staged, size;
} Group;

static int read_input(void *ctx, uint32_t i, uint32_t offset, uint8_t *out, uint32_t n)
{
    Group *g = ctx;
    assert(n && n <= PXS_NEF_CHUNK && offset <= FIX_STRIP + LENGTH - n && i < g->count);
    if (offset < FIX_STRIP) {
        make_nef(g->count, g->ordinal ? 1u : i + 1u);
        word(FIX_CFA + 118, LENGTH); /* strip byte count */
        assert(offset + n <= FIX_STRIP);
        memcpy(out, nef + offset, n);
    } else {
        memcpy(out, g->stream + (offset - FIX_STRIP), n);
        /* The marker read during preflight was correct. Change only the
         * final stream read in a frame whose last rows are outside the crop. */
        if (g->tail && !i && n > 2 && offset + n == FIX_STRIP + LENGTH) out[n-1] ^= 1u;
    }
    return 0;
}

static int begin(void *ctx, const nefx_output *o)
{
    Group *g = ctx;
    assert(o->sample_bits == 14u && o->channels == 3u);
    ++g->starts;
    g->size = o->byte_count;
    g->staged = 0;
    return 0;
}

static int stage(void *ctx, uint32_t y, uint32_t x, uint32_t n, const uint8_t *bytes)
{
    Group *g = ctx;
    if (!y && !x) for (uint32_t i = 0; i < 3; ++i)
        assert(bytes[2*i] + 256u * bytes[2*i+1] == 2734);
    g->staged += n * 6u;
    return 0;
}

static int commit(void *ctx)
{
    Group *g = ctx;
    assert(g->staged == g->size);
    ++g->commits;
    return 0;
}

static void abort_group(void *ctx) { ++((Group *)ctx)->aborts; }
static int stop_group(void *ctx) { Group *g = ctx; return g->cancel && g->staged; }

static void test_group(const uint8_t *stream)
{
    Group g = {.stream = stream, .count = 4};
    const nefx_sink out = {&g, begin, stage, commit, abort_group};
    const nefx_observer watch = {&g, stop_group, NULL};
    /* Synthetic geometry only. The last nine lines are absent from frame 0's crop. */
    nefx_job job = {.width = PXS_HE_WIDTH, .height = PXS_HE_HEIGHT, .frame_count = 4,
        .sample_bits = 14, .layout = NEFX_LAYOUT_RGB, .shift = {{0,0}, {1,0}, {0,9}, {1,9}}};
    uint64_t sizes[4] = {FIX_STRIP + LENGTH, FIX_STRIP + LENGTH, FIX_STRIP + LENGTH, FIX_STRIP + LENGTH};
    nefx_workspace *work = malloc(sizeof(*work));
    pxs_he_input input = {&g, read_input, sizes, malloc(4 * sizeof(pxs_he_workspace)), 4};
    assert(work && input.streams);
    assert(pxs_he_merge(&job, &input, &out, &watch, NULL) == NEFX_INVALID_ARGUMENT);
    --input.count;
    assert(pxs_he_merge(&job, &input, &out, &watch, work) == NEFX_INVALID_ARGUMENT);
    ++input.count;
    g.ordinal = 1;
    assert(pxs_he_merge(&job, &input, &out, &watch, work) == NEFX_UNSUPPORTED_FORMAT);
    assert(!g.starts && !g.aborts);
    g.ordinal = 0;
    g.cancel = 1;
    assert(pxs_he_merge(&job, &input, &out, &watch, work) == NEFX_CANCELLED);
    assert(g.aborts == 1 && !g.commits && g.staged && g.staged < g.size);
    g.cancel = 0;
    g.staged = 0;
    g.tail = 1;
    assert(pxs_he_merge(&job, &input, &out, &watch, work) == NEFX_READ_FAILED);
    assert(g.staged == g.size && g.aborts == 2 && !g.commits);
    g.tail = 0;
    assert(pxs_he_merge(&job, &input, &out, &watch, work) == NEFX_OK);
    assert(g.size == 6063u * 4031u * 6u && g.commits == 1 && g.aborts == 2 && g.starts == 3);
    free(input.streams);
    free(work);
    puts("PASS NEF / HE / RGB: workspace limit, group check, abort, tail and full output");
}

static void synthetic(pxs_he_workspace *w)
{
    uint8_t head[149];
    he_header_fixture(head, LENGTH);
    pxs_nef_frame f = {.width = 6064, .height = 4040, .strip = 4096, .length = LENGTH};
    uint8_t prefix[] = {255,32,0,4,0,0, 0,BLOCK >> 8,(uint8_t)BLOCK, 0,0, 255,255,255,255,255,255,192};
    uint8_t body[BLOCK + 2] = {[BLOCK] = 255,17};
    for (uint32_t k = 0; k < 8; ++k) {
        memset(body + 19u*k + 7, 255, 12);
        if (k == 2 || k == 6) body[19u*k + 18] = 254;
    }
    assert(pxs_he_start(NULL, &f) == PXS_HE_INVALID);
    f.strip = UINT32_MAX - LENGTH + 1u;
    assert(pxs_he_start(w, &f) == PXS_HE_INVALID);
    f.strip = 4096;
    ++f.width;
    assert(pxs_he_start(w, &f) == PXS_HE_INVALID);
    --f.width;
    assert(pxs_he_start(w, &f) == PXS_HE_MORE);
    assert(pxs_he_feed(w, head, sizeof(head) - 1u) == PXS_HE_INVALID);
    assert(pxs_he_feed(w, head, sizeof(head)) == PXS_HE_INVALID);
    const uint32_t corrupt[] = {0, 6, 40, 42, 50, 58, 83, 97, 120, 149, 154, 155, 158, 159, 160,
                                167, 168, 170, 173, 174, 319};
    uint8_t *stream = malloc(LENGTH);
    assert(stream);
    memcpy(stream, head, sizeof(head));
    uint32_t n = sizeof(head);
    for (uint32_t i = 0; i < 1010; ++i) {
        uint32_t skip = i % 16u ? 6u : 0u;
        prefix[5] = (uint8_t)(i / 16u);
        memcpy(stream + n, prefix + skip, sizeof(prefix) - skip);
        n += (uint32_t)sizeof(prefix) - skip;
        memcpy(stream + n, body, BLOCK);
        n += BLOCK;
    }
    assert(n == LENGTH - 2);
    memcpy(stream + n, body + BLOCK, 2);
    uint8_t *detail = stream + n - BLOCK + 7u * 19u;
    memcpy(detail, "\x00\x00\x10\x00\x01\x00\x01\x7f", 8);
    memcpy(detail + 19, "\xe0\x00\x88\x80\x80", 5); /* depth 3, magnitude 7, negative */
    static const uint16_t corner[5][6] = {
        {2734,2737,2734,2736,2734,2734}, {2733,2733,2734,2734,2734,2734},
        {2733,2740,2733,2737,2734,2734}, {2736,2736,2736,2735,2735,2734},
        {2739,2720,2738,2727,2736,2735}
    };
    for (uint32_t i = 0; i < sizeof(corrupt) / sizeof(*corrupt); ++i) {
        stream[corrupt[i]] ^= 255;
        int rc = pxs_he_start(w, &f);
        while (rc == PXS_HE_MORE) {
            assert(w->offset >= f.strip && w->offset <= f.strip + LENGTH - w->bytes);
            rc = pxs_he_feed(w, stream + (w->offset - f.strip), w->bytes);
        }
        assert(rc == PXS_HE_INVALID);
        stream[corrupt[i]] ^= 255;
    }
    /* A complete header alone cannot authorize a short precinct payload. */
    assert(pxs_he_start(w, &f) == PXS_HE_MORE);
    assert(pxs_he_feed(w, stream, 149) == PXS_HE_MORE);
    assert(pxs_he_feed(w, stream + 149, 18) == PXS_HE_MORE);
    assert(pxs_he_feed(w, stream + 167, PXS_NEF_CHUNK) == PXS_HE_MORE);
    assert(pxs_he_feed(w, stream + 167 + PXS_NEF_CHUNK, w->bytes - 1u) == PXS_HE_INVALID);
    assert(pxs_he_advance(w) == PXS_HE_INVALID);
    for (int bad_tail = 1; bad_tail >= 0; --bad_tail) {
        stream[LENGTH - 1] = bad_tail ? 0 : 17;
        uint32_t y = 0, off = f.strip;
        int rc = pxs_he_start(w, &f);
        while (rc == PXS_HE_MORE || rc == PXS_HE_ROW) {
            if (rc == PXS_HE_MORE) {
                assert(w->offset == off && w->bytes && w->bytes <= PXS_NEF_CHUNK);
                assert(w->bytes <= f.strip + LENGTH - off);
                off += w->bytes;
                rc = pxs_he_feed(w, stream + (w->offset - f.strip), w->bytes);
            } else {
                assert(w->row == y && y < PXS_HE_HEIGHT);
                for (uint32_t x = 0; x < PXS_HE_WIDTH; ++x)
                    assert(w->samples[x] == (y >= 4035 && x < 6 ? corner[y - 4035][x] : 2734));
                ++y;
                rc = pxs_he_advance(w);
            }
        }
        assert(off == f.strip + LENGTH);
        if (bad_tail) assert(rc == PXS_HE_INVALID && y < 4040);
        else assert(rc == PXS_HE_DONE && y == 4040);
        assert(pxs_he_advance(w) == PXS_HE_INVALID);
    }
    test_group(stream);
    free(stream);
    puts("PASS HE signed detail, slices, bounds, short read, corrupt packets and end marker");
}

int main(int argc, char **argv)
{
    pxs_he_workspace *w = malloc(sizeof(*w));
    assert(w && sizeof(*w) <= 256u * 1024u);
    memset(w, 0xa5, sizeof(*w));
    if (argc > 1) sample(w, argv[1], argc > 2 ? argv[2] : NULL);
    else synthetic(w);
    printf("PASS HE workspace %zu bytes\n", sizeof(*w));
    free(w);
    return 0;
}
