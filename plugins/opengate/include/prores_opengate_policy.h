#ifndef M6GA_PRO_RES_OPEN_GATE_POLICY_H
#define M6GA_PRO_RES_OPEN_GATE_POLICY_H

#include <stdint.h>

/*
 * Pure Open Gate policy for ProRes 422 (HQ/422/LT/Proxy) and ProRes RAW.
 *
 * ProRes has no size/rate setting slots of its own: the stock type front end
 * admits a start request from two request words, and the remaining-time and
 * sample-description writers read a 24-byte rate row plus the record
 * object's width and height. Under a latched plan this policy decides
 * whether the stock words still name that plan, which open height each stock
 * row maps to, how the rate row's bit budget scales, and which frame rates
 * are offered at all. The Port owns the addresses, the latch atomics, the
 * temporary object-field exchange and the route assembly.
 */

/* Movie file types, same numbering as the stock current-file-type slot. */
enum {
    OG_FILE_NRAW = 6u,
    OG_FILE_PRORES_422 = 4u,
    OG_FILE_PRORES_RAW = 5u,
};

/* Rate slot codes, same numbering as the N-RAW rate slot. */
#define OG_PRORES_RATE_30 6u
#define OG_PRORES_RATE_25 7u
#define OG_PRORES_RATE_24 8u

/* One stock ProRes rate row as the remaining-time copy reads it: width and
 * height in the first word. open_height is the full-height frame the same
 * width encodes under the plan; 0 marks a row that is never rewritten. */
typedef struct {
    uint16_t width;
    uint16_t height;
    uint16_t open_height;
} OgProResStockRow;

/* Indexed by [file type is RAW][kind is 6K]. */
extern const OgProResStockRow og_prores_rows[2][2];

/* Stock rate rows the bit budget is compared against, in Mbit/s. */
typedef struct {
    uint16_t width;
    uint16_t height;
    uint32_t fps_milli;
    uint32_t mbps;
} OgProResRateRow;

extern const OgProResRateRow og_prores_rate_rows[];
extern const uint32_t og_prores_rate_row_count;

/* ---- admission ---- */

/* Every file type the Open Gate latch may be raised for. */
int fx_z63_opengate_file_supported(uint32_t file_type);

/* Stock type front end's own test on the two ProRes start-request words:
 * both in 1..3 for ProRes 422, both in 3..5 for ProRes RAW. */
int fx_z63_opengate_prores_request_admitted(uint32_t file_type, uint32_t size_word,
                                            uint32_t rate_word);

/* Full rate policy for one file type: every type shares the sensor row-rate
 * limit (30/25/24p only); ProRes RAW 6K additionally stays off at 30p
 * because the full-height frame needs more than the largest rate stock ever
 * allocates to this codec. */
int fx_z63_opengate_rate_policy(uint32_t file_type, uint32_t kind, uint32_t rate);

/* ---- rate row ---- */

/* Returns 1 and fills open_height when width/height is exactly the stock
 * 16:9 row of the plan's own width. A row of another size or a row already
 * rewritten returns 0. */
int fx_z63_opengate_prores_row_open_height(uint32_t file_type, uint32_t kind,
                                           uint32_t width, uint32_t height,
                                           uint16_t *open_height);

/* Height scale as a rational num/den for the row's bits per second. */
int fx_z63_opengate_prores_rate_scale(uint32_t file_type, uint32_t kind,
                                      uint32_t *num, uint32_t *den);

/* Stock bits per second scaled by num/den without overflowing 64 bits. */
uint64_t fx_z63_opengate_prores_bps_scale(uint64_t stock_bps, uint32_t num, uint32_t den);

/* ---- sample description ---- */

/* The height the ProRes sample-description writer must put in the file for
 * the latched plan, or 0 when width/height is not the plan's own stock
 * frame. The caller offers that height to stock for the duration of the
 * call and restores its own value afterwards. */
uint32_t fx_z63_opengate_prores_sample_height(uint32_t file_type, uint32_t kind,
                                              uint32_t width, uint32_t height);

#endif
