#include "pixel_shift_nef.h"
#include "pixel_shift_he.h"
#include "pixel_shift_policy.h"
#ifdef FX_FREESTANDING
#include "fenestra_memory.h"
#else
#include <string.h>
#endif

/* The observed C2.01 NEFs use classic little-endian TIFF, one full-size
 * RGGB strip and a separate big-endian JPEG XS codestream. */
enum { ROOT = 1, EXIF, MAKER, MAKER_TAIL, BURST, SUB, HEADER, END };
enum { BYTE = 1, ASCII = 2, SHORT = 3, LONG = 4, RATIONAL = 5, UNDEFINED = 7 };

static uint32_t le16(const uint8_t *b)
{
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8);
}

static uint32_t le32(const uint8_t *b)
{
    return le16(b) | (le16(b + 2) << 16);
}

static uint32_t be16(const uint8_t *b)
{
    return ((uint32_t)b[0] << 8) | (uint32_t)b[1];
}

static int range(uint32_t offset, uint32_t n, uint32_t size)
{
    return offset <= size && n <= size - offset;
}

/* Reject duplicate tags, truncated directories and chained pages. */
static const uint8_t *directory(const uint8_t *b, uint32_t size, uint32_t offset)
{
    if (!range(offset, 2u, size)) return NULL;
    const uint8_t *d = b + offset;
    uint32_t n = le16(d);
    if (!n || !range(offset, 6u + 12u * n, size) || le32(d + 2u + 12u * n)) return NULL;
    for (uint32_t i = 1; i < n; ++i)
        if (le16(d + 2u + 12u * i) <= le16(d + 2u + 12u * (i - 1u))) return NULL;
    return d;
}

static const uint8_t *tag(const uint8_t *d, uint32_t id, uint32_t type, uint32_t count)
{
    if (!d) return NULL;
    for (uint32_t i = 0; i < le16(d); ++i) {
        const uint8_t *e = d + 2u + 12u * i;
        if (le16(e) == id && le16(e + 2) == type && (!count || le32(e + 4) == count)) return e;
    }
    return NULL;
}

static uint32_t scalar(const uint8_t *d, uint32_t id, uint32_t type)
{
    const uint8_t *e = tag(d, id, type, 1);
    return !e ? 0u : type == SHORT ? le16(e + 8) : le32(e + 8);
}

static int string_tag(const uint8_t *b, const uint8_t *d, uint32_t id, const char *s, uint32_t n)
{
    const uint8_t *e = tag(d, id, ASCII, 0);
    if (!e || le32(e + 4) < n || !range(le32(e + 8), le32(e + 4), PXS_NEF_CHUNK)) return 0;
    return !memcmp(b + le32(e + 8), s, n);
}

static int rational(const uint8_t *d, uint32_t base, uint32_t id, uint32_t out[2])
{
    uint32_t offset = scalar(d, id, RATIONAL);
    if (offset < base || !range(offset - base, 8, PXS_NEF_CHUNK)) return 0;
    const uint8_t *v = d + (offset - base);
    out[0] = le32(v);
    out[1] = le32(v + 4);
    return out[0] && out[1];
}

static int next(pxs_nef_probe *p, uint32_t phase, uint32_t off, uint32_t n)
{
    if (!range(off, n, p->size)) return PXS_NEF_INVALID;
    p->phase = phase;
    p->offset = off;
    p->bytes = n;
    return PXS_NEF_MORE;
}

int pxs_nef_start(pxs_nef_probe *p, uint64_t size)
{
    if (!p) return PXS_NEF_INVALID;
    memset(p, 0, sizeof(*p));
    if (size > UINT32_MAX) return PXS_NEF_INVALID;
    p->size = (uint32_t)size;
    return next(p, ROOT, 0, PXS_NEF_CHUNK);
}

static int root(pxs_nef_probe *p, const uint8_t *b)
{
    if (memcmp(b, "II*\0", 4) || le32(b + 4) < 8u) return PXS_NEF_INVALID;
    const uint8_t *d = directory(b, PXS_NEF_CHUNK, le32(b + 4));
    const uint8_t *sub = tag(d, 330, LONG, 0);
    if (!sub || !string_tag(b, d, 271, "NIKON CORPORATION", 18) ||
        !string_tag(b, d, 272, "NIKON Z6_3", 11) || !string_tag(b, d, 305, "Ver.02.01", 10))
        return PXS_NEF_INVALID;
    p->count = le32(sub + 4);
    if (p->count < 2 || p->count > PXS_NEF_SUBIFDS ||
        !range(le32(sub + 8), 4u * p->count, PXS_NEF_CHUNK)) return PXS_NEF_INVALID;
    for (uint32_t i = 0; i < p->count; ++i) {
        p->sub[i] = le32(b + le32(sub + 8) + 4u * i);
        if (p->sub[i] < PXS_NEF_CHUNK || (i && p->sub[i] <= p->sub[i - 1u])) return PXS_NEF_INVALID;
    }
    p->frame.orientation = scalar(d, 274, SHORT);
    uint32_t exif = scalar(d, 34665, LONG);
    if (!p->frame.orientation || p->frame.orientation > 8 || exif < PXS_NEF_CHUNK)
        return PXS_NEF_INVALID;
    return next(p, EXIF, exif, PXS_NEF_CHUNK);
}

