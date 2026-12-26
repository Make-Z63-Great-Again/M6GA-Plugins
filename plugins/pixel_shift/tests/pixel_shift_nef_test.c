#include "pixel_shift_nef.h"
#include "pixel_shift_nef_fixture.h"
#include <assert.h>
#include <stdio.h>

static int read_fixture(pxs_nef_frame *f)
{
    pxs_nef_probe p;
    int rc = pxs_nef_start(&p, FIX_SIZE);
    for (uint32_t i = 0; rc == PXS_NEF_MORE; ++i) {
        assert(i < 15u && p.bytes && p.bytes <= PXS_NEF_CHUNK && p.offset <= FIX_SIZE - p.bytes);
        pxs_nef_probe short_read = p;
        assert(pxs_nef_feed(&short_read, nef + p.offset, p.bytes - 1u) == PXS_NEF_INVALID);
        assert(pxs_nef_feed(&short_read, nef + p.offset, p.bytes) == PXS_NEF_INVALID);
        rc = pxs_nef_feed(&p, nef + p.offset, p.bytes);
    }
    if (rc == PXS_NEF_READY) *f = p.frame;
    return rc;
}

static void test_inputs(void)
{
    pxs_nef_probe p;
    assert(pxs_nef_start(&p, 767) == PXS_NEF_INVALID);
    assert(pxs_nef_start(&p, (uint64_t)UINT32_MAX + 1) == PXS_NEF_INVALID);
    pxs_nef_frame f;
    make_nef(4, 1);
    assert(read_fixture(&f) == PXS_NEF_READY && f.strip == FIX_STRIP && f.iso == 160u);
    const uint32_t corrupt[] = { 0, 4, 10, 200, 220, 240, 260, FIX_NOTE, FIX_DATA,
        FIX_DATA + 1600, FIX_DATA + 1760, FIX_CFA + 10, FIX_CFA + 46, FIX_CFA + 58, FIX_CFA + 154,
        FIX_STRIP, FIX_STRIP + 45, FIX_STRIP + 51, FIX_STRIP + 83, FIX_STRIP + 120,
        FIX_STRIP + 153, FIX_SIZE - 1 };
    for (size_t i = 0; i < sizeof(corrupt)/sizeof(*corrupt); ++i) {
        make_nef(4, 1);
        nef[corrupt[i]] ^= 0xff;
        assert(read_fixture(&f) == PXS_NEF_INVALID);
    }
    make_nef(4, 1);
    word(FIX_DATA + 66, 1599u); /* Overlap with the burst record. */
    assert(read_fixture(&f) == PXS_NEF_INVALID);
    make_nef(4, 1);
    word(FIX_DATA + 66, 1763u); /* Valid file offset, beyond the MakerNote. */
    assert(read_fixture(&f) == PXS_NEF_INVALID);
    make_nef(4, 1);
    word(FIX_CFA + 82, UINT32_MAX - 42u);
    assert(read_fixture(&f) == PXS_NEF_INVALID);
    make_nef(4, 1);
    word(1004, 0);
    assert(read_fixture(&f) == PXS_NEF_INVALID);
    make_nef(4, 1);
    word(22, 271u | (2u << 16));
    assert(read_fixture(&f) == PXS_NEF_INVALID);

    for (uint32_t group = 4; group <= 32; group *= 2) {
        pxs_nef_burst burst = {0};
        nefx_job job;
        for (uint32_t i = group; i > 0; --i) {
            assert(!pxs_nef_job(&burst, &job));
            make_nef(group, i);
            assert(read_fixture(&f) == PXS_NEF_READY);
            assert(pxs_nef_add(&burst, &f, group) == (i == 1 ? PXS_NEF_READY : PXS_NEF_MORE));
            assert(pxs_nef_add(&burst, &f, group) == PXS_NEF_INVALID);
        }
        assert(pxs_nef_job(&burst, &job));
        /* C2.01 command positions in tenths of a pixel, independent of input order. */
        static const int8_t xy[32][2] = {
            {0,0},{10,0},{10,-10},{0,-10}, {5,0},{15,0},{15,-10},{5,-10},
            {5,-5},{15,-5},{15,-15},{5,-15}, {0,-5},{10,-5},{10,-15},{0,-15},
            {0,-20},{10,-20},{10,-30},{0,-30}, {5,-20},{15,-20},{15,-30},{5,-30},
            {5,-25},{15,-25},{15,-35},{5,-35}, {0,-25},{10,-25},{10,-35},{0,-35}
        };
        const int32_t scale = group < 16 ? 1 : 2;
        for (uint32_t i = 0; i < group; ++i) {
            uint32_t k = group == 8 && i >= 4 ? i + 12 : i;
            assert(job.shift[i].dx * 10 == -xy[k][0] * scale);
            assert(job.shift[i].dy * 10 == xy[k][1] * scale);
        }
        nefx_output image;
        assert(nefx_merge_plan(&job, &image) == NEFX_OK && image.channels == 3);
        assert(image.ref_x == (uint32_t)scale);
        assert(image.ref_y == (group == 8 || group == 32 ? 3u : 1u) * (uint32_t)scale);
        assert(image.width == (uint32_t)scale * 6063u && image.height == (uint32_t)scale * 4040u - image.ref_y);
    }
    pxs_nef_burst burst = {0};
    make_nef(4, 1);
    word(FIX_DATA + 1764, 0u); /* An ordinary burst can have 0x56 byte 12 set. */
    assert(read_fixture(&f) == PXS_NEF_READY && pxs_nef_add(&burst, &f, 4) == PXS_NEF_INVALID);
    make_nef(8, 5);
    nef[FIX_DATA + 1765] = 5; /* Eight-shot groups use 1..4, 17..20. */
    assert(read_fixture(&f) == PXS_NEF_READY && pxs_nef_add(&burst, &f, 8) == PXS_NEF_INVALID);
    make_nef(8, 1);
    assert(read_fixture(&f) == PXS_NEF_READY && pxs_nef_add(&burst, &f, 4) == PXS_NEF_INVALID);
    make_nef(4, 1);
    assert(read_fixture(&f) == PXS_NEF_READY);
    assert(pxs_nef_add(&burst, &f, 4) == PXS_NEF_MORE);
    make_nef(4, 2);
    assert(read_fixture(&f) == PXS_NEF_READY);
    const pxs_nef_frame b = f;
    assert(pxs_nef_add(&burst, &f, 8) == PXS_NEF_INVALID);
#define REJECT(change) do { f = b; change; assert(pxs_nef_add(&burst, &f, 4) == PXS_NEF_INVALID); } while (0)
    REJECT(f.burst = 0); REJECT(++f.burst); REJECT(f.ordinal = 0); REJECT(f.ordinal = 5);
    REJECT(++f.shutter); REJECT(++f.body[0]); REJECT(++f.iso); REJECT(++f.exposure[0]);
    REJECT(++f.aperture[1]); REJECT(++f.focal[1]); REJECT(++f.black[0]); REJECT(++f.crop[1]);
    REJECT(f.shift_mode = 0); REJECT(f.shift_mode = 5); REJECT(f.shift_code = 1);
    REJECT(++f.width); REJECT(++f.orientation); REJECT(++f.length);
#undef REJECT
    assert(burst.seen == 1 && pxs_nef_add(&burst, &b, 4) == PXS_NEF_MORE);
    puts("PASS bounded NEF reads, bad offsets, short replies and burst exclusions");
}

