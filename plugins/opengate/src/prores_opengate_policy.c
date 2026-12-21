#include "prores_opengate_policy.h"

#include "opengate_policy.h"

#include <stddef.h>

/* Stock C2.01 rate rows. ProRes 422 encodes the same full-height readout as
 * the RAW plan scaled by the 422 frame width: 6K 5376*4040/6060 = 3584,
 * 4K 3840*2692/4040 = 2560 (floor). RAW keeps the plan's own height. */
const OgProResStockRow og_prores_rows[2][2] = {
    /* ProRes 422 */
    {{3840u, 2160u, 2560u}, {5376u, 3024u, 3584u}},
    /* ProRes RAW */
    {{4040u, 2276u, 2692u}, {6060u, 3410u, 4040u}},
};

/* Stock rate tables, one entry per row, in order. Rate is what stock
 * allocates for the row in Mbit/s; the 6K 60p/50p RAW rows carry none. */
const OgProResRateRow og_prores_rate_rows[] = {
    {5376u, 3024u, 30000u, 2013u}, /* 422 6K 30p */
    {5376u, 3024u, 25000u, 1678u}, /* 422 6K 25p */
    {5376u, 3024u, 24000u, 1615u}, /* 422 6K 24p */
    {3840u, 2160u, 60000u, 2055u}, /* 422 4K 60p */
    {3840u, 2160u, 50000u, 2055u},
    {3840u, 2160u, 30000u, 2055u},
    {3840u, 2160u, 25000u, 2055u},
    {3840u, 2160u, 24000u, 2055u},
    {6060u, 3410u, 30000u, 4998u}, /* RAW 6K 30p */
    {6060u, 3410u, 25000u, 4168u}, /* RAW 6K 25p */
    {6060u, 3410u, 24000u, 3998u}, /* RAW 6K 24p */
    {4040u, 2276u, 60000u, 4476u}, /* RAW 4K (largest of the size class) */
    {4040u, 2276u, 30000u, 4476u},
};
const uint32_t og_prores_rate_row_count =
    (uint32_t)(sizeof(og_prores_rate_rows) / sizeof(og_prores_rate_rows[0]));

/* ProRes RAW 6K 30p stays closed: the open 6060x4040 frame at 30p needs
 * about 5.9 Gbit/s at the stock per-pixel rate (4998 Mbit/s over 6060x3410),
 * more than any rate stock allocates to ProRes RAW. */
#define OG_RAW_6K_30P_MPS 4998u

static int og_kind_ok(uint32_t kind) {
    return kind == OG_KIND_4K || kind == OG_KIND_6K;
}

int fx_z63_opengate_file_supported(uint32_t file_type) {
    return file_type == OG_FILE_NRAW || file_type == OG_FILE_PRORES_422 ||
           file_type == OG_FILE_PRORES_RAW;
}

int fx_z63_opengate_prores_request_admitted(uint32_t file_type, uint32_t size_word,
                                            uint32_t rate_word) {
    uint32_t base = file_type == OG_FILE_PRORES_422 ? 1u : 3u;
    if (file_type != OG_FILE_PRORES_422 && file_type != OG_FILE_PRORES_RAW)
        return 0;
    return size_word - base <= 2u && rate_word - base <= 2u;
}

int fx_z63_opengate_rate_policy(uint32_t file_type, uint32_t kind, uint32_t rate) {
    if (!fx_z63_opengate_file_supported(file_type) || !og_kind_ok(kind) ||
        rate < OG_PRORES_RATE_30 || rate > OG_PRORES_RATE_24)
        return 0;
    if (file_type == OG_FILE_PRORES_RAW && kind == OG_KIND_6K &&
        rate == OG_PRORES_RATE_30)
        return 0;
    return 1;
}

static const OgProResStockRow *og_row(uint32_t file_type, uint32_t kind) {
    if (!og_kind_ok(kind)) return NULL;
    if (file_type == OG_FILE_PRORES_422) return &og_prores_rows[0][kind == OG_KIND_6K];
    if (file_type == OG_FILE_PRORES_RAW) return &og_prores_rows[1][kind == OG_KIND_6K];
    return NULL;
}

static uint32_t og_open_height(const OgProResStockRow *row, uint32_t width,
                               uint32_t height) {
    return row && row->open_height && width == row->width && height == row->height
               ? row->open_height
               : 0u;
}

int fx_z63_opengate_prores_row_open_height(uint32_t file_type, uint32_t kind,
                                           uint32_t width, uint32_t height,
                                           uint16_t *open_height) {
    if (!open_height) return 0;
    uint32_t open = og_open_height(og_row(file_type, kind), width, height);
    if (!open) return 0;
    *open_height = (uint16_t)open;
    return 1;
}

int fx_z63_opengate_prores_rate_scale(uint32_t file_type, uint32_t kind,
                                      uint32_t *num, uint32_t *den) {
    const OgProResStockRow *row = og_row(file_type, kind);
    if (!row || !num || !den) return 0;
    *num = row->open_height;
    *den = row->height;
    return 1;
}

uint64_t fx_z63_opengate_prores_bps_scale(uint64_t stock_bps, uint32_t num, uint32_t den) {
    if (!den || !num) return stock_bps;
    return stock_bps / den * num + stock_bps % den * num / den;
}

uint32_t fx_z63_opengate_prores_sample_height(uint32_t file_type, uint32_t kind,
                                              uint32_t width, uint32_t height) {
    return og_open_height(og_row(file_type, kind), width, height);
}