static int exif(pxs_nef_probe *p, const uint8_t *b)
{
    const uint8_t *d = directory(b, PXS_NEF_CHUNK, 0);
    const uint8_t *m = tag(d, 37500, UNDEFINED, 0);
    pxs_nef_frame *f = &p->frame;
    f->iso = scalar(d, 34855, SHORT);
    if (!m || !f->iso || !rational(d, p->offset, 33434, f->exposure) ||
        !rational(d, p->offset, 33437, f->aperture) || !rational(d, p->offset, 37386, f->focal))
        return PXS_NEF_INVALID;
    p->maker = le32(m + 8);
    p->maker_size = le32(m + 4);
    if (p->maker < p->offset + 6u + 12u * le16(d) || p->maker_size < sizeof(p->note) ||
        !range(p->maker, p->maker_size, p->sub[0])) return PXS_NEF_INVALID;
    return next(p, MAKER, p->maker, PXS_NEF_CHUNK);
}

static int maker(pxs_nef_probe *p)
{
    const uint8_t *base = p->note + 10;
    uint32_t available = (uint32_t)sizeof(p->note) - 10u;
    if (memcmp(p->note, "Nikon\0\x02\x11\0\0II*\0", 14) || le32(base + 4) < 8u) return PXS_NEF_INVALID;
    const uint8_t *d = directory(base, available, le32(base + 4));
    const uint8_t *body = tag(d, 0x1d, ASCII, 8), *black = tag(d, 0x3d, SHORT, 4);
    const uint8_t *crop = tag(d, 0x45, SHORT, 4), *burst = tag(d, 0x56, UNDEFINED, 16);
    const uint8_t *shift = tag(d, 0x5e, UNDEFINED, 28);
    if (!body || !black || !crop || !burst || !shift || !range(le32(body + 8), 8, available) ||
        !range(le32(black + 8), 8, available) || !range(le32(crop + 8), 8, available) ||
        !range(le32(burst + 8), 16, p->maker_size - 10u)) return PXS_NEF_INVALID;
    /* Read both records in one bounded request. Use their TIFF offsets. */
    uint32_t start = le32(burst + 8), at = le32(shift + 8);
    if (start < le32(base + 4) + 6u + 12u * le16(d) || at < start + 16u ||
        !range(at, 28u, p->maker_size - 10u) || at - start > PXS_NEF_CHUNK - 28u)
        return PXS_NEF_INVALID;
    pxs_nef_frame *f = &p->frame;
    memcpy(f->body, base + le32(body + 8), 8);
    memcpy(f->black, base + le32(black + 8), 8);
    memcpy(f->crop, base + le32(crop + 8), 8);
    f->shutter = scalar(d, 0xa7, LONG);
    if (!f->shutter || !f->body[0] || f->body[7]) return PXS_NEF_INVALID;
    return next(p, BURST, p->maker + 10u + start, at - start + 28u);
}

static int sub_ifd(pxs_nef_probe *p, const uint8_t *b)
{
    const uint8_t *d = directory(b, 256, 0);
    const uint8_t *type = tag(d, 254, LONG, 1);
    if (!type || le32(type + 8) > 1u) return PXS_NEF_INVALID;
    pxs_nef_frame *f = &p->frame;
    if (!le32(type + 8)) {
        const uint8_t *cell = tag(d, 33421, SHORT, 2), *pattern = tag(d, 33422, BYTE, 4);
        if (f->strip || !cell || le32(cell + 8) != 0x00020002u ||
            !pattern || memcmp(pattern + 8, "\0\1\1\2", 4) ||
            scalar(d, 258, SHORT) != 14 || scalar(d, 259, SHORT) != 34713 ||
            scalar(d, 262, SHORT) != 32803 || scalar(d, 277, SHORT) != 1 ||
            scalar(d, 284, SHORT) != 1) return PXS_NEF_INVALID;
        f->width = scalar(d, 256, LONG);
        f->height = scalar(d, 257, LONG);
        f->strip = scalar(d, 273, LONG);
        f->length = scalar(d, 279, LONG);
        if (f->width != PXS_HE_WIDTH || f->height != PXS_HE_HEIGHT || scalar(d, 278, LONG) != f->height ||
            f->length < 158u || !range(f->strip, f->length, p->size)) return PXS_NEF_INVALID;
    }
    if (++p->index < p->count) return next(p, SUB, p->sub[p->index], 256);
    if (f->strip < p->offset + 6u + 12u * le16(d)) return PXS_NEF_INVALID;
    return next(p, HEADER, f->strip, PXS_HE_HEADER_BYTES + 6u);
}

