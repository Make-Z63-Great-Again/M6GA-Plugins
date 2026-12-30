#include "np3_parse.h"
#include <stddef.h>
#include <string.h>

static void np3_put16(uint8_t *p, unsigned v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

size_t np3_fixture(uint8_t out[NP3_MAX_BYTES])
{
    /* Synthetic 0310 with a straight curve and non-neutral color controls. */
    static const uint16_t pairs[] = {
        0x0020, 0, 0xff01, 0x8904, 0x7e04, 0xff04, 0xff04, 0xff04,
        0xff04, 0xff00, 0xff00, 0xff04, 0xff01, 0xff01, 0xff01, 0xff01,
        0xff01, 0x8001, 0xff0a, 0x8304, 0xff04, 0xff04,
        0x0101, 0x0101, 0x0101, 0x0101, 0x0101, 0x7301
    };
    static const uint8_t grades[] = {
        0x81, 0x67, 228, 28, 0x80, 0x20, 130, 135, 255, 255, 255, 255,
        1, 1, 1, 0, 178, 1, 127, 1
    };
    memset(out, 0, NP3_MAX_BYTES);
    memcpy(out, "NCP", 3);
    size_t at = 4;
    for (unsigned i = 1; i <= 32; ++i) {
        uint8_t *p = out + at + 8;
        unsigned n;
        if (i == 1) {
            n = 4;
            memcpy(p, "0310", n);
        } else if (i == 2) {
            n = 20;
            memcpy(p, "Test Light", 10);
        } else if (i <= 30) {
            n = 2;
            np3_put16(p, pairs[i-3]);
        } else if (i == 31) {
            n = 28;
            memset(p, 128, 24);
            p[0] = 28;
            p[1] = 228;
            p[2] = 255;
            p[23] = 132;
            memset(p + 24, 1, 3);
        } else {
            n = sizeof grades;
            memcpy(p, grades, n);
        }
        out[at+2] = (uint8_t)i;
        out[at+7] = (uint8_t)n;
        at += 8 + n;
    }
    out[at+3] = 2;
    np3_put16(out + at + 6, 578);
    at += 8;
    const uint8_t header[] = { 'I', '0', 0, 255, 0, 255, 1, 0, 2, 0, 0, 255, 255 };
    memcpy(out + at, header, sizeof header);
    for (unsigned i = 0; i <= 256; ++i)
        np3_put16(out + at + 64 + 2*i, (i * 32767u + 128u) / 256u);
    return at + 578 + 4; /* Optional zero terminator. */
}

#ifndef NP3_FIXTURE_ONLY
#include <assert.h>

int main(void)
{
    uint8_t buf[NP3_MAX_BYTES + 1], *b = buf + 1; /* Unaligned TLVs. */
    Np3Recipe r;
    uint32_t n = (uint32_t)np3_fixture(b);
    assert(n == 978 && np3_parse(b, n, &r) == 1);
    assert(r.version == 0x310 && !strcmp(r.name, "Test Light"));
    assert(r.curve_offset == 396 && r.curve[0] == 0 && r.curve[128] == 16384);
    assert(r.curve[256] == 32767 && r.saturation == -13);
    assert(r.sharpen_q4 == 9 && r.clarity_q4 == -2 && r.mid_sharpen_q4 == 3);
    assert(r.mixer[0][0] == -100 && r.mixer[0][1] == 100);
    assert(r.mixer[0][2] == NP3_UNSET && r.mixer[7][2] == 4);
    assert(r.grading[0].hue == 359 && r.grading[0].chroma == 100);
    assert(r.grading[0].brightness == -100 && r.grading[1].hue == 32);
    assert(r.grading[2].hue == NP3_HUE_UNSET && r.grading[2].chroma == NP3_UNSET);
    assert(r.blending == 50 && r.balance == -1);
    assert(!np3_parse(NULL, n, &r) && !np3_parse(b, n, NULL));
    assert(!np3_parse(b, UINT32_MAX, &r) && !np3_parse(b, n + 1, &r));
    for (uint32_t i = 0; i < n; ++i)
        assert(np3_parse(b, i, &r) == (i == n - 4));

    static const struct { unsigned offset; uint8_t bad; } corrupt[] = {
        {0, 0}, {8, 255}, {14, '2'}, {24, 0}, {24, 31}, {43, 'X'},
        {46, 2}, {52, 1}, {82, 165}, {93, 0}, {242, 107}, {272, 128},
        {322, 27}, {332, 229}, {356, 0}, {369, 104}, {370, 127}, {384, 229},
        {387, 0}, {391, 3}, {395, 0}, {396, 0}, {404, 21}, {407, 0}, {459, 1},
        {460, 1}, {464, 128}, {464, 0}, {973, 254}, {977, 1}
    };
    unsigned char saved[sizeof r];
    memcpy(saved, &r, sizeof r);
    for (unsigned i = 0; i < sizeof corrupt / sizeof *corrupt; ++i) {
        uint8_t *p = b + corrupt[i].offset, old = *p;
        *p = corrupt[i].bad;
        assert(!np3_parse(b, n, &r) && !memcmp(saved, &r, sizeof r));
        *p = old;
    }
    memset(b + 24, ' ', 19);
    assert(!np3_parse(b, n, &r));
    np3_fixture(b);
    b[14] = '0';
    assert(!np3_parse(b, n, &r)); /* 0300 with 0310 fields. */
    b[82] = 0;
    b[92] = 255;
    memmove(b + 264, b + 388, n - 388);
    n -= 124;
    assert(np3_parse(b, n, &r) && r.curve_offset == 272);
    assert(r.sharpen_q4 == NP3_DETAIL_RAW_ZERO && r.clarity_q4 == NP3_UNSET);
    memmove(b + 244, b + 264, n - 264); /* Drop optional 1700 and 1800. */
    n -= 20;
    assert(np3_parse(b, n, &r) && r.version == 0x300 && r.curve_offset == 252);
    assert(r.saturation == NP3_UNSET && r.mixer[7][2] == NP3_UNSET);
    assert(r.grading[0].hue == NP3_HUE_UNSET && r.balance == NP3_UNSET);
    memmove(b + 4, b + 244, n - 244);
    assert(!np3_parse(b, n - 240, &r)); /* Curve alone. */
    memset(b, 0, NP3_MAX_BYTES);
    assert(!np3_parse(b, n, &r));
    return 0;
}
#endif
