#include "zh_font_policy.h"

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

int zh_hif_parse_header(const uint8_t hdr[64], uint32_t size, ZhFontHeader *out)
{
    if (!hdr || !out || size < ZHF_HIF_MIN_BYTES ||
        size > ZHF_HIF_MAX_BYTES || hdr[0] != (uint8_t)'h' ||
        hdr[1] != (uint8_t)'i' || hdr[2] != (uint8_t)'f' || hdr[3] != 1u)
        return ZHF_ERR_FORMAT;
    uint16_t flags = rd16(hdr + 6u);
    uint32_t hdr_size = (flags & 2u) ? 64u : 52u;
    if (size < hdr_size) return ZHF_ERR_FORMAT;
    uint32_t cmap_off = rd32(hdr + 0x28u);
    uint32_t loca_off = rd32(hdr + 0x2Cu);
    uint32_t glyf_off = rd32(hdr + 0x30u);
    if (cmap_off < hdr_size || cmap_off >= loca_off ||
        loca_off >= glyf_off || glyf_off >= size)
        return ZHF_ERR_FORMAT;
    uint32_t cmap_span = loca_off - cmap_off;
    uint32_t loca_span = glyf_off - loca_off;
    if (cmap_span < 2u || loca_span < 10u) return ZHF_ERR_FORMAT;
    out->flags = flags;
    out->hdr_size = hdr_size;
    out->cmap_off = cmap_off;
    out->cmap_span = cmap_span;
    out->loca_off = loca_off;
    out->loca_span = loca_span;
    out->glyf_off = glyf_off;
    return ZHF_OK;
}

int zh_hif_validate_cmap(const ZhFontHeader *header, const uint8_t *cmap, uint32_t bytes)
{
    if (!header || !cmap || bytes < 2u || bytes > header->cmap_span)
        return ZHF_ERR_FORMAT;
    if (header->flags & 4u)
        return cmap[0] != 0u ? ZHF_OK : ZHF_ERR_FORMAT;
    uint16_t ranges = rd16(cmap);
    return ranges >= 2u && 2u + (uint64_t)ranges * 6u <= header->cmap_span
        ? ZHF_OK : ZHF_ERR_FORMAT;
}

int zh_hif_validate_loca(const ZhFontHeader *header, const uint8_t *loca, uint32_t bytes)
{
    if (!header || !loca || bytes < 10u || bytes > header->loca_span)
        return ZHF_ERR_FORMAT;
    uint16_t chunks = rd16(loca);
    uint16_t first = rd16(loca + 8u);
    return chunks != 0u && 10u + (uint64_t)first * 2u <= header->loca_span
        ? ZHF_OK : ZHF_ERR_FORMAT;
}