static int read_sample(const char *path)
{
    FILE *file;
    long end;
    pxs_nef_probe probe;
    uint8_t data[PXS_NEF_CHUNK];
    if (!(file = fopen(path, "rb"))) return 2;
    if (fseek(file, 0, SEEK_END) || (end = ftell(file)) < 0 || fseek(file, 0, SEEK_SET)) return 3;
    assert(pxs_nef_start(&probe, (uint64_t)end) == PXS_NEF_MORE);
    for (;;) {
        assert(probe.bytes <= sizeof(data));
        assert(fseek(file, (long)probe.offset, SEEK_SET) == 0);
        assert(fread(data, 1, probe.bytes, file) == probe.bytes);
        int result = pxs_nef_feed(&probe, data, probe.bytes);
        if (result == PXS_NEF_READY) break;
        assert(result == PXS_NEF_MORE);
    }
    assert(probe.frame.width == 6064u && probe.frame.height == 4040u);
    assert(probe.frame.strip > 0u && probe.frame.length > 0u);
    assert(probe.frame.iso > 0u && probe.frame.exposure[1] > 0u);
    printf("%u %u %u %u %u\n", probe.frame.width, probe.frame.height, probe.frame.strip,
           probe.frame.length, probe.frame.iso);
    fclose(file);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 1) test_inputs();
    for (int i = 1; i < argc; ++i) {
        int result = read_sample(argv[i]);
        if (result) return result;
    }
    return 0;
}
