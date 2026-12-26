#include "xmp_meta_core.h"

#if __CHAR_BIT__ != 8 || !defined(UINTPTR_MAX)
#error "This core requires 8-bit bytes and a flat uintptr_t address space"
#endif

static size_t core_strlen(const char *s)
{
    size_t n = 0;
    while (s[n] != '\0')
        ++n;
    return n;
}

static void *core_memcpy(void *dst, const void *src, size_t n)
{
    unsigned char *d = dst;
    const unsigned char *s = src;
    while (n-- != 0u)
        *d++ = *s++;
    return dst;
}

static const char xml_start[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\">\n"
    " <rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">\n"
    "  <rdf:Description rdf:about=\"\"\n"
    "   xmlns:crs=\"" XMP_META_CRS_NS "\"\n"
    "   crs:HasSettings=\"True\" crs:HasCrop=\"True\" crs:CropAngle=\"0\"\n";
static const char xml_end[] =
    "  />\n"
    " </rdf:RDF>\n"
    "</x:xmpmeta>\n";
static const char xml_private[] = "   xmlns:z63edit=\"" XMP_META_PRIVATE_NS "\"\n";
static const char xml_desqueeze[] = "   z63edit:HorizontalDesqueeze=\"";
static const char xml_name[] = "   crs:RawFileName=\"";
static const char xml_attr_end[] = "\"\n";

static int spans_overlap(const void *a, size_t na, const void *b, size_t nb)
{
    uintptr_t ia = (uintptr_t)a, ib = (uintptr_t)b;
    if (na == 0 || nb == 0)
        return 0;
    return ia <= ib ? ib - ia < na : ia - ib < nb;
}

/* Round Scale * n/d from an exact proper, nonnegative fraction.
   Long division avoids overflow in n*Scale; the bounded geometry's d is
   below 2e12 and each multiplication only grows a remainder by 10. */
static uint32_t round_edge(uint64_t n, uint64_t d)
{
    uint32_t edge = 0;
    unsigned i;
    for (i = 0; i < 9; ++i) {
        n *= UINT64_C(10);
        edge = edge * UINT32_C(10) + (uint32_t)(n / d);
        n %= d;
    }
    if (n * UINT64_C(2) >= d)
        ++edge;
    return edge;
}

xmp_meta_status xmp_meta_center_crop(const xmp_meta_crop_request *request,
                                    xmp_meta_crop *out)
{
    uint32_t numer, denom, factor;
    uint64_t source_w, target_w;
    xmp_meta_crop c = { 0, 0, XMP_META_SCALE, XMP_META_SCALE };
    if (request == NULL || out == NULL)
        return XMP_META_INVALID;
    if (spans_overlap(request, sizeof *request, out, sizeof *out))
        return XMP_META_OVERLAP;
    if (request->width == 0 || request->height == 0 ||
        request->width > XMP_META_MAX_DIMENSION ||
        request->height > XMP_META_MAX_DIMENSION)
        return XMP_META_RANGE;
    switch (request->aspect) {
    case XMP_META_ASPECT_4_3: numer = 4; denom = 3; break;
    case XMP_META_ASPECT_239_100: numer = 239; denom = 100; break;
    case XMP_META_ASPECT_65_24: numer = 65; denom = 24; break;
    default: return XMP_META_RANGE;
    }
    factor = request->desqueeze_milli;
    if (factor == 0)
        factor = 1000;
    else if (factor < 1250 || factor > 2000)
        return XMP_META_RANGE;
    source_w = (uint64_t)request->width * factor * denom;
    target_w = (uint64_t)request->height * numer * UINT64_C(1000);
    if (source_w > target_w) {
        c.left = round_edge(source_w - target_w, source_w * UINT64_C(2));
        c.right = XMP_META_SCALE - c.left;
    } else if (source_w < target_w) {
        c.top = round_edge(target_w - source_w, target_w * UINT64_C(2));
        c.bottom = XMP_META_SCALE - c.top;
    }
    *out = c;
    return XMP_META_OK;
}

/* Decodes one canonical UTF-8 sequence, rejecting all characters disallowed
   by XML 1.0 (including NUL, surrogate code points, FFFE and FFFF). */
static size_t utf8_xml_char(const unsigned char *p, size_t left)
{
    uint32_t cp, min;
    unsigned char lead = p[0];
    size_t i, count;
    if (lead < 0x80) {
        return (lead >= 0x20 || lead == 0x09 || lead == 0x0a || lead == 0x0d)
               ? 1u : 0u;
    } else if (lead >= 0xc2 && lead <= 0xdf) {
        cp = lead & 0x1fu; min = 0x80; count = 2;
    } else if (lead >= 0xe0 && lead <= 0xef) {
        cp = lead & 0x0fu; min = 0x800; count = 3;
    } else if (lead >= 0xf0 && lead <= 0xf4) {
        cp = lead & 0x07u; min = 0x10000; count = 4;
    } else {
        return 0;
    }
    if (left < count)
        return 0;
    for (i = 1; i < count; ++i) {
        if ((p[i] & 0xc0u) != 0x80u)
            return 0;
        cp = (cp << 6) | (p[i] & 0x3fu);
    }
    if (cp < min || cp > UINT32_C(0x10ffff) ||
        (cp >= 0xd800 && cp <= 0xdfff) || cp == 0xfffe || cp == 0xffff)
        return 0;
    return count;
}

static const char *escape_xml(unsigned char c)
{
    switch (c) {
    case '&': return "&amp;";
    case '<': return "&lt;";
    case '>': return "&gt;";
    case '"': return "&quot;";
    case '\'': return "&apos;";
    case '\t': return "&#x9;";
    case '\n': return "&#xA;";
    case '\r': return "&#xD;";
    default: return NULL;
    }
}

static xmp_meta_status name_capacity(const char *name, size_t name_len, size_t *length)
{
    size_t i = 0, bytes = 0;
    if (name_len > XMP_META_MAX_FILENAME_BYTES)
        return XMP_META_RANGE;
    if (name_len != 0 && name == NULL)
        return XMP_META_INVALID;
    if ((name_len == 1 && name[0] == '.') ||
        (name_len == 2 && name[0] == '.' && name[1] == '.'))
        return XMP_META_INVALID;
    while (i < name_len) {
        unsigned char c = (unsigned char)name[i];
        size_t count = utf8_xml_char((const unsigned char *)name + i, name_len - i);
        const char *escape;
        if (count == 0)
            return XMP_META_XML_TEXT;
        if (c == '/' || c == '\\')
            return XMP_META_INVALID;
        escape = escape_xml(c);
        bytes += escape == NULL ? count : core_strlen(escape);
        i += count;
    }
    *length = bytes;
    return XMP_META_OK;
}

static const char *const coord_attrs[] = {
    "   crs:CropLeft=\"", "   crs:CropTop=\"",
    "   crs:CropRight=\"", "   crs:CropBottom=\""
};

static xmp_meta_status prepare_packet(const xmp_meta_crop_request *request,
                                      const char *name, size_t name_len,
                                      xmp_meta_crop *crop, size_t *required)
{
    size_t escaped, n, i;
    xmp_meta_status st = xmp_meta_center_crop(request, crop);
    if (st != XMP_META_OK)
        return st;
    st = name_capacity(name, name_len, &escaped);
    if (st != XMP_META_OK)
        return st;
    /* Max escaped filename size is 255*6; fixed fragments fit well below
       64 KiB. No caller-controlled addition or unbounded scanning occurs. */
    n = sizeof(xml_start) + sizeof(xml_end) - 1; /* Retains one NUL. */
    for (i = 0; i < sizeof coord_attrs / sizeof coord_attrs[0]; ++i)
        n += core_strlen(coord_attrs[i]) + 11 + sizeof(xml_attr_end) - 1;
    if (request->desqueeze_milli != 0)
        n += sizeof(xml_private) - 1 + sizeof(xml_desqueeze) - 1 +
             5 + sizeof(xml_attr_end) - 1;
    if (name_len != 0)
        n += sizeof(xml_name) - 1 + escaped + sizeof(xml_attr_end) - 1;
    *required = n;
    return XMP_META_OK;
}

xmp_meta_status xmp_meta_measure(const xmp_meta_crop_request *request,
                                const char *raw_name, size_t raw_name_len,
                                size_t *required)
{
    xmp_meta_crop crop;
    size_t n;
    xmp_meta_status st;
    if (required == NULL)
        return XMP_META_INVALID;
    st = prepare_packet(request, raw_name, raw_name_len, &crop, &n);
    if (st != XMP_META_OK)
        return st;
    if (spans_overlap(required, sizeof *required, request, sizeof *request) ||
        spans_overlap(required, sizeof *required, raw_name, raw_name_len))
        return XMP_META_OVERLAP;
    *required = n;
    return XMP_META_OK;
}

static char *append_bytes(char *out, const char *s, size_t n)
{
    core_memcpy(out, s, n);
    return out + n;
}

static char *put_fixed(char *out, uint32_t v, uint32_t scale, unsigned places)
{
    *out++ = (char)('0' + v / scale);
    *out++ = '.';
    v %= scale;
    while (places-- > 0) {
        scale /= 10;
        *out++ = (char)('0' + v / scale);
        v %= scale;
    }
    return out;
}

xmp_meta_status xmp_meta_write(const xmp_meta_crop_request *request,
                              const char *raw_name, size_t raw_name_len,
                              char *out, size_t capacity)
{
    xmp_meta_crop crop;
    size_t n, i;
    uint32_t coord[4];
    char *p;
    xmp_meta_status st;
    if (out == NULL)
        return XMP_META_INVALID;
    st = prepare_packet(request, raw_name, raw_name_len, &crop, &n);
    if (st != XMP_META_OK)
        return st;
    if (capacity < n)
        return XMP_META_CAPACITY;
    if (spans_overlap(out, n, request, sizeof *request) ||
        spans_overlap(out, n, raw_name, raw_name_len))
        return XMP_META_OVERLAP;
    coord[0] = crop.left;
    coord[1] = crop.top;
    coord[2] = crop.right;
    coord[3] = crop.bottom;
    p = append_bytes(out, xml_start, sizeof(xml_start) - 1);
    for (i = 0; i < sizeof coord / sizeof coord[0]; ++i) {
        p = append_bytes(p, coord_attrs[i], core_strlen(coord_attrs[i]));
        p = put_fixed(p, coord[i], XMP_META_SCALE, 9);
        p = append_bytes(p, xml_attr_end, sizeof(xml_attr_end) - 1);
    }
    if (request->desqueeze_milli != 0) {
        p = append_bytes(p, xml_private, sizeof(xml_private) - 1);
        p = append_bytes(p, xml_desqueeze, sizeof(xml_desqueeze) - 1);
        p = put_fixed(p, request->desqueeze_milli, 1000, 3);
        p = append_bytes(p, xml_attr_end, sizeof(xml_attr_end) - 1);
    }
    if (raw_name_len != 0) {
        p = append_bytes(p, xml_name, sizeof(xml_name) - 1);
        for (i = 0; i < raw_name_len; ++i) {
            const char *escape = escape_xml((unsigned char)raw_name[i]);
            if (escape == NULL)
                *p++ = raw_name[i];
            else
                p = append_bytes(p, escape, core_strlen(escape));
        }
        p = append_bytes(p, xml_attr_end, sizeof(xml_attr_end) - 1);
    }
    (void)append_bytes(p, xml_end, sizeof(xml_end)); /* Includes NUL. */
    return XMP_META_OK;
}

static uint32_t crc32_iso_hdlc(const unsigned char *src, size_t len)
{
    uint32_t crc = UINT32_MAX;
    size_t i;
    unsigned b;
    for (i = 0; i < len; ++i) {
        crc ^= src[i];
        for (b = 0; b < 8; ++b)
            crc = (crc >> 1) ^ (UINT32_C(0xedb88320) & (UINT32_C(0) - (crc & 1u)));
    }
    return ~crc;
}

xmp_meta_status xmp_meta_check_overlay(const unsigned char *source,
                                      size_t source_len,
                                      const xmp_meta_patch *patches,
                                      size_t patch_count)
{
    size_t i, j;
    if (source == NULL || (patch_count != 0 && patches == NULL))
        return XMP_META_INVALID;
    if (source_len == 0 || source_len > XMP_META_MAX_COPY_BYTES ||
        patch_count > XMP_META_MAX_PATCHES)
        return XMP_META_RANGE;
    for (i = 0; i < patch_count; ++i) {
        const xmp_meta_patch *p = &patches[i];
        if (p->replacement == NULL)
            return XMP_META_INVALID;
        if (p->offset > source_len || p->size == 0 ||
            p->size > source_len - p->offset)
            return XMP_META_RANGE;
        for (j = 0; j < i; ++j)
            if (p->offset < patches[j].offset + patches[j].size &&
                patches[j].offset < p->offset + p->size)
                return XMP_META_OVERLAP;
    }
    for (i = 0; i < patch_count; ++i) {
        const xmp_meta_patch *p = &patches[i];
        if (crc32_iso_hdlc(source + p->offset, p->size) != p->old_crc32)
            return XMP_META_CRC_MISMATCH;
    }
    return XMP_META_OK;
}

xmp_meta_status xmp_meta_copy_overlay(const unsigned char *source,
                                     size_t source_len,
                                     const xmp_meta_patch *patches,
                                     size_t patch_count,
                                     unsigned char *dst, size_t dst_capacity)
{
    size_t i;
    xmp_meta_status st;
    if (dst == NULL)
        return XMP_META_INVALID;
    if (dst_capacity < source_len)
        return XMP_META_CAPACITY;
    st = xmp_meta_check_overlay(source, source_len, patches, patch_count);
    if (st != XMP_META_OK)
        return st;
    if (spans_overlap(dst, source_len, source, source_len) ||
        spans_overlap(dst, source_len, patches, patch_count * sizeof *patches))
        return XMP_META_OVERLAP;
    for (i = 0; i < patch_count; ++i)
        if (spans_overlap(dst, source_len, patches[i].replacement, patches[i].size))
            return XMP_META_OVERLAP;
    core_memcpy(dst, source, source_len);
    for (i = 0; i < patch_count; ++i)
        core_memcpy(dst + patches[i].offset, patches[i].replacement, patches[i].size);
    return XMP_META_OK;
}
