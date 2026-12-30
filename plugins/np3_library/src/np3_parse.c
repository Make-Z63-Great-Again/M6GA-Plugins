#include "np3_parse.h"

static uint16_t be16(const uint8_t *p)
{
    return (uint16_t)((p[0] << 8) | p[1]);
}

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)be16(p) << 16) | be16(p + 2);
}

static int valid_name(const uint8_t *p)
{
    unsigned n = 0;
    int visible = 0;
    for (; n < 20 && p[n]; ++n) {
        if (p[n] < 32 || p[n] > 126) return 0;
        if (p[n] != ' ') visible = 1;
    }
    if (!visible || n == 20) return 0;
    for (; n < 20; ++n) if (p[n]) return 0;
    return 1;
}

static int valid_curve(const uint8_t *p)
{
    unsigned count = p[8];
    if (be32(p) != 0x493000ffu || be32(p + 4) != 0x00ff0100u || count > 20)
        return 0;
    if (count && (p[9] != 0 || p[7 + count * 2] != 255)) return 0;
    for (unsigned i = 1; i < count; ++i)
        if (p[9 + 2*i] <= p[7 + 2*i]) return 0;
    for (unsigned i = 9 + 2*count; i < 64; ++i) if (p[i]) return 0;

    p += 64;
    if (be16(p) != 0 || be16(p + 512) != 32767) return 0;
    for (unsigned i = 2; i <= 512; i += 2)
        if (be16(p + i) < be16(p + i - 2)) return 0;
    return 1;
}

static int valid_level(uint8_t raw, int low, int high)
{
    return raw == 255 || (raw - 128 >= low && raw - 128 <= high);
}

static int valid_color(const uint8_t *mix, const uint8_t *grade)
{
    if (be32(mix + 24) != 0x01010100u || be32(grade + 12) != 0x01010100u)
        return 0;
    for (unsigned i = 0; i < 24; ++i)
        if (!valid_level(mix[i], -100, 100)) return 0;
    for (unsigned i = 0; i < 12; i += 4) {
        uint16_t h = be16(grade + i);
        if (h != 0xffff && (h < 0x8000 || h > 0x8167)) return 0;
        if (!valid_level(grade[i+2], 0, 100) || !valid_level(grade[i+3], -100, 100))
            return 0;
    }
    return grade[17] == 1 && grade[19] == 1 &&
           valid_level(grade[16], 0, 100) && valid_level(grade[18], -100, 100);
}

/* Index is the tag divided by 0x100. Accept only known encodings for opaque slots. */
static int valid_pair(unsigned index, const uint8_t *p)
{
    static const uint16_t fixed[] = {
        /* 03..07 */ 0x0020, 0x0000, 0xff01, 0, 0,
        /* 08..0f */ 0xff04, 0xff04, 0xff04, 0xff04, 0xff00, 0xff00, 0xff04, 0xff01,
        /* 10..18 */ 0xff01, 0xff01, 0xff01, 0xff01, 0x8001, 0xff0a, 0, 0xff04, 0xff04
    };
    if (index == 6 || index == 7 || index == 0x16) {
        int ok = index == 6 ? valid_level(p[0], -12, 36) : valid_level(p[0], -20, 20);
        return p[1] == 4 && (p[0] == 0 || ok);
    }
    if (index <= 0x18) return be16(p) == fixed[index - 3];
    if (index == 0x1e) return p[1] == 1 && valid_level(p[0], -100, 100);
    return be16(p) == 0x0101; /* The custom curve replaces all five tone controls. */
}

static int8_t level(uint8_t raw)
{
    return (int8_t)(raw - 128); /* 0xff -> NP3_UNSET, 0x00 -> NP3_DETAIL_RAW_ZERO */
}

int np3_parse(const uint8_t *data, uint32_t bytes, Np3Recipe *out)
{
    const uint8_t *f[0x21];
    uint32_t at = 4, version = 0;
    unsigned last = 0x20;
    if (!data || !out || bytes < 4 || bytes > NP3_MAX_BYTES || be32(data) != 0x4e435000u)
        return 0;

    /* Walk the schema in order. Never advance by an untrusted TLV length. */
    for (unsigned i = 1; i <= last; ++i) {
        if (bytes - at < 8) return 0;
        uint32_t tag = be32(data + at);
        /* Only 0300 may omit 0x1700 and/or 0x1800. */
        if (version == 0x300 && i > 0x16 && tag != i * 256u) continue;
        unsigned size = 2;
        if (i == 1) size = 4;
        if (i == 2 || i == 0x20) size = 20;
        if (i == 0x1f) size = 28;
        if (tag != i * 256u || be32(data + at + 4) != size || bytes - at < 8 + size)
            return 0;
        f[i] = data + at + 8;
        at += 8 + size;
        if (i == 1) {
            uint32_t v = be32(f[i]);
            if (v == 0x30333130u) version = 0x310;
            else if (v == 0x30333030u) {
                version = 0x300;
                last = 0x18;
            } else return 0;
        }
        if (size == 2 && !valid_pair(i, f[i])) return 0;
    }

    int flex = version == 0x310;
    if (!valid_name(f[2]) || (flex && !valid_color(f[0x1f], f[0x20]))) return 0;
    if (bytes - at < 8 || be32(data + at) != 2 || be32(data + at + 4) != 578) return 0;
    at += 8;
    if (bytes - at != 578 && (bytes - at != 582 || be32(data + at + 578) != 0))
        return 0;
    if (!valid_curve(data + at)) return 0;

    /* Publish only after validation, without a second recipe on the EL0 stack. */
    out->version = version;
    for (unsigned i = 0; i < 20; ++i) out->name[i] = (char)f[2][i];
    out->name[20] = 0;
    out->curve_offset = at;
    for (unsigned i = 0; i < 257; ++i) out->curve[i] = be16(data + at + 64 + 2*i);
    out->sharpen_q4 = level(f[6][0]);
    out->clarity_q4 = level(f[7][0]);
    out->mid_sharpen_q4 = level(f[0x16][0]);
    out->saturation = flex ? level(f[0x1e][0]) : NP3_UNSET;
    for (unsigned i = 0; i < 24; ++i)
        out->mixer[i/3][i%3] = flex ? level(f[0x1f][i]) : NP3_UNSET;
    const uint8_t *g = flex ? f[0x20] : 0;
    for (unsigned i = 0; i < 3; ++i) {
        uint16_t h = flex ? be16(g + 4*i) : 0xffff;
        out->grading[i].hue = h == 0xffff ? NP3_HUE_UNSET : (uint16_t)(h - 0x8000);
        out->grading[i].chroma = flex ? level(g[4*i+2]) : NP3_UNSET;
        out->grading[i].brightness = flex ? level(g[4*i+3]) : NP3_UNSET;
    }
    out->blending = flex ? level(g[16]) : NP3_UNSET;
    out->balance = flex ? level(g[18]) : NP3_UNSET;
    return 1;
}