int pxs_nef_feed(pxs_nef_probe *p, const uint8_t *b, uint32_t bytes)
{
    if (!p) return PXS_NEF_INVALID;
    uint32_t phase = p->phase;
    p->phase = 0;
    if (!b || bytes != p->bytes) return PXS_NEF_INVALID;
    switch (phase) {
    case ROOT: return root(p, b);
    case EXIF: return exif(p, b);
    case MAKER:
        memcpy(p->note, b, PXS_NEF_CHUNK);
        return next(p, MAKER_TAIL, p->maker + PXS_NEF_CHUNK, PXS_NEF_CHUNK);
    case MAKER_TAIL:
        memcpy(p->note + PXS_NEF_CHUNK, b, PXS_NEF_CHUNK);
        return maker(p);
    case BURST:
        if (bytes < 44u || memcmp(b, "0100", 4) || memcmp(b + bytes - 28u, "0100", 4))
            return PXS_NEF_INVALID;
        /* Ordinary continuous shooting can also set byte 12. Never infer a shift. */
        p->frame.burst = le32(b + 4);
        p->frame.ordinal = le32(b + 8);
        p->frame.shift_mode = b[bytes - 24u];
        p->frame.shift_code = b[bytes - 23u];
        return next(p, SUB, p->sub[0], 256);
    case SUB: return sub_ifd(p, b);
    case HEADER:
        if (!pxs_he_header_valid(b, bytes - 6u, p->frame.length) ||
            memcmp(b + PXS_HE_HEADER_BYTES, "\xff\x20\0\x04\0\0", 6)) return PXS_NEF_INVALID;
        return next(p, END, p->frame.strip + p->frame.length - 2u, 2);
    case END: return be16(b) == 0xff11 ? PXS_NEF_READY : PXS_NEF_INVALID;
    default: return PXS_NEF_INVALID;
    }
}

static int same_burst(const pxs_nef_frame *a, const pxs_nef_frame *b)
{
    return a->burst == b->burst &&
           a->shutter - a->ordinal == b->shutter - b->ordinal &&
           a->width == b->width && a->height == b->height && a->length == b->length &&
           a->orientation == b->orientation && a->iso == b->iso &&
           !memcmp(a->exposure, b->exposure, sizeof(a->exposure)) &&
           !memcmp(a->aperture, b->aperture, sizeof(a->aperture)) &&
           !memcmp(a->focal, b->focal, sizeof(a->focal)) &&
           !memcmp(a->body, b->body, sizeof(a->body)) &&
           !memcmp(a->black, b->black, sizeof(a->black)) &&
           !memcmp(a->crop, b->crop, sizeof(a->crop));
}

static uint32_t frame_code(uint32_t group, uint32_t ordinal)
{
    /* Eight shots use positions 1..4 and 17..20 of the full sequence. */
    return group == 8u && ordinal > 4u ? ordinal + 12u : ordinal;
}

int pxs_nef_add(pxs_nef_burst *burst, const pxs_nef_frame *frame, uint32_t group)
{
    if (!burst || !frame || !pxs_supported_group(group) || !frame->burst ||
        !frame->ordinal || frame->ordinal > group || frame->shutter < frame->ordinal)
        return PXS_NEF_INVALID;
    uint32_t code = frame_code(group, frame->ordinal);
    if (pxs_preferred_group((uint32_t)frame->shift_mode - 1u) != group || frame->shift_code != code)
        return PXS_NEF_INVALID;
    uint32_t bit = UINT32_C(1) << (frame->ordinal - 1u);
    if (burst->seen && (burst->group != group || (burst->seen & bit) ||
                        !same_burst(&burst->first, frame)))
        return PXS_NEF_INVALID;
    if (!burst->seen) {
        burst->group = group;
        burst->first = *frame;
    }
    burst->seen |= bit;
    return burst->seen == (UINT32_MAX >> (32u - group)) ? PXS_NEF_READY : PXS_NEF_MORE;
}

int pxs_nef_job(const pxs_nef_burst *burst, nefx_job *job)
{
    if (!burst || !job || !pxs_supported_group(burst->group) ||
        burst->seen != (UINT32_MAX >> (32u - burst->group)) ||
        burst->first.width != PXS_HE_WIDTH || burst->first.height != PXS_HE_HEIGHT) return 0;
    const int32_t scale = burst->group < 16u ? 1 : 2;
    *job = (nefx_job){.width = PXS_HE_WIDTH, .height = PXS_HE_HEIGHT,
                      .frame_count = burst->group, .sample_bits = 14u, .cfa = NEFX_RGGB,
                      .layout = scale == 1 ? NEFX_LAYOUT_RGB : NEFX_LAYOUT_RGB_2X};
    /* C2.01: one full-pixel cycle within each half-pixel phase. Source X is
     * opposite the first command axis. The second pass samples two rows up. */
    static const int8_t x[4] = {0, 1, 1, 0}, y[4] = {0, 0, 1, 1};
    for (uint32_t n = 0; n < burst->group; ++n) {
        const uint32_t p = frame_code(burst->group, n + 1u) - 1u;
        const uint32_t i = p & 3u, j = (p >> 2) & 3u;
        job->shift[n].dx = -scale * x[i] - x[j];
        job->shift[n].dy = -scale * (y[i] + (p >= 16u ? 2 : 0)) - y[j];
    }
    return 1;
}
