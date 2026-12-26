/* Synthetic directories and marker boundaries only. No encoded pixels. */
#ifndef PIXEL_SHIFT_NEF_FIXTURE_H
#define PIXEL_SHIFT_NEF_FIXTURE_H
#include <stdint.h>
#include <string.h>

enum { FIX_EXIF = 800, FIX_NOTE = 1600, FIX_DATA = FIX_NOTE + 10,
       FIX_PREVIEW = 3500, FIX_CFA = 3800, FIX_STRIP = 4200, FIX_SIZE = 5000 };
static uint8_t nef[FIX_SIZE];

static void word(uint32_t pos, uint32_t v)
{
    nef[pos] = (uint8_t)v;
    nef[pos+1] = (uint8_t)(v >> 8);
    nef[pos+2] = (uint8_t)(v >> 16);
    nef[pos+3] = (uint8_t)(v >> 24);
}

static void field(uint32_t dir, uint32_t id, uint32_t type, uint32_t count, uint32_t value)
{
    uint32_t pos = dir + 2u + 12u * nef[dir]++;
    word(pos, id | (type << 16));
    word(pos + 4u, count);
    word(pos + 8u, value);
}

static void make_nef(uint32_t group, uint32_t ordinal)
{
    memset(nef, 0, sizeof(nef));
    word(0, 0x002a4949);
    word(4, 8);
    field(8, 271, 2, 18, 200);
    field(8, 272, 2, 11, 220);
    field(8, 274, 3, 1, 1);
    field(8, 305, 2, 10, 240);
    field(8, 330, 4, 2, 260);
    field(8, 34665, 4, 1, FIX_EXIF);
    memcpy(nef + 200, "NIKON CORPORATION", 18);
    memcpy(nef + 220, "NIKON Z6_3", 11);
    memcpy(nef + 240, "Ver.02.01", 10);
    word(260, FIX_PREVIEW);
    word(264, FIX_CFA);
    field(FIX_EXIF, 33434, 5, 1, 1000);
    field(FIX_EXIF, 33437, 5, 1, 1008);
    field(FIX_EXIF, 34855, 3, 1, 160);
    field(FIX_EXIF, 37386, 5, 1, 1016);
    field(FIX_EXIF, 37500, 7, 1800, FIX_NOTE);
    word(1000, 1); word(1004, 125);
    word(1008, 56); word(1012, 10);
    word(1016, 35); word(1020, 1);
    memcpy(nef + FIX_NOTE, "Nikon\0\x02\x11\0\0II*\0", 14);
    word(FIX_DATA + 4, 8);
    field(FIX_DATA + 8, 0x1d, 2, 8, 120);
    field(FIX_DATA + 8, 0x3d, 3, 4, 140);
    field(FIX_DATA + 8, 0x45, 3, 4, 156);
    field(FIX_DATA + 8, 0x56, 7, 16, 1600);
    field(FIX_DATA + 8, 0x5e, 7, 28, 1760);
    field(FIX_DATA + 8, 0xa7, 4, 1, 100u + ordinal);
    memcpy(nef + FIX_DATA + 120, "TEST001", 8);
    memcpy(nef + FIX_DATA + 1600, "0100", 4);
    word(FIX_DATA + 1604, 123);
    word(FIX_DATA + 1608, ordinal);
    word(FIX_DATA + 1612, 1);
    memcpy(nef + FIX_DATA + 1760, "0100", 4);
    nef[FIX_DATA + 1764] = group == 4 ? 1 : group == 8 ? 2 : group == 16 ? 3 : 4;
    nef[FIX_DATA + 1765] = (uint8_t)(group == 8 && ordinal > 4 ? ordinal + 12 : ordinal);
    field(FIX_PREVIEW, 254, 4, 1, 1);
    field(FIX_CFA, 254, 4, 1, 0);
    field(FIX_CFA, 256, 4, 1, 6064);
    field(FIX_CFA, 257, 4, 1, 4040);
    field(FIX_CFA, 258, 3, 1, 14);
    field(FIX_CFA, 259, 3, 1, 34713);
    field(FIX_CFA, 262, 3, 1, 32803);
    field(FIX_CFA, 273, 4, 1, FIX_STRIP);
    field(FIX_CFA, 277, 3, 1, 1);
    field(FIX_CFA, 278, 4, 1, 4040);
    field(FIX_CFA, 279, 4, 1, FIX_SIZE - FIX_STRIP);
    field(FIX_CFA, 284, 3, 1, 1);
    field(FIX_CFA, 33421, 3, 2, 0x00020002);
    field(FIX_CFA, 33422, 1, 4, 0x02010100);
    uint8_t *s = nef + FIX_STRIP;
    memcpy(s, "\xff\x10\xff\x50\0\x22", 6);
    memcpy(s + 38, "\xff\x12\0\x27\0\0\x03\x20", 8);
    memcpy(s + 50, "\x17\xb0\x0f\xc8", 4);
    s[58] = 4;
    memcpy(s + 79, "\xff\x13\0\x0e", 4);
    for (uint32_t i = 0; i < 4; ++i) { s[83+3*i] = 14; s[84+3*i] = 0x11; }
    memcpy(s + 95, "\xff\x14\0\x34", 4);
    memcpy(s + 149, "\xff\x20\0\x04", 4);
    memcpy(nef + FIX_SIZE - 2, "\xff\x11", 2);
}
#endif
