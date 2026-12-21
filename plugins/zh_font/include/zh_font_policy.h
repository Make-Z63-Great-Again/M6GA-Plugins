#ifndef M6GA_ZH_FONT_POLICY_H
#define M6GA_ZH_FONT_POLICY_H
#include <stdint.h>
enum {
    ZHF_OK = 0, ZHF_ALREADY_ACTIVE = 1, ZHF_REUSED_CACHE = 2,
    ZHF_ERR_INVALID = -1, ZHF_ERR_NOT_ACTIVE = -2, ZHF_ERR_CACHE_FULL = -3,
    ZHF_ERR_OPEN = -4, ZHF_ERR_SIZE = -5, ZHF_ERR_ALLOC = -6,
    ZHF_ERR_READ = -7, ZHF_ERR_FORMAT = -8, ZHF_ERR_CORRUPT = -9
};
enum {
    ZHF_CACHE_MAX = 24u, ZHF_CACHE_SAFE_LIMIT = 23u,
    ZHF_HIF_MIN_BYTES = 52u, ZHF_HIF_MAX_BYTES = 4u * 1024u * 1024u
};
typedef struct {
    uint32_t flags,hdr_size,cmap_off,cmap_span,loca_off,loca_span,glyf_off;
} ZhFontHeader;
int zh_hif_parse_header(const uint8_t hdr[64],uint32_t size,ZhFontHeader *out);
int zh_hif_validate_cmap(const ZhFontHeader *header,const uint8_t *cmap,uint32_t bytes);
int zh_hif_validate_loca(const ZhFontHeader *header,const uint8_t *loca,uint32_t bytes);
#endif
