#include "zh_font_policy.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

int main(void)
{
    uint8_t hdr[64] = {0};
    hdr[0] = 'h'; hdr[1] = 'i'; hdr[2] = 'f'; hdr[3] = 1u;
    put32(hdr + 0x28u, 52u);
    put32(hdr + 0x2Cu, 72u);
    put32(hdr + 0x30u, 96u);
    ZhFontHeader parsed;
    assert(zh_hif_parse_header(hdr, 128u, &parsed) == ZHF_OK);
    assert(parsed.hdr_size == 52u && parsed.cmap_span == 20u &&
           parsed.loca_span == 24u);
    uint8_t cmap[2] = {2u, 0u};
    uint8_t loca[10] = {1u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 1u, 0u};
    assert(zh_hif_validate_cmap(&parsed, cmap, 2u) == ZHF_OK);
    assert(zh_hif_validate_loca(&parsed, loca, 10u) == ZHF_OK);
    cmap[0] = 1u;
    assert(zh_hif_validate_cmap(&parsed, cmap, 2u) == ZHF_ERR_FORMAT);
    loca[0] = 0u;
    assert(zh_hif_validate_loca(&parsed, loca, 10u) == ZHF_ERR_FORMAT);
    hdr[0] = 'x';
    assert(zh_hif_parse_header(hdr, 128u, &parsed) == ZHF_ERR_FORMAT);
    puts("PASS zh font HIF validation");
    return 0;
}
