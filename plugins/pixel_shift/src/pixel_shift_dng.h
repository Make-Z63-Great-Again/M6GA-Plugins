/* Single-strip LinearRaw. Keep original 14-bit values in 16-bit words.
 * The raw developer handles white balance and colour rendering. */
#ifndef PIXEL_SHIFT_DNG_H
#define PIXEL_SHIFT_DNG_H
#include "pixel_shift_nef.h"
#define PXS_DNG_HEADER 512u

static void dng_u16(uint8_t *p, uint32_t x)
{
    p[0] = (uint8_t)x;
    p[1] = (uint8_t)(x >> 8);
}

static void dng_u32(uint8_t *p, uint32_t x)
{
    dng_u16(p, x);
    dng_u16(p + 2, x >> 16);
}

static int pxs_dng_header(uint8_t *b, const nefx_output *o, const pxs_nef_frame *first)
{
    /* Z6III D65 XYZ-to-camera calibration in units of 1/10000. */
    static const int32_t matrix[9] = {11206, -4286, -941, -4879, 12847, 2251, -745, 1654, 7374};
    static const uint8_t full[8] = {8, 0, 4, 0, 0xa0, 0x17, 0xc0, 0x0f};
    static const uint8_t none[8] = {0};
    const uint32_t scale = o->layout == NEFX_LAYOUT_RGB_2X ? 2u : 1u;
    const uint32_t black = first->black[0] | ((uint32_t)first->black[1] << 8);
    if (black >= 16383u || !first->orientation || first->orientation > 8u ||
        memcmp(first->black, first->black + 2, 6) ||
        (memcmp(first->crop, full, 8) && memcmp(first->crop, none, 8)) ||
        o->ref_x > 8u * scale || o->ref_y > 4u * scale ||
        o->ref_x + o->width < 6056u * scale || o->ref_y + o->height < 4036u * scale)
        return 0;
    const uint32_t origin = (8u * scale - o->ref_x) | ((4u * scale - o->ref_y) << 16);
    const uint32_t crop = scale * (6048u | (4032u << 16));
    const struct { uint16_t tag, type; uint32_t count, value; } tags[] = {
        {254, 4, 1, 0}, {256, 4, 1, o->width}, {257, 4, 1, o->height},
        {258, 3, 3, 352}, {259, 3, 1, 1}, {262, 3, 1, 34892},
        {271, 2, 6, 358}, {272, 2, 12, 364}, {273, 4, 1, PXS_DNG_HEADER},
        {274, 3, 1, first->orientation}, {277, 3, 1, 3}, {278, 4, 1, o->height},
        {279, 4, 1, (uint32_t)o->byte_count}, {284, 3, 1, 1}, {305, 2, 17, 376},
        {50706, 1, 4, 0x0401}, {50707, 1, 4, 0x0101}, {50708, 2, 12, 364},
        {50714, 3, 3, 394}, {50717, 4, 3, 400}, {50719, 3, 2, origin},
        {50720, 3, 2, crop}, {50721, 10, 9, 412}, {50778, 3, 1, 21}
    };
    enum { entries = sizeof(tags) / sizeof(tags[0]) };
    _Static_assert(14u + entries * 12u <= 352u, "DNG IFD overlaps samples");
    memset(b, 0, PXS_DNG_HEADER);
    dng_u32(b, 0x002a4949);
    dng_u32(b + 4, 8);
    dng_u16(b + 8, entries);
    for (uint32_t i = 0; i < entries; ++i) {
        uint8_t *p = b + 10u + 12u * i;
        dng_u16(p, tags[i].tag);
        dng_u16(p + 2, tags[i].type);
        dng_u32(p + 4, tags[i].count);
        dng_u32(p + 8, tags[i].value);
    }
    memcpy(b + 358, "Nikon", 6);
    memcpy(b + 364, "Nikon Z 6 3", 12);
    memcpy(b + 376, "M6GA Pixel Shift", 17);
    for (uint32_t c = 0; c < 3u; ++c) {
        dng_u16(b + 352u + 2u*c, 16u);
        dng_u16(b + 394u + 2u*c, black);
        dng_u32(b + 400u + 4u*c, 16383u);
    }
    for (uint32_t k = 0; k < 9u; ++k) {
        dng_u32(b + 412u + 8u*k, (uint32_t)matrix[k]);
        dng_u32(b + 416u + 8u*k, 10000);
    }
    return 1;
}
#endif
