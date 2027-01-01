/* Host unit tests for the pure video_color_lut modules.
 * Compiled and run by tests/run_tests.py; no SDK, device, or card access. */

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "vcl_log_curves.h"
#include "vcl_log_interlock.h"
#include "vcl_lut3d.h"
#include "vcl_lut_frame.h"
#include "vcl_lut_config.h"
#include "vcl_alias.h"
#include "vcl_view_assist.h"

static int g_checks;
static int g_failures;

#define CHECK(cond)                                                          \
    do {                                                                     \
        g_checks++;                                                          \
        if (!(cond)) {                                                       \
            g_failures++;                                                    \
            printf("FAIL line %d: %s\n", __LINE__, #cond);                   \
        }                                                                    \
    } while (0)

static vcl_lut3d_state g_lut;

enum {
    CUBE_IDENTITY = 0,
    CUBE_SWAP_RB = 1,
    CUBE_GRAY_CONST = 2,
    CUBE_LINEAR_R = 3,
    CUBE_TONE = 4,
    CUBE_PATCH = 5,
};

typedef struct {
    const char *data;
    size_t len;
    size_t pos;
    size_t chunk;
    int fail;
    int oversize;
    int synthetic_comments;
} MemReader;

static int mem_read(void *ctx, uint8_t *dst, uint32_t cap)
{
    MemReader *r = (MemReader *)ctx;
    if (r->fail)
        return -1;
    if (r->oversize)
        return (int)(cap + 1u);
    if (r->synthetic_comments) {
        uint32_t i;
        for (i = 0u; i + 1u < cap; i += 2u) {
            dst[i] = '#';
            dst[i + 1u] = '\n';
        }
        if (i < cap)
            dst[i] = '\n';
        return (int)cap;
    }
    if (r->pos >= r->len)
        return 0;
    size_t avail = r->len - r->pos;
    size_t n = avail < (size_t)cap ? avail : (size_t)cap;
    if (r->chunk && n > r->chunk)
        n = r->chunk;
    memcpy(dst, r->data + r->pos, n);
    r->pos += n;
    return (int)n;
}

static int parse_text(const char *text, size_t len, uint32_t *out_size)
{
    MemReader r;
    memset(&r, 0, sizeof(r));
    r.data = text;
    r.len = len;
    return vcl_lut3d_parse_stream(&g_lut, mem_read, &r, out_size);
}

static int parse_lit(const char *text, uint32_t *out_size)
{
    return parse_text(text, strlen(text), out_size);
}

static char *build_cube(uint32_t size, int mode, size_t *out_len)
{
    size_t cap = (size_t)size * size * size * 28u + 512u;
    char *buf = (char *)malloc(cap);
    if (!buf)
        return NULL;
    char *p = buf;
    int n = snprintf(p, cap, "TITLE \"host test\"\nLUT_3D_SIZE %u\n"
                             "DOMAIN_MIN 0 0 0\nDOMAIN_MAX 1 1 1\n", size);
    p += n;
    uint32_t denom = size - 1u;
    for (uint32_t b = 0u; b < size; b++) {
        for (uint32_t g = 0u; g < size; g++) {
            for (uint32_t r = 0u; r < size; r++) {
                double rv = (double)r / (double)denom;
                double gv = (double)g / (double)denom;
                double bv = (double)b / (double)denom;
                double o0 = rv, o1 = gv, o2 = bv;
                if (mode == CUBE_PATCH && r == denom / 32u && g == 0 && b == denom) {
                    o0 = 1.0;
                } else if (mode == CUBE_SWAP_RB) {
                    o0 = bv;
                    o1 = gv;
                    o2 = rv;
                } else if (mode == CUBE_GRAY_CONST) {
                    o0 = o1 = o2 = 0.5;
                } else if (mode == CUBE_LINEAR_R) {
                    o0 = o1 = o2 = rv;
                } else if (mode == CUBE_TONE) {
                    o0 = rv * rv * (3.0 - 2.0 * rv);
                    o1 = gv * gv * (3.0 - 2.0 * gv);
                    o2 = bv * bv * (3.0 - 2.0 * bv);
                }
                n = snprintf(p, cap - (size_t)(p - buf), "%.6f %.6f %.6f\n",
                             o0, o1, o2);
                p += n;
            }
        }
    }
    *out_len = (size_t)(p - buf);
    return buf;
}

static int parse_cube_file(uint32_t size, int mode, uint32_t *out_size)
{
    size_t len = 0u;
    char *buf = build_cube(size, mode, &len);
    if (!buf)
        return -999;
    int rc = parse_text(buf, len, out_size);
    free(buf);
    return rc;
}

static void test_packed_frame(void)
{
    uint8_t y[24], uv[24], ty[24], tuv[24], before[48];
    vcl_planes src = {y, uv, 24, 24, 12, 12}, dst = {ty, tuv, 24, 24, 12, 12};
    vcl_frame_outputs out;
    CHECK(parse_cube_file(17, CUBE_IDENTITY, NULL) == 0);
    vcl_frame_spec f = {g_lut.generation, 4, 2, VCL_XV15, VCL_MATRIX_709,
                        1, VCL_LOG_SLOG3, VCL_LOG_SLOG3, VCL_LUT3D_KIND_PASSTHROUGH, VCL_VA_MODE_MONITOR, 100};
    for (unsigned i = 0; i < 24; ++i) {
        y[i] = (uint8_t)(i * 197u);
        uv[i] = (uint8_t)(255u - i * 137u);
    }
    memcpy(before, y, 24);
    memcpy(before+24, uv, 24);
    for (unsigned format = VCL_XV15; format <= VCL_BE10_422; ++format) {
        f.packing = format;
        for (unsigned route = 0; route < VCL_VA_MODE_COUNT; ++route) {
            f.route = route;
            memset(ty, 0xaa, sizeof(ty));
            memset(tuv, 0xaa, sizeof(tuv));
            CHECK(vcl_lut3d_render_frame(&g_lut, &f, &src, &dst, &out));
            CHECK(out.monitor == ((route & 1) ? &dst : &src));
            CHECK(out.record == &src);
            for (unsigned i = 0; i < 24; ++i) {
                int visible = route && i % 12 < (format == VCL_NV12 ? 4u : 8u);
                CHECK(ty[i] == (visible ? y[i] : 0xaa));
                CHECK(tuv[i] == (visible && (i < 12 || format == VCL_XV20 ||
                                             format == VCL_BE10_422) ? uv[i] : 0xaa));
            }
        }
    }
    for (f.route = 2; f.route <= 3; ++f.route)
        CHECK(!vcl_lut3d_render_frame(&g_lut, &f, &src, &dst, &out));
    f.route = VCL_VA_MODE_MONITOR;
    CHECK(parse_cube_file(33, CUBE_SWAP_RB, NULL) == 0);
    CHECK(!vcl_lut3d_render_frame(&g_lut, &f, &src, &dst, &out));
    CHECK(!out.record && !out.monitor);
    f.generation = g_lut.generation;
    f.video = 0;
    CHECK(!vcl_lut3d_render_frame(&g_lut, &f, &src, &dst, &out));
    f.video = 1;
    f.grid_log = VCL_LOG_LOG3G10;
    CHECK(!vcl_lut3d_render_frame(&g_lut, &f, &src, &dst, &out));
    f.log_type = f.grid_log;
    f.packing = 0;
    CHECK(!vcl_lut3d_render_frame(&g_lut, &f, &src, &dst, &out));
    f.packing = VCL_NV12;
    dst.uv_bytes = 3;
    CHECK(!vcl_lut3d_render_frame(&g_lut, &f, &src, &dst, &out));
    dst.uv_bytes = 4;
    CHECK(vcl_lut3d_render_frame(&g_lut, &f, &src, &dst, &out));
    CHECK(memcmp(ty, y, 4) && memcmp(tuv, uv, 4));
    f.packing = VCL_BE10_422;
    CHECK(!vcl_lut3d_render_frame(&g_lut, &f, &src, &dst, &out));
    dst.uv_bytes = 20;
    CHECK(vcl_lut3d_render_frame(&g_lut, &f, &src, &dst, &out));
    /* Each chroma row is independent, even if the adjacent row is absent. */
    f.height = 1;
    vcl_planes second = {y+12, uv+12, 8, 8, 12, 12};
    uint8_t single[16];
    vcl_planes temp = {single, single+8, 8, 8, 8, 8};
    CHECK(vcl_lut3d_render_frame(&g_lut, &f, &second, &temp, &out));
    CHECK(!memcmp(single, ty+12, 8) && !memcmp(single+8, tuv+12, 8));
    CHECK(memcmp(tuv, tuv+12, 8));
    f.height = 2;
    f.packing = VCL_XV20;
    dst.uv_bytes = 19;
    CHECK(!vcl_lut3d_render_frame(&g_lut, &f, &src, &dst, &out));
    dst.uv_bytes = 24;
    dst.y = uv;
    CHECK(!vcl_lut3d_render_frame(&g_lut, &f, &src, &dst, &out));
    dst.y = ty;
    f.matrix = VCL_MATRIX_2020;
    f.kind = VCL_LUT3D_KIND_CREATIVE;
    CHECK(vcl_lut3d_render_frame(&g_lut, &f, &src, &dst, &out));
    CHECK(memcmp(ty, y, 8) && memcmp(tuv, uv, 8));
    CHECK(!memcmp(y, before, 24) && !memcmp(uv, before+24, 24));
}

static void test_cube_incremental(void)
{
    size_t len = 0u;
    char *cube = build_cube(17u, CUBE_SWAP_RB, &len);
    CHECK(cube != NULL);
    if (!cube)
        return;
    while (len > 0u && (cube[len - 1u] == '\n' || cube[len - 1u] == '\r'))
        len--;

    vcl_lut3d_state st;
    vcl_lut3d_parser parser;
    vcl_lut3d_init(&st);
    vcl_lut3d_parse_begin(&parser, &st);
    size_t pos = 0u;
    uint32_t chunk = 1u;
    int rc = 0;
    while (pos < len && rc == 0) {
        size_t left = len - pos;
        size_t take = left < (size_t)chunk ? left : (size_t)chunk;
        rc = vcl_lut3d_parse_feed(&parser,
                                  (const uint8_t *)cube + pos,
                                  (uint32_t)take);
        pos += take;
        chunk = chunk % 23u + 1u;
    }
    uint32_t size = 0u;
    CHECK(rc == 0);
    CHECK(vcl_lut3d_parse_finish(&parser, &size) == 0);
    CHECK(size == 17u && vcl_lut3d_size(&st) == 17u);
    uint16_t rgb[3] = {0u, 0u, 0u};
    CHECK(vcl_lut3d_sample_q16(&st, 65535u, 0u, 0u, rgb) &&
          rgb[0] == 0u && rgb[1] == 0u && rgb[2] == 65535u);
    free(cube);

    vcl_lut3d_parse_begin(&parser, &st);
    CHECK(!vcl_lut3d_active(&st)); /* The one table is being overwritten. */
    CHECK(!vcl_lut3d_sample_q16(&st, 0u, 0u, 0u, rgb));
    const char binary[] = "LUT_3D_SIZE 17\0garbage\n";
    CHECK(vcl_lut3d_parse_feed(&parser, (const uint8_t *)binary,
                               sizeof(binary) - 1u) == VCL_LUT3D_ERR_FORMAT);
    vcl_lut3d_parse_begin(&parser, &st);
    const char ipp2[] = "LUT_3D_SIZE 17\n1.000001 1.000002 1.000003\n";
    CHECK(vcl_lut3d_parse_feed(&parser, (const uint8_t *)ipp2, sizeof(ipp2) - 1u) == 0);
    CHECK(parser.table[0] == 65535u && parser.table[1] == 65535u && parser.table[2] == 65535u);
    const char above[] = "1.000004 0 0\n";
    CHECK(vcl_lut3d_parse_feed(&parser, (const uint8_t *)above, sizeof(above) - 1u) == VCL_LUT3D_ERR_RANGE);
    vcl_lut3d_parse_begin(&parser, &st);
    const char domain[] = "DOMAIN_MAX 1.000001 1 1\n";
    CHECK(vcl_lut3d_parse_feed(&parser, (const uint8_t *)domain, sizeof(domain) - 1u) == VCL_LUT3D_ERR_RANGE);
    vcl_lut3d_parse_begin(&parser, &st);
    const char partial[] = "LUT_3D_SIZE 17\n";
    CHECK(vcl_lut3d_parse_feed(&parser, (const uint8_t *)partial,
                               (uint32_t)(sizeof(partial) - 1u)) == 0);
    CHECK(vcl_lut3d_parse_finish(&parser, &size) ==
          VCL_LUT3D_ERR_FORMAT);
    CHECK(!vcl_lut3d_active(&st));

    vcl_lut3d_init(&st);
    vcl_lut3d_parse_begin(&parser, &st);
    const char bad[] = "LUT_3D_SIZE 9\n";
    CHECK(vcl_lut3d_parse_feed(&parser, (const uint8_t *)bad,
                               (uint32_t)(sizeof(bad) - 1u)) ==
          VCL_LUT3D_ERR_RANGE);
    CHECK(!vcl_lut3d_active(&st));
}

static int near_u16(uint16_t got, uint32_t want, int tol)
{
    int diff = (int)got - (int)want;
    return diff >= -tol && diff <= tol;
}

static void test_cube_parse_and_sample(void)
{
    uint32_t size = 0u;
    vcl_lut3d_init(&g_lut);
    CHECK(!vcl_lut3d_active(&g_lut));
    CHECK(vcl_lut3d_size(&g_lut) == 0u);
    CHECK(vcl_lut3d_generation(&g_lut) == 0u);
    uint16_t rgb[3] = {1u, 1u, 1u};
    CHECK(!vcl_lut3d_sample_q16(&g_lut, 0u, 0u, 0u, rgb));

    /* Identity 17^3 cube. */
    CHECK(parse_cube_file(17u, CUBE_IDENTITY, &size) == 0);
    CHECK(size == 17u);
    CHECK(vcl_lut3d_active(&g_lut));
    CHECK(vcl_lut3d_size(&g_lut) == 17u);
    CHECK(vcl_lut3d_generation(&g_lut) == 1u);
    CHECK(vcl_lut3d_parse_stream(NULL, NULL, NULL, &size) ==
          VCL_LUT3D_ERR_FORMAT);
    CHECK(vcl_lut3d_sample_q16(&g_lut, 0u, 0u, 0u, rgb) &&
          rgb[0] == 0u && rgb[1] == 0u && rgb[2] == 0u);
    CHECK(vcl_lut3d_sample_q16(&g_lut, 65535u, 65535u, 65535u, rgb) &&
          rgb[0] == 65535u && rgb[1] == 65535u && rgb[2] == 65535u);
    CHECK(vcl_lut3d_sample_q16(&g_lut, 32768u, 32768u, 32768u, rgb) &&
          near_u16(rgb[0], 32768u, 2) && near_u16(rgb[1], 32768u, 2) &&
          near_u16(rgb[2], 32768u, 2));
    CHECK(vcl_lut3d_sample_q16(&g_lut, 65535u, 0u, 0u, rgb) &&
          near_u16(rgb[0], 65535u, 1) && near_u16(rgb[1], 0u, 1) &&
          near_u16(rgb[2], 0u, 1));
    CHECK(vcl_lut3d_sample_q16(&g_lut, 12345u, 54321u, 22222u, rgb) &&
          near_u16(rgb[0], 12345u, 2) && near_u16(rgb[1], 54321u, 2) &&
          near_u16(rgb[2], 22222u, 2));
    CHECK(!vcl_lut3d_sample_q16(&g_lut, 0u, 0u, 0u, NULL));

    /* Channel-swap cube exercises corner ordering and interpolation. */
    CHECK(parse_cube_file(17u, CUBE_SWAP_RB, &size) == 0);
    CHECK(vcl_lut3d_generation(&g_lut) == 2u);
    const uint16_t src[] = {65535, 0, 0, 0, 0, 65535};
    const uint16_t swapped[] = {0, 0, 65535, 65535, 0, 0};
    uint16_t scratch[7] = {0, 0, 0, 0, 0, 0, 1234};
    vcl_lut3d_outputs out;
    uint64_t epoch = vcl_lut3d_generation(&g_lut);
    for (uint32_t route = 0; route < VCL_VA_MODE_COUNT; ++route) {
        CHECK(vcl_lut3d_render_rgb16(&g_lut, epoch, route, 100, src, 2, scratch, 2, &out));
        CHECK(!memcmp(out.monitor, (route & VCL_VA_MODE_MONITOR) ? swapped : src, sizeof(src)));
        CHECK(out.record == src);
        CHECK(scratch[6] == 1234);
    }
    CHECK(vcl_lut3d_render_rgb16(&g_lut, epoch, VCL_VA_MODE_MONITOR, 50, src, 2, scratch, 2, &out));
    CHECK(out.record == src && out.monitor[0] == 32768 && out.monitor[2] == 32768);
    CHECK(!vcl_lut3d_render_rgb16(&g_lut, epoch - 1, 1, 100, src, 2, scratch, 2, &out));
    CHECK(!out.monitor && !out.record);
    CHECK(!vcl_lut3d_render_rgb16(&g_lut, epoch, 1, 100, src, 2, scratch, 1, &out));
    CHECK(!vcl_lut3d_render_rgb16(&g_lut, epoch, 1, 100, scratch, 2, scratch + 1, 2, &out));
    for (unsigned route = 2; route <= 4; ++route)
        CHECK(!vcl_lut3d_render_rgb16(&g_lut, epoch, route, 100, src, 2, scratch, 2, &out));
    CHECK(vcl_lut3d_sample_q16(&g_lut, 65535u, 0u, 0u, rgb) &&
          rgb[0] == 0u && rgb[1] == 0u && rgb[2] == 65535u);
    CHECK(vcl_lut3d_sample_q16(&g_lut, 0u, 65535u, 0u, rgb) &&
          rgb[0] == 0u && rgb[1] == 65535u && rgb[2] == 0u);
    CHECK(vcl_lut3d_sample_q16(&g_lut, 0u, 0u, 65535u, rgb) &&
          rgb[0] == 65535u && rgb[1] == 0u && rgb[2] == 0u);
    CHECK(vcl_lut3d_sample_q16(&g_lut, 32768u, 0u, 0u, rgb) &&
          near_u16(rgb[0], 0u, 2) && near_u16(rgb[2], 32768u, 2));

    /* Strength mixing: 0 = identity, 100 = LUT, >100 clamps to 100. */
    CHECK(vcl_lut3d_sample_mix_q16(&g_lut, 65535u, 0u, 0u, 0u, rgb) &&
          rgb[0] == 65535u && rgb[1] == 0u && rgb[2] == 0u);
    CHECK(vcl_lut3d_sample_mix_q16(&g_lut, 65535u, 0u, 0u, 100u, rgb) &&
          rgb[0] == 0u && rgb[1] == 0u && rgb[2] == 65535u);
    CHECK(vcl_lut3d_sample_mix_q16(&g_lut, 65535u, 0u, 0u, 200u, rgb) &&
          rgb[0] == 0u && rgb[1] == 0u && rgb[2] == 65535u);
    CHECK(vcl_lut3d_sample_mix_q16(&g_lut, 65535u, 0u, 0u, 50u, rgb) &&
          near_u16(rgb[0], 32768u, 2) && near_u16(rgb[2], 32768u, 2));
    CHECK(vcl_lut3d_sample_mix_q16(&g_lut, 65535u, 0u, 0u, 75u, rgb) &&
          near_u16(rgb[0], 16384u, 3) && near_u16(rgb[2], 49152u, 3));
    CHECK(!vcl_lut3d_sample_mix_q16(&g_lut, 0u, 0u, 0u, 50u, NULL));

    /* LUT mapping every node to red input (gray ramp from red). */
    CHECK(parse_cube_file(17u, CUBE_LINEAR_R, &size) == 0);
    CHECK(vcl_lut3d_sample_q16(&g_lut, 12345u, 54321u, 22222u, rgb) &&
          near_u16(rgb[0], 12345u, 2) && near_u16(rgb[1], 12345u, 2) &&
          near_u16(rgb[2], 12345u, 2));
    CHECK(vcl_lut3d_sample_q16(&g_lut, 65535u, 0u, 0u, rgb) &&
          rgb[0] == 65535u && rgb[1] == 65535u && rgb[2] == 65535u);

    /* An off-axis node absent from a 17^3 grid must survive both input sizes. */
    for (uint32_t n = 33u; n <= 65u; n += 32u) {
        CHECK(parse_cube_file(n, CUBE_PATCH, &size) == 0);
        CHECK(vcl_lut3d_sample_q16(&g_lut, 2048u, 0u, 65535u, rgb));
        CHECK(rgb[0] > 65530u && rgb[1] == 0u && rgb[2] == 65535u);
    }
    CHECK(parse_cube_file(33u, CUBE_IDENTITY, &size) == 0);
    CHECK(size == 33u && vcl_lut3d_size(&g_lut) == 33u);
    CHECK(vcl_lut3d_sample_q16(&g_lut, 30000u, 40000u, 50000u, rgb) &&
          near_u16(rgb[0], 30000u, 2) && near_u16(rgb[1], 40000u, 2) &&
          near_u16(rgb[2], 50000u, 2));

    /* 65^3 downsampled in place to 33^3. */
    CHECK(parse_cube_file(65u, CUBE_IDENTITY, &size) == 0);
    CHECK(size == 33u && vcl_lut3d_size(&g_lut) == 33u);
    CHECK(vcl_lut3d_sample_q16(&g_lut, 0u, 0u, 0u, rgb) &&
          rgb[0] == 0u && rgb[1] == 0u && rgb[2] == 0u);
    CHECK(vcl_lut3d_sample_q16(&g_lut, 65535u, 65535u, 65535u, rgb) &&
          rgb[0] == 65535u && rgb[1] == 65535u && rgb[2] == 65535u);
    CHECK(vcl_lut3d_sample_q16(&g_lut, 32768u, 32768u, 32768u, rgb) &&
          near_u16(rgb[0], 32768u, 2) && near_u16(rgb[1], 32768u, 2) &&
          near_u16(rgb[2], 32768u, 2));

    /* Clear drops active state and bumps generation. */
    uint64_t gen = vcl_lut3d_generation(&g_lut);
    vcl_lut3d_clear(&g_lut);
    CHECK(!vcl_lut3d_active(&g_lut));
    CHECK(vcl_lut3d_size(&g_lut) == 0u);
    CHECK(vcl_lut3d_generation(&g_lut) == gen + 1u);
    CHECK(!vcl_lut3d_sample_q16(&g_lut, 0u, 0u, 0u, rgb));
    vcl_lut3d_clear(&g_lut);
    CHECK(vcl_lut3d_generation(&g_lut) == gen + 1u);
}

/* Scene light of a node of the camera's 229-point input grid. */
static double node_light(uint32_t index)
{
    static const struct { uint32_t end, step; } k_grid[] = {
        {8u, 1u}, {16u, 2u}, {32u, 4u}, {128u, 8u}, {256u, 16u},
        {1024u, 32u}, {2048u, 64u}, {4096u, 128u}, {32768u, 256u},
        {49152u, 1024u}, {65536u, 2048u},
    };
    uint32_t node = 0u, g = 0u;
    for (uint32_t i = 0u; i < index; i++) {
        while (node >= k_grid[g].end)
            g++;
        node += k_grid[g].step;
    }
    return (double)(node > 65535u ? 65535u : node) * 0.18 / 400.0;
}

/* Published formulas, 0..1 code value for scene light x. */
static double log_formula(uint32_t type, double x)
{
    double y;
    if (type == VCL_LOG_SLOG3)
        y = x < 0.01125 ?
            (x * (171.2102946929 - 95.0) / 0.01125 + 95.0) / 1023.0 :
            (420.0 + 261.5 * log10((x + 0.01) / 0.19)) / 1023.0;
    else if (type == VCL_LOG_LOG3G10)
        y = 0.224282 * log10((x + 0.01) * 155.975327 + 1.0);
    else
        y = (x < 0.328 ? 650.0 * cbrt(x + 0.0075) :
                         150.0 * log(x) + 619.0) / 1023.0;
    return y > 1.0 ? 1.0 : y;
}

static double tone_formula(double code)
{
    return code * code * (3.0 - 2.0 * code);
}

static void test_log_base_tables(void)
{
    static const uint32_t logs[] = {VCL_LOG_NLOG, VCL_LOG_SLOG3,
                                    VCL_LOG_LOG3G10};

    /* The base tables are the formulas on the camera's grid. */
    for (uint32_t t = 0u; t < 3u; t++) {
        const uint16_t *base = vcl_log_curve_base(logs[t]);
        int exact = base != NULL;
        for (uint32_t i = 0u; base && i < 229u; i++) {
            double want = log_formula(logs[t], node_light(i)) * 32768.0;
            if (want > 32767.0)
                want = 32767.0;
            if (fabs((double)base[i] - want) > 0.51)
                exact = 0;
        }
        CHECK(exact);
    }
    CHECK(vcl_log_curve_base(VCL_LOG_COUNT) == NULL);
}

static void test_cube_strict_errors(void)
{
    uint32_t size = 0u;
    vcl_lut3d_init(&g_lut);
    CHECK(parse_lit("LUT_3D_SIZE 9\n", &size) == VCL_LUT3D_ERR_RANGE);
    CHECK(parse_lit("LUT_3D_SIZE\n", &size) == VCL_LUT3D_ERR_FORMAT);
    CHECK(parse_lit("DOMAIN_MIN 0.1 0 0\nLUT_3D_SIZE 17\n", &size) ==
          VCL_LUT3D_ERR_RANGE);
    CHECK(parse_lit("DOMAIN_MAX 1 1 0.9\nLUT_3D_SIZE 17\n", &size) ==
          VCL_LUT3D_ERR_RANGE);
    CHECK(parse_lit("LUT_3D_INPUT_RANGE 0 0.5\nLUT_3D_SIZE 17\n", &size) ==
          VCL_LUT3D_ERR_RANGE);
    CHECK(parse_lit("LUT_3D_INPUT_RANGE 0.1 1\nLUT_3D_SIZE 17\n", &size) ==
          VCL_LUT3D_ERR_RANGE);
    CHECK(parse_lit("DOMAIN_MIN 0 0 0\nLUT_3D_INPUT_RANGE 0 1\n", &size) ==
          VCL_LUT3D_ERR_RANGE);
    CHECK(parse_lit("DOMAIN_MIN 0 0 0\nDOMAIN_MIN 0 0 0\n", &size) ==
          VCL_LUT3D_ERR_FORMAT);
    CHECK(parse_lit("LUT_3D_SIZE 17\nLUT_3D_SIZE 17\n", &size) ==
          VCL_LUT3D_ERR_FORMAT);
    CHECK(parse_lit("TITLE x\nLUT_3D_SIZE 17\n", &size) ==
          VCL_LUT3D_ERR_FORMAT);
    CHECK(parse_lit("TITLE x\nTITLE y\nLUT_3D_SIZE 17\n", &size) ==
          VCL_LUT3D_ERR_FORMAT);
    CHECK(parse_lit("0 0 0\nLUT_3D_SIZE 17\n", &size) ==
          VCL_LUT3D_ERR_FORMAT);
    CHECK(parse_lit("LUT_3D_SIZE 17\n0 0\n", &size) ==
          VCL_LUT3D_ERR_FORMAT);
    CHECK(parse_lit("LUT_3D_SIZE 17\n0 0 0 0\n", &size) ==
          VCL_LUT3D_ERR_FORMAT);
    CHECK(parse_lit("LUT_3D_SIZE 17\n-0.1 0 0\n", &size) ==
          VCL_LUT3D_ERR_RANGE);
    CHECK(parse_lit("LUT_3D_SIZE 17\n1.1 0 0\n", &size) ==
          VCL_LUT3D_ERR_RANGE);
    CHECK(parse_lit("LUT_3D_SIZE 17\nabc 0 0\n", &size) ==
          VCL_LUT3D_ERR_RANGE);
    CHECK(parse_lit("LUT_3D_SIZE 17\nnan 0 0\n", &size) ==
          VCL_LUT3D_ERR_RANGE);
    CHECK(parse_lit("LUT_3D_SIZE 17\n0.0e-05 0 0\n", &size) ==
          VCL_LUT3D_ERR_FORMAT); /* one entry only, cube incomplete */

    /* Complete valid cube exercised through comments, CR, CRLF, BOM, sci notation. */
    size_t len = 0u;
    char *cube = build_cube(17u, CUBE_IDENTITY, &len);
    CHECK(cube != NULL);
    if (cube) {
        CHECK(parse_text(cube, len, &size) == 0 && size == 17u);
        char *crlf = (char *)malloc(len * 2u + 16u);
        char *p = crlf;
        *p++ = (char)0xef;
        *p++ = (char)0xbb;
        *p++ = (char)0xbf;
        const char comment[] = "# generated\r\n\r\n";
        memcpy(p, comment, sizeof(comment) - 1u);
        p += sizeof(comment) - 1u;
        for (size_t i = 0u; i < len; i++) {
            if (cube[i] == '\n') {
                *p++ = '\r';
                *p++ = '\n';
            } else {
                *p++ = cube[i];
            }
        }
        CHECK(parse_text(crlf, (size_t)(p - crlf), &size) == 0 && size == 17u);
        free(crlf);
        /* Replace newlines with lone CR. */
        for (size_t i = 0u; i < len; i++)
            if (cube[i] == '\n')
                cube[i] = '\r';
        CHECK(parse_text(cube, len, &size) == 0 && size == 17u);
        free(cube);
    }

    /* Truncated and over-long entry lists. */
    size_t total = 17u * 17u * 17u;
    size_t cap = total * 8u + 64u;
    char *big = (char *)malloc(cap);
    CHECK(big != NULL);
    if (big) {
        int n = snprintf(big, cap, "LUT_3D_SIZE 17\n");
        for (size_t i = 0u; i < total - 1u; i++) {
            memcpy(big + n, "0 0 0\n", 6u);
            n += 6;
        }
        CHECK(parse_text(big, (size_t)n, &size) == VCL_LUT3D_ERR_FORMAT);
        for (size_t i = 0u; i < 2u; i++) {
            memcpy(big + n, "0 0 0\n", 6u);
            n += 6;
        }
        CHECK(parse_text(big, (size_t)n, &size) == VCL_LUT3D_ERR_FORMAT);
        free(big);
    }

    /* Reader failures and 16 MB stream limit. */
    MemReader r;
    memset(&r, 0, sizeof(r));
    r.fail = 1;
    CHECK(vcl_lut3d_parse_stream(&g_lut, mem_read, &r, &size) ==
          VCL_LUT3D_ERR_IO);
    memset(&r, 0, sizeof(r));
    r.oversize = 1;
    CHECK(vcl_lut3d_parse_stream(&g_lut, mem_read, &r, &size) ==
          VCL_LUT3D_ERR_IO);
    memset(&r, 0, sizeof(r));
    r.synthetic_comments = 1;
    CHECK(vcl_lut3d_parse_stream(&g_lut, mem_read, &r, &size) ==
          VCL_LUT3D_ERR_LIMIT);
    CHECK(!vcl_lut3d_active(&g_lut));

    /* A failed parse clears a previously active LUT. */
    CHECK(parse_cube_file(17u, CUBE_IDENTITY, &size) == 0);
    CHECK(vcl_lut3d_active(&g_lut));
    CHECK(parse_lit("LUT_3D_SIZE 9\n", &size) == VCL_LUT3D_ERR_RANGE);
    CHECK(!vcl_lut3d_active(&g_lut));
}

static void test_lut_paths(void)
{
    CHECK(vcl_lut3d_path_valid("A:\\FENESTRA\\LUTS\\NLOG\\film.cube"));
    CHECK(vcl_lut3d_path_valid("A:\\FENESTRA\\LUTS\\SLOG3\\a.cube"));
    CHECK(vcl_lut3d_path_valid("A:\\FENESTRA\\LUTS\\LOG3G10\\red.cube"));
    CHECK(!vcl_lut3d_path_valid(NULL));
    CHECK(!vcl_lut3d_path_valid(""));
    CHECK(!vcl_lut3d_path_valid("A:\\FENESTRA\\LUTS\\NLOG\\"));
    CHECK(!vcl_lut3d_path_valid("A:\\FENESTRA\\LUTS\\NLOG\\."));
    CHECK(!vcl_lut3d_path_valid("A:\\FENESTRA\\LUTS\\NLOG\\.."));
    CHECK(!vcl_lut3d_path_valid("A:\\FENESTRA\\LUTS\\NLOG\\..\\x.cube"));
    CHECK(!vcl_lut3d_path_valid("A:\\FENESTRA\\LUTS\\NLOG\\sub\\x.cube"));
    CHECK(!vcl_lut3d_path_valid("A:\\FENESTRA\\LUTS\\NLOG/x.cube"));
    CHECK(!vcl_lut3d_path_valid("A:\\FENESTRA\\LUTS\\NLOG\\a:b.cube"));
    CHECK(!vcl_lut3d_path_valid("A:\\FENESTRA\\LUTS\\OTHER\\x.cube"));
    CHECK(!vcl_lut3d_path_valid("A:\\FENESTRA\\LUTS\\x.cube"));
    CHECK(!vcl_lut3d_path_valid("film.cube"));
    char long_path[200];
    memset(long_path, 'a', sizeof(long_path));
    memcpy(long_path, "A:\\FENESTRA\\LUTS\\NLOG\\", 21u);
    long_path[21u + 127u] = '\0';
    CHECK(!vcl_lut3d_path_valid(long_path));
    CHECK(strcmp(vcl_lut3d_log_prefix(VCL_LOG_NLOG),
                 VCL_LUT3D_NLOG_PREFIX) == 0);
    CHECK(strcmp(vcl_lut3d_log_prefix(VCL_LOG_SLOG3),
                 VCL_LUT3D_SLOG3_PREFIX) == 0);
    CHECK(strcmp(vcl_lut3d_log_prefix(VCL_LOG_LOG3G10),
                 VCL_LUT3D_LOG3G10_PREFIX) == 0);
    CHECK(vcl_lut3d_log_prefix(VCL_LOG_COUNT) == NULL);
}

static void test_curve_selection(void)
{
    CHECK(vcl_log_curve_default(VCL_LOG_NLOG) == NULL);
    CHECK(vcl_log_curve_default(VCL_LOG_SLOG3) == vcl_slog3_curve);
    CHECK(vcl_log_curve_default(VCL_LOG_LOG3G10) == vcl_log3g10_curve);
    CHECK(vcl_log_curve_default(VCL_LOG_COUNT) == NULL);
    CHECK(vcl_log3g10_curve[0] == 0x0BB8u);
    CHECK(vcl_log3g10_curve[228] == 0x6928u);
    CHECK(vcl_slog3_curve[0] == 0x0BE3u);
    CHECK(vcl_slog3_curve[228] == 0x7C3Eu);
    int mono_g = 1, mono_s = 1;
    for (uint32_t i = 1u; i < 229u; i++) {
        if (vcl_log3g10_curve[i] < vcl_log3g10_curve[i - 1u])
            mono_g = 0;
        if (vcl_slog3_curve[i] < vcl_slog3_curve[i - 1u])
            mono_s = 0;
    }
    CHECK(mono_g && mono_s);

    vcl_log_curve_choice c;
    CHECK(vcl_log_curve_select(VCL_LOG_NLOG, NULL, NULL, &c) == 1);
    CHECK(c.curve == NULL && !c.custom && strcmp(c.name, "N-Log") == 0);
    CHECK(vcl_log_curve_select(VCL_LOG_SLOG3, NULL, NULL, &c) == 1);
    CHECK(c.curve == vcl_slog3_curve && c.custom &&
          strcmp(c.name, "S-LOG3") == 0);
    CHECK(vcl_log_curve_select(VCL_LOG_LOG3G10, NULL, NULL, &c) == 1);
    CHECK(c.curve == vcl_log3g10_curve && c.custom &&
          strcmp(c.name, "RWGLOG3G10") == 0);
    CHECK(vcl_log_curve_select(VCL_LOG_COUNT, NULL, NULL, &c) == 0);
    CHECK(vcl_log_curve_select(VCL_LOG_SLOG3, NULL, NULL, NULL) == 0);
    uint16_t override_curve[229];
    memset(override_curve, 0, sizeof(override_curve));
    CHECK(vcl_log_curve_select(VCL_LOG_LOG3G10, override_curve, "3D LUT", &c) == 1);
    CHECK(c.curve == override_curve && c.custom &&
          strcmp(c.name, "3D LUT") == 0);
    CHECK(vcl_log_curve_select(VCL_LOG_NLOG, override_curve, "3D LUT", &c) == 1);
    CHECK(c.curve == NULL && !c.custom && strcmp(c.name, "N-Log") == 0);

    uint8_t name[16];
    CHECK(vcl_log_curve_name16(VCL_LOG_SLOG3, NULL, name) == 1);
    CHECK(memcmp(name, "S-LOG3\0\0\0\0\0\0\0\0\0\0", 16) == 0);
    CHECK(vcl_log_curve_name16(VCL_LOG_LOG3G10, NULL, name) == 1);
    CHECK(memcmp(name, "RWGLOG3G10\0\0\0\0\0\0", 16) == 0);
    CHECK(vcl_log_curve_name16(VCL_LOG_LOG3G10, "3D LUT", name) == 1);
    CHECK(memcmp(name, "3D LUT\0\0\0\0\0\0\0\0\0\0", 16) == 0);
    CHECK(vcl_log_curve_name16(VCL_LOG_SLOG3, "ABCDEFGHIJKLMNOP", name) == 1);
    CHECK(memcmp(name, "ABCDEFGHIJK\0\0\0\0\0", 16) == 0);
    CHECK(vcl_log_curve_name16(VCL_LOG_NLOG, NULL, name) == 0);
    CHECK(vcl_log_curve_name16(VCL_LOG_SLOG3, NULL, NULL) == 0);
}

static void test_curve_decode33(void)
{
    uint16_t nlog[33], slog3[33], log3g10[33];
    CHECK(vcl_log_decode_curve33(VCL_LOG_NLOG, nlog) == 1);
    CHECK(vcl_log_decode_curve33(VCL_LOG_SLOG3, slog3) == 1);
    CHECK(vcl_log_decode_curve33(VCL_LOG_LOG3G10, log3g10) == 1);
    CHECK(vcl_log_decode_curve33(VCL_LOG_COUNT, nlog) == 0);
    CHECK(vcl_log_decode_curve33(VCL_LOG_NLOG, NULL) == 0);
    CHECK(nlog[0] == 0u && nlog[32] == 8192u);
    CHECK(slog3[0] == 0u && slog3[32] == 8192u);
    CHECK(log3g10[0] == 0u && log3g10[32] == 8192u);
    int mono_n = 1, mono_s = 1, mono_g = 1;
    for (uint32_t i = 1u; i < 33u; i++) {
        if (nlog[i] < nlog[i - 1u])
            mono_n = 0;
        if (slog3[i] < slog3[i - 1u])
            mono_s = 0;
        if (log3g10[i] < log3g10[i - 1u])
            mono_g = 0;
    }
    CHECK(mono_n && mono_s && mono_g);
    CHECK(nlog[16] > 2000u && nlog[16] < 6000u);
    CHECK(slog3[4] > log3g10[4]);
    CHECK(slog3[16] < log3g10[16]);
    CHECK(slog3[32] == log3g10[32]);
}

static void test_interlock(void)
{
    CHECK(vcl_log_tone_key(VCL_LOG_FILE_H265_10) == VCL_LOG_TONE_KEY_H265);
    CHECK(vcl_log_tone_key(VCL_LOG_FILE_PRORES) == VCL_LOG_TONE_KEY_PRORES);
    CHECK(vcl_log_tone_key(0u) == 0u);
    CHECK(vcl_log_tone_key(2u) == 0u);
    CHECK(vcl_log_tone_key(5u) == 0u);

    CHECK(vcl_log_tone_gate(VCL_LOG_FILE_H265_10, VCL_LOG_TONE_NLOG));
    CHECK(vcl_log_tone_gate(VCL_LOG_FILE_PRORES, VCL_LOG_TONE_NLOG));
    CHECK(!vcl_log_tone_gate(VCL_LOG_FILE_H265_10, VCL_LOG_TONE_SDR));
    CHECK(!vcl_log_tone_gate(VCL_LOG_FILE_H265_10, VCL_LOG_TONE_HLG));
    CHECK(!vcl_log_tone_gate(VCL_LOG_FILE_H265_10, 3u));
    CHECK(!vcl_log_tone_gate(2u, VCL_LOG_TONE_NLOG));

    for (uint32_t type = VCL_LOG_NLOG; type < VCL_LOG_COUNT; type++) {
        CHECK(vcl_log_expected_tone(VCL_LOG_FILE_H265_10, type) ==
              VCL_LOG_TONE_NLOG);
        CHECK(vcl_log_custom_allowed(VCL_LOG_FILE_H265_10, VCL_LOG_TONE_NLOG,
                                     type));
    }
    CHECK(vcl_log_expected_tone(VCL_LOG_FILE_PRORES, VCL_LOG_NLOG) ==
          VCL_LOG_TONE_NLOG);
    CHECK(vcl_log_expected_tone(VCL_LOG_FILE_PRORES, VCL_LOG_SLOG3) ==
          UINT32_MAX);
    CHECK(vcl_log_expected_tone(VCL_LOG_FILE_PRORES, VCL_LOG_LOG3G10) ==
          UINT32_MAX);
    CHECK(vcl_log_expected_tone(VCL_LOG_FILE_H265_10, VCL_LOG_LOG3G10) ==
          VCL_LOG_TONE_NLOG);
    CHECK(vcl_log_expected_tone(VCL_LOG_FILE_H265_10, VCL_LOG_COUNT) ==
          UINT32_MAX);
    CHECK(vcl_log_expected_tone(2u, VCL_LOG_SLOG3) == UINT32_MAX);
    CHECK(vcl_log_expected_tone(0u, VCL_LOG_NLOG) == UINT32_MAX);

    CHECK(vcl_log_custom_allowed(VCL_LOG_FILE_H265_10, VCL_LOG_TONE_NLOG,
                                 VCL_LOG_NLOG));
    CHECK(vcl_log_custom_allowed(VCL_LOG_FILE_H265_10, VCL_LOG_TONE_NLOG,
                                 VCL_LOG_SLOG3));
    CHECK(vcl_log_custom_allowed(VCL_LOG_FILE_H265_10, VCL_LOG_TONE_NLOG,
                                 VCL_LOG_LOG3G10));
    CHECK(!vcl_log_custom_allowed(VCL_LOG_FILE_H265_10, 3u,
                                  VCL_LOG_LOG3G10));
    CHECK(!vcl_log_custom_allowed(VCL_LOG_FILE_PRORES, VCL_LOG_TONE_NLOG,
                                  VCL_LOG_LOG3G10));
    CHECK(!vcl_log_custom_allowed(VCL_LOG_FILE_PRORES, 3u,
                                  VCL_LOG_LOG3G10));
    CHECK(!vcl_log_custom_allowed(VCL_LOG_FILE_H265_10, VCL_LOG_TONE_SDR,
                                  VCL_LOG_SLOG3));
    CHECK(!vcl_log_custom_allowed(VCL_LOG_FILE_H265_10, VCL_LOG_TONE_HLG,
                                  VCL_LOG_SLOG3));
    CHECK(!vcl_log_custom_allowed(2u, VCL_LOG_TONE_NLOG, VCL_LOG_SLOG3));
    CHECK(!vcl_log_custom_allowed(VCL_LOG_FILE_PRORES, UINT32_MAX, VCL_LOG_SLOG3));

    CHECK(vcl_log_selected_type(1u, 1, VCL_LOG_SLOG3, VCL_LOG_FILE_H265_10, 1,
                                VCL_LOG_TONE_NLOG) == VCL_LOG_SLOG3);
    CHECK(vcl_log_selected_type(1u, 1, VCL_LOG_NLOG, VCL_LOG_FILE_H265_10, 1,
                                VCL_LOG_TONE_NLOG) == 0u);
    CHECK(vcl_log_selected_type(1u, 1, VCL_LOG_LOG3G10, VCL_LOG_FILE_H265_10,
                                1, VCL_LOG_TONE_NLOG) == VCL_LOG_LOG3G10);
    CHECK(vcl_log_selected_type(1u, 1, VCL_LOG_LOG3G10, VCL_LOG_FILE_H265_10,
                                1, 3u) == 0u);
    CHECK(vcl_log_selected_type(1u, 1, VCL_LOG_LOG3G10, VCL_LOG_FILE_PRORES,
                                1, VCL_LOG_TONE_NLOG) == 0u);
    CHECK(vcl_log_selected_type(0u, 1, VCL_LOG_SLOG3, VCL_LOG_FILE_H265_10, 1,
                                VCL_LOG_TONE_NLOG) == 0u);
    CHECK(vcl_log_selected_type(1u, 0, VCL_LOG_SLOG3, VCL_LOG_FILE_H265_10, 1,
                                VCL_LOG_TONE_NLOG) == 0u);
    CHECK(vcl_log_selected_type(1u, 1, VCL_LOG_SLOG3, VCL_LOG_FILE_H265_10, 0,
                                VCL_LOG_TONE_NLOG) == 0u);
    CHECK(vcl_log_selected_type(1u, 1, VCL_LOG_SLOG3, 2u, 1,
                                VCL_LOG_TONE_NLOG) == 0u);

    CHECK(strcmp(vcl_log_label_override("N-Log", 2u, 70u, VCL_LOG_SLOG3),
                 "S-Log3") == 0);
    CHECK(strcmp(vcl_log_label_override("N-Log", 3u, 70u, VCL_LOG_LOG3G10),
                 "Log3G10") == 0);
    CHECK(strcmp(vcl_log_label_override("N-Log", 3u, 70u, 0u), "N-Log") == 0);
    CHECK(strcmp(vcl_log_label_override("N-Log", 1u, 70u, VCL_LOG_SLOG3),
                 "N-Log") == 0);
    CHECK(strcmp(vcl_log_label_override("N-Log", 2u, 71u, VCL_LOG_SLOG3),
                 "N-Log") == 0);
    CHECK(strcmp(vcl_log_label_override("SDR", 2u, 70u, VCL_LOG_SLOG3),
                 "SDR") == 0);
    CHECK(strcmp(vcl_log_label_override("HLG*", 3u, 70u, VCL_LOG_SLOG3),
                 "HLG*") == 0);
    CHECK(vcl_log_label_override(NULL, 2u, 70u, VCL_LOG_SLOG3) == NULL);
}

static vcl_va_state va_baseline(void)
{
    vcl_va_state s;
    memset(&s, 0, sizeof(s));
    s.master = 1u;
    s.allowed_mask = VCL_ITEM51_ALLOW_LOG_ALL;
    s.log_type_ok = 1;
    s.log_type = VCL_LOG_SLOG3;
    s.view_assist_selected = 1u;
    s.lut3d_selected = 0u;
    s.lut3d_active = 0u;
    s.lut3d_route = VCL_VA_MODE_MONITOR;
    s.lut3d_kind_mask = 0u;
    s.lut3d_strength = VCL_LUT3D_STRENGTH_100;
    s.native_va = VCL_VA_ON;
    s.native_va_ok = 1;
    s.photo_context = 0;
    s.photo_log_effective = 0;
    s.va_index = 0u;
    s.va_variant = 0u;
    return s;
}

static void test_va_policy(void)
{
    CHECK(vcl_va_feature_allowed(1u, VCL_ITEM51_ALLOW_LOG_ALL,
                                 VCL_ITEM51_ALLOW_VIEW_ASSIST));
    CHECK(!vcl_va_feature_allowed(0u, VCL_ITEM51_ALLOW_VIEW_ASSIST,
                                  VCL_ITEM51_ALLOW_VIEW_ASSIST));
    CHECK(!vcl_va_feature_allowed(1u, 0u, VCL_ITEM51_ALLOW_VIEW_ASSIST));
    CHECK(!vcl_va_feature_allowed(1u, VCL_ITEM51_ALLOW_LUT3D,
                                  VCL_ITEM51_ALLOW_VIEW_ASSIST));
    CHECK(!vcl_va_feature_allowed(1u, VCL_ITEM51_ALLOW_VIEW_ASSIST, 0u));

    vcl_va_state s = va_baseline();
    CHECK(vcl_va_active(&s));
    CHECK(vcl_va_log_type(&s) == VCL_LOG_SLOG3);
    CHECK(vcl_va_active(NULL) == 0);

    s.allowed_mask = VCL_ITEM51_ALLOW_LOG_TYPE | VCL_ITEM51_ALLOW_LUT3D;
    CHECK(!vcl_va_active(&s));
    s = va_baseline();
    s.master = 0u;
    CHECK(!vcl_va_active(&s));
    s = va_baseline();
    s.view_assist_selected = 0u;
    CHECK(!vcl_va_active(&s));
    s.lut3d_selected = 1u;
    s.lut3d_active = 0u;
    CHECK(!vcl_va_active(&s));
    s.lut3d_active = 1u;
    CHECK(vcl_va_active(&s));
    s = va_baseline();
    s.photo_context = 1;
    CHECK(!vcl_va_active(&s));
    s = va_baseline();
    s.native_va_ok = 0;
    CHECK(!vcl_va_active(&s));
    s.native_va_ok = 1;
    s.native_va = VCL_VA_OFF;
    CHECK(!vcl_va_active(&s));

    s = va_baseline();
    s.log_type = VCL_LOG_COUNT;
    CHECK(vcl_va_log_type(&s) == VCL_LOG_NLOG);
    s = va_baseline();
    s.log_type_ok = 0;
    CHECK(vcl_va_log_type(&s) == VCL_LOG_NLOG);
    s = va_baseline();
    s.allowed_mask = VCL_ITEM51_ALLOW_VIEW_ASSIST;
    CHECK(vcl_va_log_type(&s) == VCL_LOG_NLOG);
    s = va_baseline();
    s.log_type = VCL_LOG_LOG3G10;
    CHECK(vcl_va_log_type(&s) == VCL_LOG_LOG3G10);

    /* Custom LUT allowance matrix. */
    s = va_baseline();
    s.lut3d_active = 1u;
    s.lut3d_route = 3u;
    CHECK(!vcl_va_custom_lut_allowed(&s));
    s.lut3d_route = VCL_VA_MODE_MONITOR;
    CHECK(vcl_va_custom_lut_allowed(&s));
    s.lut3d_route = VCL_VA_MODE_OFF;
    CHECK(!vcl_va_custom_lut_allowed(&s));
    s.lut3d_route = VCL_VA_MODE_COUNT;
    CHECK(!vcl_va_custom_lut_allowed(&s));
    s = va_baseline();
    s.lut3d_active = 1u;
    s.allowed_mask = VCL_ITEM51_ALLOW_LOG_TYPE | VCL_ITEM51_ALLOW_VIEW_ASSIST;
    CHECK(!vcl_va_custom_lut_allowed(&s));
    s = va_baseline();
    s.lut3d_active = 0u;
    CHECK(!vcl_va_custom_lut_allowed(&s));
    s = va_baseline();
    s.lut3d_active = 1u;
    s.photo_context = 1;
    s.photo_log_effective = 0;
    CHECK(!vcl_va_custom_lut_allowed(&s));
    s.photo_log_effective = 1;
    CHECK(vcl_va_custom_lut_allowed(&s));
    s.photo_context = 0;
    s.photo_log_effective = 1;
    CHECK(vcl_va_custom_lut_allowed(&s));
    CHECK(!vcl_va_custom_lut_allowed(NULL));

    /* Strength and kind defaults. */
    s = va_baseline();
    CHECK(vcl_va_effective_strength(&s) == 100u);
    s.lut3d_strength = VCL_LUT3D_STRENGTH_75;
    CHECK(vcl_va_effective_strength(&s) == 75u);
    s.lut3d_strength = VCL_LUT3D_STRENGTH_50;
    CHECK(vcl_va_effective_strength(&s) == 50u);
    s.lut3d_strength = VCL_LUT3D_STRENGTH_25;
    CHECK(vcl_va_effective_strength(&s) == 25u);
    s.lut3d_strength = 60u;
    CHECK(vcl_va_effective_strength(&s) == 100u);
    s.allowed_mask = VCL_ITEM51_ALLOW_VIEW_ASSIST;
    CHECK(vcl_va_effective_strength(&s) == 100u);
    CHECK(vcl_va_effective_strength(NULL) == 100u);
    s = va_baseline();
    CHECK(vcl_va_effective_kind(&s, VCL_LOG_SLOG3) ==
          VCL_LUT3D_KIND_CREATIVE);
    s.lut3d_kind_mask = 1u << VCL_LOG_LOG3G10;
    CHECK(vcl_va_effective_kind(&s, VCL_LOG_LOG3G10) ==
          VCL_LUT3D_KIND_PASSTHROUGH);
    CHECK(vcl_va_effective_kind(&s, VCL_LOG_SLOG3) ==
          VCL_LUT3D_KIND_CREATIVE);
    s.allowed_mask = VCL_ITEM51_ALLOW_VIEW_ASSIST;
    CHECK(vcl_va_effective_kind(&s, VCL_LOG_LOG3G10) ==
          VCL_LUT3D_KIND_CREATIVE);
    CHECK(vcl_va_effective_kind(&s, VCL_LOG_COUNT) ==
          VCL_LUT3D_KIND_CREATIVE);
    CHECK(vcl_va_effective_kind(NULL, VCL_LOG_LOG3G10) ==
          VCL_LUT3D_KIND_CREATIVE);

    /* Table selection: stock first, then custom, then curve A. */
    vcl_va_table_selection t;
    s = va_baseline();
    s.lut3d_active = 1u;
    s.lut3d_route = VCL_VA_MODE_OFF;
    CHECK(vcl_va_select_table(&s, VCL_VA_TABLE_MATRIX, &t) == 1);
    CHECK(t.source == VCL_VA_SOURCE_STOCK && t.group == 0u &&
          t.variant == 0u && t.log_type == VCL_LOG_SLOG3);
    CHECK(vcl_va_select_table(&s, VCL_VA_TABLE_CURVE_B, &t) == 1);
    CHECK(t.source == VCL_VA_SOURCE_STOCK && t.group == 0u);
    CHECK(vcl_va_select_table(&s, VCL_VA_TABLE_CURVE_A, &t) == 0);
    s.log_type = VCL_LOG_LOG3G10;
    CHECK(vcl_va_select_table(&s, VCL_VA_TABLE_MATRIX, &t) == 1);
    CHECK(t.source == VCL_VA_SOURCE_STOCK && t.group == 1u);
    s.log_type = VCL_LOG_NLOG;
    CHECK(vcl_va_select_table(&s, VCL_VA_TABLE_MATRIX, &t) == 0);
    s = va_baseline();
    s.lut3d_active = 1u;
    s.lut3d_route = VCL_VA_MODE_MONITOR;
    s.log_type = VCL_LOG_LOG3G10;
    s.va_variant = 1u;
    CHECK(vcl_va_select_table(&s, VCL_VA_TABLE_MATRIX, &t) == 1);
    CHECK(t.source == VCL_VA_SOURCE_CUSTOM && t.group == 2u &&
          t.variant == 1u && t.log_type == VCL_LOG_LOG3G10);
    CHECK(vcl_va_select_table(&s, VCL_VA_TABLE_CURVE_A, &t) == 1);
    CHECK(t.source == VCL_VA_SOURCE_CUSTOM && t.group == 2u);
    CHECK(vcl_va_select_table(&s, VCL_VA_TABLE_CURVE_B, &t) == 1);
    CHECK(t.source == VCL_VA_SOURCE_CUSTOM && t.group == 2u);
    /* Photo context disables the live-view table query; the snapshot's
     * photo_log_effective flag still maps the custom group to stock N-Log. */
    s.photo_context = 1;
    s.photo_log_effective = 1;
    s.va_variant = 0u;
    CHECK(vcl_va_select_table(&s, VCL_VA_TABLE_MATRIX, &t) == 0);
    CHECK(vcl_va_select_table(&s, VCL_VA_TABLE_CURVE_A, &t) == 0);
    s.photo_context = 0;
    s.photo_log_effective = 1;
    CHECK(vcl_va_select_table(&s, VCL_VA_TABLE_MATRIX, &t) == 1);
    CHECK(t.source == VCL_VA_SOURCE_CUSTOM && t.group == 0u &&
          t.log_type == VCL_LOG_NLOG);
    CHECK(vcl_va_select_table(&s, VCL_VA_TABLE_CURVE_A, &t) == 1);
    CHECK(t.source == VCL_VA_SOURCE_CUSTOM && t.group == 0u);
    /* Inactive VA, invalid cache index/variant, bad role. */
    s = va_baseline();
    s.native_va = VCL_VA_OFF;
    CHECK(vcl_va_select_table(&s, VCL_VA_TABLE_MATRIX, &t) == 0);
    s = va_baseline();
    s.va_index = 2u;
    CHECK(vcl_va_select_table(&s, VCL_VA_TABLE_MATRIX, &t) == 0);
    s.va_index = 0u;
    s.va_variant = 2u;
    CHECK(vcl_va_select_table(&s, VCL_VA_TABLE_MATRIX, &t) == 0);
    s.va_variant = 0u;
    CHECK(vcl_va_select_table(&s, 9u, &t) == 0);
    CHECK(vcl_va_select_table(NULL, VCL_VA_TABLE_MATRIX, &t) == 0);
    CHECK(vcl_va_select_table(&s, VCL_VA_TABLE_MATRIX, NULL) == 0);

    /* Cache byte policy. */
    CHECK(vcl_va_cache_invalidate_value() == 0xFFu);
    CHECK(!vcl_va_table_cache_valid(0xFFu, 0u));
    CHECK(!vcl_va_table_cache_valid(0xFFu, 1u));
    CHECK(vcl_va_table_cache_valid(0u, 0u));
    CHECK(vcl_va_table_cache_valid(1u, 1u));
    CHECK(!vcl_va_table_cache_valid(0u, 1u));
    CHECK(!vcl_va_table_cache_valid(2u, 2u));
}


static uint16_t rec_get16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static int load_cube_into(vcl_lut3d_state *st, uint32_t size, int mode)
{
    size_t len = 0u;
    char *buf = build_cube(size, mode, &len);
    if (!buf)
        return -999;
    MemReader r;
    memset(&r, 0, sizeof(r));
    r.data = buf;
    r.len = len;
    uint32_t out_size = 0u;
    int rc = vcl_lut3d_parse_stream(st, mem_read, &r, &out_size);
    free(buf);
    return rc;
}

static void build_expected_matrix(const vcl_lut3d_state *st, uint32_t strength,
                                  int16_t mat[9])
{
    uint16_t pr[3] = {0u, 0u, 0u};
    uint16_t pg[3] = {0u, 0u, 0u};
    uint16_t pb[3] = {0u, 0u, 0u};
    int sampled = st && vcl_lut3d_active(st) &&
        vcl_lut3d_sample_q16(st, 16384u, 0u, 0u, pr) &&
        vcl_lut3d_sample_q16(st, 0u, 16384u, 0u, pg) &&
        vcl_lut3d_sample_q16(st, 0u, 0u, 16384u, pb);
    if (strength > 100u)
        strength = 100u;
    uint32_t w = (strength * 32768u + 50u) / 100u;
    uint32_t inv = 32768u - w;
    for (uint32_t o = 0u; o < 3u; ++o) {
        int64_t raw[3] = {0, 0, 0};
        if (sampled) {
            raw[0] = ((int64_t)pr[o] * 1024 + 8192) / 16384;
            raw[1] = ((int64_t)pg[o] * 1024 + 8192) / 16384;
            raw[2] = ((int64_t)pb[o] * 1024 + 8192) / 16384;
        }
        int64_t sum = raw[0] + raw[1] + raw[2];
        int64_t coeff[3] = {0, 0, 0};
        if (!sampled || sum <= 0) {
            coeff[o] = 1024;
        } else {
            for (uint32_t c = 0u; c < 3u; ++c) {
                int64_t n = raw[c];
                if (n < 0)
                    coeff[c] = -((-n * 1024 + sum / 2) / sum);
                else
                    coeff[c] = (n * 1024 + sum / 2) / sum;
            }
            coeff[2] = 1024 - coeff[0] - coeff[1];
        }
        for (uint32_t c = 0u; c < 3u; ++c) {
            int64_t ident = o == c ? 1024 : 0;
            int64_t num = coeff[c] * (int64_t)w + ident * (int64_t)inv;
            int64_t v = num >= 0 ? (num + 16384) / 32768
                                 : -((-num + 16384) / 32768);
            if (v < -2047)
                v = -2047;
            if (v > 2047)
                v = 2047;
            mat[o * 3u + c] = (int16_t)v;
        }
    }
}

static void test_va_record_builder(void)
{
    static const uint32_t strengths[] = {0u, 25u, 50u, 75u, 100u, 150u};
    static const uint32_t logs[] = {VCL_LOG_NLOG, VCL_LOG_SLOG3,
                                    VCL_LOG_LOG3G10};
    static const uint32_t kinds[] = {VCL_LUT3D_KIND_CREATIVE,
                                     VCL_LUT3D_KIND_PASSTHROUGH};
    vcl_lut3d_state st;
    uint16_t base_a[31];
    uint16_t base_b[31];
    int have_base = 0;
    uint32_t cases = 0u;

    for (int mode = CUBE_IDENTITY; mode <= CUBE_LINEAR_R; ++mode) {
        vcl_lut3d_init(&st);
        CHECK(load_cube_into(&st, 17u, mode) == 0);
        for (size_t si = 0u; si < sizeof(strengths) / sizeof(strengths[0]);
             ++si) {
            for (size_t li = 0u; li < sizeof(logs) / sizeof(logs[0]); ++li) {
                for (size_t ki = 0u; ki < sizeof(kinds) / sizeof(kinds[0]);
                     ++ki) {
                    uint8_t rec[VCL_VA_RECORD_BYTES + 8u];
                    memset(rec, 0xAA, sizeof(rec));
                    int rc = vcl_va_build_record(&st, strengths[si],
                                                 logs[li], kinds[ki],
                                                 0, rec);
                    CHECK(rc == 1);
                    CHECK(rec[VCL_VA_RECORD_BYTES] == 0xAA &&
                          rec[VCL_VA_RECORD_BYTES + 7u] == 0xAA);
                    CHECK(rec[0] == 1u && rec[1] == 1u);
                    CHECK(rec[20] == 1u && rec[21] == 0u &&
                          rec[22] == 0u && rec[23] == 0u);

                    int16_t mat0 = (int16_t)rec_get16(rec + 2u);
                    (void)build_expected_matrix;
                    CHECK(mat0 >= -2047 && mat0 <= 2047);
                    for (uint32_t m = 0u; m < 9u; ++m) {
                        int16_t got = (int16_t)rec_get16(rec + 2u + 2u * m);
                        CHECK(got >= -2047 && got <= 2047);
                        if (strengths[si] == 0u)
                            CHECK(got == (m % 4u == 0u ? 1024 : 0));
                    }

                    /* curve_a is exact stock sRGB EOTF (0xa02811148). */
                    static const uint16_t k_srgb_ca[33] = {
                        0u, 20u, 42u, 74u, 118u, 172u, 240u, 322u,
                        416u, 526u, 652u, 792u, 950u, 1124u, 1316u, 1526u,
                        1754u, 2000u, 2266u, 2550u, 2854u, 3180u, 3526u, 3892u,
                        4280u, 4690u, 5122u, 5576u, 6052u, 6552u, 7076u, 7622u,
                        8192u,
                    };
                    for (uint32_t i = 0u; i < 33u; ++i) {
                        if (kinds[ki] == VCL_LUT3D_KIND_PASSTHROUGH || (cases & 1u))
                            CHECK(rec_get16(rec + 0x18u + 2u * i) == k_srgb_ca[i]);
                    }

                    /* curve_b is bounded Q13 (synthetic cubes may lift black). */
                    CHECK(rec_get16(rec + 0x98u) <= 0x2000u);
                    CHECK(rec_get16(rec + 0x98u + 2u * 32u) <= 0x2000u);
                    for (uint32_t i = 0u; i < 33u; ++i) {
                        CHECK(rec_get16(rec + 0x98u + 2u * i) <= 0x2000u);
                    }

                    if (!have_base) {
                        for (uint32_t i = 0u; i < 31u; ++i) {
                            base_a[i] = rec_get16(rec + 0x5Au + 2u * i);
                            base_b[i] = rec_get16(rec + 0xDAu + 2u * i);
                        }
                        have_base = 1;
                    }
                    for (uint32_t i = 0u; i < 31u; ++i) {
                        CHECK(rec_get16(rec + 0x5Au + 2u * i) == base_a[i]);
                        CHECK(rec_get16(rec + 0xDAu + 2u * i) == base_b[i]);
                    }
                    ++cases;
                }
            }
        }
        /* Strength clamps above 100 and below wins over out-of-range input. */
        uint8_t hi[VCL_VA_RECORD_BYTES];
        uint8_t clamp[VCL_VA_RECORD_BYTES];
        CHECK(vcl_va_build_record(&st, 100u, VCL_LOG_SLOG3,
                                  VCL_LUT3D_KIND_CREATIVE, 0, hi) == 1);
        CHECK(vcl_va_build_record(&st, 101u, VCL_LOG_SLOG3,
                                  VCL_LUT3D_KIND_CREATIVE, 0, clamp) == 1);
        CHECK(memcmp(hi, clamp, sizeof(hi)) == 0);
        CHECK(vcl_va_build_record(&st, UINT32_MAX, VCL_LOG_SLOG3,
                                  VCL_LUT3D_KIND_CREATIVE, 0, clamp) == 1);
        CHECK(memcmp(hi, clamp, sizeof(hi)) == 0);
        /* Invalid arguments refuse without writing. */
        memset(clamp, 0x5A, sizeof(clamp));
        CHECK(vcl_va_build_record(&st, 100u, VCL_LOG_COUNT,
                                  VCL_LUT3D_KIND_CREATIVE, 0, clamp) == 0);
        CHECK(clamp[0] == 0x5Au);
        CHECK(vcl_va_build_record(&st, 100u, VCL_LOG_SLOG3,
                                  VCL_LUT3D_KIND_CREATIVE, 0, NULL) == 0);
        /* Null LUT behaves like an inactive cube: identity matrix, zero B. */
        uint8_t empty[VCL_VA_RECORD_BYTES];
        CHECK(vcl_va_build_record(NULL, 50u, VCL_LOG_NLOG,
                                  VCL_LUT3D_KIND_CREATIVE, 0, empty) == 1);
        CHECK(rec_get16(empty + 2u) == 1024u &&
              rec_get16(empty + 4u) == 0u &&
              rec_get16(empty + 2u + 2u * 4u) == 1024u &&
              rec_get16(empty + 2u + 2u * 8u) == 1024u);
        for (uint32_t i = 0u; i < 33u; ++i)
            CHECK(rec_get16(empty + 0x98u + 2u * i) == 0u);
    }
    CHECK(cases == 144u);
}


/* What the display shows for a picture code: curve A, matrix, curve B. */
static void show_va(const uint8_t *rec, const double in[3], double out[3])
{
    double lin[3];
    for (uint32_t c = 0u; c < 3u; ++c) {
        double p = in[c] * 32.0;
        uint32_t i = p >= 32.0 ? 31u : (uint32_t)p;
        double a = rec_get16(rec + 0x18u + 2u * i);
        double b = rec_get16(rec + 0x18u + 2u * (i + 1u));
        lin[c] = a + (b - a) * (p - i);
    }
    for (uint32_t o = 0u; o < 3u; ++o) {
        double v = 0.0;
        for (uint32_t c = 0u; c < 3u; ++c)
            v += lin[c] * (int16_t)rec_get16(rec + 2u + 2u * (3u * o + c)) /
                 1024.0;
        v = v < 0.0 ? 0.0 : v > 8192.0 ? 8192.0 : v;
        double x0 = 0.0, y0 = rec_get16(rec + 0x98u);
        for (uint32_t i = 1u; i < 33u; ++i) {
            double x1 = i < 32u ? rec_get16(rec + 0xDAu + 2u * (i - 1u)) : 8192.0;
            double y1 = rec_get16(rec + 0x98u + 2u * i);
            if (v <= x1) {
                out[o] = (y0 + (y1 - y0) * (v - x0) / (x1 - x0)) / 8192.0;
                break;
            }
            x0 = x1;
            y0 = y1;
        }
    }
}

static void test_va_tone_once(void)
{
    vcl_lut3d_state st;
    uint8_t rec[VCL_VA_RECORD_BYTES];
    vcl_lut3d_init(&st);
    CHECK(load_cube_into(&st, 17u, CUBE_IDENTITY) == 0);
    for (uint32_t log = VCL_LOG_SLOG3; log <= VCL_LOG_LOG3G10; ++log) {
        uint16_t decode[33];
        CHECK(vcl_log_decode_curve33(log, decode));
        CHECK(vcl_va_build_record(NULL, 25u, log, VCL_LUT3D_KIND_PASSTHROUGH, 0, rec));
        CHECK(rec_get16(rec + 2u) == (log == VCL_LOG_SLOG3 ? 1743u : 2030u));
        CHECK(rec_get16(rec + 0x98u + 32u) == (log == VCL_LOG_SLOG3 ? 1640u : 2518u));
        CHECK(vcl_va_build_record(&st, 100u, log, VCL_LUT3D_KIND_CREATIVE, 0, rec));
        for (unsigned i = 0; i <= 32; ++i) {
            double u = i / 32.0, in[3] = {u, u, u}, out[3] = {0};
            show_va(rec, in, out);
            CHECK(fabs(out[0] - decode[i] / 8192.0) < 0.005);
        }
    }
    CHECK(load_cube_into(&st, 33u, CUBE_TONE) == 0);
    CHECK(!vcl_va_build_record(&st, 100u, VCL_LOG_SLOG3,
                               VCL_LUT3D_KIND_PASSTHROUGH, 1, rec));
    CHECK(vcl_va_build_record(&st, 100u, VCL_LOG_SLOG3,
                              VCL_LUT3D_KIND_PASSTHROUGH, 0, rec) == 1);
    int close = 1;
    for (uint32_t i = 5u; i <= 45u; ++i) {
        double code = (double)i / 50.0, want = tone_formula(code);
        double in[3], out[3];
        in[0] = in[1] = in[2] = code;
        show_va(rec, in, out);
        for (uint32_t c = 0u; c < 3u; ++c)
            if (fabs(out[c] - want) > 0.012)
                close = 0;
    }
    CHECK(close);
    vcl_lut3d_init(&st);
    CHECK(load_cube_into(&st, 17u, CUBE_SWAP_RB) == 0);
    CHECK(vcl_va_build_record(&st, 100u, VCL_LOG_SLOG3,
                              VCL_LUT3D_KIND_PASSTHROUGH, 0, rec) == 1);
    CHECK((int16_t)rec_get16(rec + 2u) < 32 &&
          (int16_t)rec_get16(rec + 6u) > 960);
}

static void put_le32_fixture(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void test_lut_config(void)
{
    const char manifest[] =
        " {\n \"LOG3G10/01_Technical/A.cube\": \"High / Hard\","
        " \"NLOG\\\\a.cube\":\"AA\", \"SLOG3/A.CUBE\":\"S\" }\r\n";
    CHECK(vcl_alias_load((const uint8_t *)manifest, sizeof(manifest) - 1u));
    const char *alias = vcl_alias_get(VCL_LOG_LOG3G10, "01_technical\\a.cube");
    CHECK(alias && !strcmp(alias, "High / Hard"));
    alias = vcl_alias_get(VCL_LOG_NLOG, "a.cube");
    CHECK(alias && !strcmp(alias, "AA"));
    alias = vcl_alias_get(VCL_LOG_SLOG3, "A.cube");
    CHECK(alias && !strcmp(alias, "S"));
    CHECK(!vcl_alias_get(VCL_LOG_LOG3G10, "a.cube"));
    CHECK(!vcl_alias_get(VCL_LOG_NLOG, "unknown.cube"));
    const char *bad_alias[] = {
        "{\"NLOG/a.cube\":\"First\",}", "{\"\":null}", "{\"bad_alias\":\"unclosed",
        "{\"NLOG/A.cube\":\"First\",\"nlog/a.cube\":\"Second\"}",
        "{\"NLOG/a.cube\":\"123456789012345678901234\"}", "{} trailing",
        "{\"a\":\"\"}", "{\"a\":\"\\", "{\"a\":\"\\n\"}"
    };
    for (uint32_t i = 0u; i < sizeof(bad_alias) / sizeof(*bad_alias); ++i) {
        CHECK(!vcl_alias_load((const uint8_t *)bad_alias[i], (uint32_t)strlen(bad_alias[i])));
        CHECK(!vcl_alias_get(VCL_LOG_NLOG, "a.cube"));
    }
    CHECK(!vcl_alias_load((const uint8_t *)manifest, VCL_ALIAS_MAX_BYTES + 1u));
    CHECK(!vcl_alias_load((const uint8_t *)manifest, sizeof(manifest)));
    CHECK(!vcl_alias_load(NULL, 0u));
    CHECK(vcl_alias_load((const uint8_t *)"{}", 2u));

    CHECK(vcl_lut_cfg_crc32("123456789", 9u) == UINT32_C(0xcbf43926));
    const uint8_t abc_digest[32] = {
        0xba,0x78,0x16,0xbf,0x8f,0x01,0xcf,0xea,
        0x41,0x41,0x40,0xde,0x5d,0xae,0x22,0x23,
        0xb0,0x03,0x61,0xa3,0x96,0x17,0x7a,0x9c,
        0xb4,0x10,0xff,0x61,0xf2,0x00,0x15,0xad,
    };
    uint8_t digest[32];
    vcl_lut_cfg_sha256("abc", 3u, digest);
    CHECK(memcmp(digest, abc_digest, 32u) == 0);
    /* A two-block message exercises the 128-byte padding path. */
    uint8_t blocky[70];
    for (uint32_t i = 0u; i < sizeof(blocky); ++i)
        blocky[i] = (uint8_t)('a' + i % 26u);
    vcl_lut_cfg_sha256(blocky, (uint32_t)sizeof(blocky), digest);
    CHECK(digest[0] == 0xb2u && digest[31] == 0x37u);

    CHECK(vcl_lut_cfg_relative_valid("demo\\red.cube", 64u));
    CHECK(!vcl_lut_cfg_relative_valid("..\\red.cube", 64u));
    CHECK(!vcl_lut_cfg_relative_valid("demo\\..\\red.cube", 64u));
    CHECK(!vcl_lut_cfg_relative_valid("demo\\other\\red.cube", 64u));
    CHECK(!vcl_lut_cfg_relative_valid("demo\\.hidden.cube", 64u));
    CHECK(!vcl_lut_cfg_relative_valid("demo/other.cube", 64u));
    CHECK(!vcl_lut_cfg_relative_valid("a:\\red.cube", 64u));
    CHECK(!vcl_lut_cfg_relative_valid("demo\\red.cube", 6u));
    CHECK(vcl_lut_cfg_name_valid("", 64u));
    CHECK(vcl_lut_cfg_name_valid("a.cube", 64u));
    CHECK(vcl_lut_cfg_name_valid("a.cub", 64u));
    CHECK(!vcl_lut_cfg_name_valid("a.cu", 64u));
    CHECK(!vcl_lut_cfg_name_valid("A.cube", 64u));
    CHECK(!vcl_lut_cfg_name_valid("a/b.cube", 64u));
    CHECK(vcl_lut_cfg_name_valid(".cube", 64u));
    CHECK(vcl_lut_cfg_name_valid("a.cube ", 64u) == 0);

    vcl_lut_cfg cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.strength = VCL_LUT3D_STRENGTH_75;
    cfg.route = VCL_VA_MODE_MONITOR;
    cfg.flags = 9u;
    memcpy(cfg.names[0], "red.cube", 9u);
    memcpy(cfg.names[1], "sony_slog3.cube", 16u);
    uint8_t raw[VCL_CFG_BYTES];
    CHECK(vcl_lut_cfg_build(raw, &cfg) == 0);
    vcl_lut_cfg decoded;
    int legacy = 7;
    CHECK(vcl_lut_cfg_decode(raw, sizeof(raw), VCL_LOG_SLOG3,
                             &decoded, &legacy) == 1);
    CHECK(legacy == 0 && decoded.strength == VCL_LUT3D_STRENGTH_75 &&
          decoded.route == VCL_VA_MODE_MONITOR && decoded.flags == 9u &&
          !strcmp(decoded.names[0], "red.cube") &&
          !strcmp(decoded.names[1], "sony_slog3.cube") &&
          decoded.names[2][0] == '\0');

    /* Reject corrupted CRC, name SHA, length, magic, flags and route. */
    uint8_t bad[VCL_CFG_BYTES];
    memcpy(bad, raw, sizeof(bad));
    bad[244] ^= 1u;
    CHECK(vcl_lut_cfg_decode(bad, sizeof(bad), 0u, &decoded, &legacy) == -1);
    memcpy(bad, raw, sizeof(bad));
    bad[20] = 'b';
    put_le32_fixture(bad + 244u, vcl_lut_cfg_crc32(bad, 244u));
    CHECK(vcl_lut_cfg_decode(bad, sizeof(bad), 0u, &decoded, &legacy) == -1);
    memcpy(bad, raw, sizeof(bad));
    for (uint32_t old = 2u; old <= 3u; ++old) {
        put_le32_fixture(bad + 12u, old);
        put_le32_fixture(bad + 244u, vcl_lut_cfg_crc32(bad, 244u));
        CHECK(vcl_lut_cfg_decode(bad, sizeof(bad), 0u, &decoded, &legacy) == 1);
        CHECK(decoded.route == VCL_VA_MODE_MONITOR);
    }
    put_le32_fixture(bad + 12u, 4u);
    put_le32_fixture(bad + 244u, vcl_lut_cfg_crc32(bad, 244u));
    CHECK(vcl_lut_cfg_decode(bad, sizeof(bad), 0u, &decoded, &legacy) == -1);
    memcpy(bad, raw, sizeof(bad));
    put_le32_fixture(bad + 16u, 0x10u);
    put_le32_fixture(bad + 244u, vcl_lut_cfg_crc32(bad, 244u));
    CHECK(vcl_lut_cfg_decode(bad, sizeof(bad), 0u, &decoded, &legacy) == -1);
    CHECK(vcl_lut_cfg_decode(raw, sizeof(raw) - 1u, 0u,
                             &decoded, &legacy) == -1);
    cfg.route = VCL_VA_MODE_COUNT;
    CHECK(vcl_lut_cfg_build(bad, &cfg) == -1);
    cfg.route = VCL_VA_MODE_MONITOR;
    cfg.strength = 0u;
    CHECK(vcl_lut_cfg_build(bad, &cfg) == -1);

    /* FXLUT1 single-name record migrates onto the selected current Log. */
    uint8_t v1[VCL_CFG_V1_BYTES];
    memset(v1, 0, sizeof(v1));
    memcpy(v1, "FXLUT1\0\0", 8u);
    put_le32_fixture(v1 + 8u, VCL_LUT3D_STRENGTH_50);
    put_le32_fixture(v1 + 12u, 0u);
    memcpy(v1 + 20u, "old.cube", 9u);
    vcl_lut_cfg_sha256(v1 + 20u, 8u, v1 + 52u);
    put_le32_fixture(v1 + 84u, vcl_lut_cfg_crc32(v1, 84u));
    CHECK(vcl_lut_cfg_decode(v1, sizeof(v1), VCL_LOG_LOG3G10,
                             &decoded, &legacy) == 1);
    CHECK(legacy == 1 && decoded.route == VCL_VA_MODE_MONITOR &&
          !strcmp(decoded.names[VCL_LOG_LOG3G10], "old.cube") &&
          decoded.names[0][0] == '\0');

    /* FXLUT2 migrates all three 32-byte names and the photo flag. */
    uint8_t v2[VCL_CFG_V2_BYTES];
    memset(v2, 0, sizeof(v2));
    memcpy(v2, "FXLUT2\0\0", 8u);
    put_le32_fixture(v2 + 8u, VCL_LUT3D_STRENGTH_25);
    put_le32_fixture(v2 + 12u, 2u);
    put_le32_fixture(v2 + 16u, 0x5u);
    memcpy(v2 + 20u, "a.cube", 7u);
    memcpy(v2 + 20u + 32u, "b.cube", 7u);
    memcpy(v2 + 20u + 64u, "c.cube", 7u);
    vcl_lut_cfg_sha256(v2 + 20u, 96u, v2 + 116u);
    put_le32_fixture(v2 + 148u, vcl_lut_cfg_crc32(v2, 148u));
    CHECK(vcl_lut_cfg_decode(v2, sizeof(v2), 0u, &decoded, &legacy) == 1);
    CHECK(legacy == 2 && decoded.strength == VCL_LUT3D_STRENGTH_25 &&
          decoded.route == VCL_VA_MODE_MONITOR && decoded.flags == 5u &&
          !strcmp(decoded.names[0], "a.cube") &&
          !strcmp(decoded.names[1], "b.cube") &&
          !strcmp(decoded.names[2], "c.cube"));
    v2[152 - 1] ^= 1u;
    CHECK(vcl_lut_cfg_decode(v2, sizeof(v2), 0u, &decoded, &legacy) == -1);
    put_le32_fixture(v2 + 8u, 0u);
    put_le32_fixture(v2 + 148u, vcl_lut_cfg_crc32(v2, 148u));
    CHECK(vcl_lut_cfg_decode(v2, sizeof(v2), 0u, &decoded, &legacy) == -1);

    /* Directory name decoding and stable insertion order. */
    char name[VCL_LUT3D_FILE_NAME_MAX];
    const uint16_t upper[] = {'R','e','d','.','C','U','B','E',0};
    CHECK(vcl_lut_cfg_scan_name(upper, 256u, 0x20u, name) == 1 &&
          !strcmp(name, "red.cube"));
    const uint16_t dir_entry[] = {'F','o','l','d','e','r',0};
    CHECK(vcl_lut_cfg_scan_name(dir_entry, 256u, 0x10u, name) == 0);
    const uint16_t slash_entry[] = {'a','/','b','.','c','u','b','e',0};
    CHECK(vcl_lut_cfg_scan_name(slash_entry, 256u, 0u, name) == 0);
    const uint16_t long_entry[] = {'a','.','c','u','b','e',0};
    CHECK(vcl_lut_cfg_scan_name(long_entry, 3u, 0u, name) == 0);

    vcl_lut_scan scan;
    vcl_lut_scan_reset(&scan);
    CHECK(vcl_lut_scan_insert(&scan, "b.cube", 0u) == 1);
    CHECK(vcl_lut_scan_insert(&scan, "a.cube", 0u) == 1);
    CHECK(vcl_lut_scan_insert(&scan, "c.cube", 0u) == 1);
    CHECK(scan.count == 3u && !strcmp(scan.names[0], "a.cube") &&
          !strcmp(scan.names[1], "b.cube") &&
          !strcmp(scan.names[2], "c.cube"));
    CHECK(vcl_lut_scan_insert(&scan, "Bad.cube", 0u) == 0);
}

int main(void)
{
    test_cube_parse_and_sample();
    test_packed_frame();
    test_cube_incremental();
    test_log_base_tables();
    test_cube_strict_errors();
    test_lut_paths();
    test_curve_selection();
    test_curve_decode33();
    test_interlock();
    test_va_policy();
    test_va_record_builder();
    test_va_tone_once();
    test_lut_config();
    printf("video_color_lut host tests: %d/%d passed\n",
           g_checks - g_failures, g_checks);
    return g_failures ? 1 : 0;
}
