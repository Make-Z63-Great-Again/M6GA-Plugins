#ifndef PIXEL_SHIFT_HE_FIXTURE_H
#define PIXEL_SHIFT_HE_FIXTURE_H
#include <stdint.h>
#include <string.h>

static void he_header_fixture(uint8_t *head, uint32_t length)
{
    const uint8_t header[149] = {
        0xff,16,0xff,80,0,34, 'C','O','N','T','A','C','T','_','I','N','T','O','P','I','X','_',0xef,0xc0,
        [38] = 0xff,18,0,39, 0,(uint8_t)(length >> 16),(uint8_t)(length >> 8),(uint8_t)length,
        0,0,0,0,0x17,0xb0,0x0f,0xc8, 0,0,0,16,4,4,8,18,0x44,0x10,0x51,0x14,0x50,
        0x88,0x70,0x83,0xf0,0x15,0x23,0xd1,0x49,0xcd,0x3f,0x7f,7,
        0xff,19,0,14, 14,17,81, 14,17,81, 14,17,0, 14,17,81,
        0xff,20,0,52, 3,2,3,19,2,9,2,22,1,10,1,21,2,5,1,3,1,17,0,1,0,7,0,13,0,11,
        2,6,1,4,1,16,0,0,0,8,0,14,1,20,0,18,0,15,0,23,0,12,0,24
    };
    memcpy(head, header, sizeof(header));
}
enum { BLOCK = 800, LENGTH = 149 + 64 * 6 + 1010 * (12 + BLOCK) + 2 };
static inline void he_stream_fixture(uint8_t *stream)
{
    uint8_t prefix[] = {255,32,0,4,0,0, 0,BLOCK >> 8,(uint8_t)BLOCK, 0,0, 255,255,255,255,255,255,192};
    uint8_t body[BLOCK + 2] = {[BLOCK] = 255,17};
    for (uint32_t k = 0; k < 8; ++k) {
        memset(body + 19u*k + 7, 255, 12);
        if (k == 2 || k == 6) body[19u*k + 18] = 254;
    }
    he_header_fixture(stream, LENGTH);
    uint32_t n = 149u;
    for (uint32_t i = 0; i < 1010; ++i) {
        uint32_t skip = i % 16u ? 6u : 0u;
        prefix[5] = (uint8_t)(i / 16u);
        memcpy(stream + n, prefix + skip, sizeof(prefix) - skip);
        n += (uint32_t)sizeof(prefix) - skip;
        memcpy(stream + n, body, BLOCK);
        n += BLOCK;
    }
    memcpy(stream + n, body + BLOCK, 2);
}
#endif
