/* z63.prores policy record, version 3. Shared by the plugin (which builds it)
 * and the Port (which validates it). Plain little endian data, no pointers.
 * A row is addressed by the public grade number; `grades` says which rows are
 * filled, so a grade can be withheld without renumbering the others. */
#ifndef RWPR_RECORD_H
#define RWPR_RECORD_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define RWPR_POLICY_MAGIC   0x33505250u   /* "PRP3" */
#define RWPR_POLICY_VERSION 3u
#define RWPR_NAME_FIELD     32u           /* QuickTime compressor name: Pascal string */

/* Same numbers as FX_Z63_PRO_RES_GRADE_*. */
enum { RWPR_HQ, RWPR_422, RWPR_LT, RWPR_PROXY, RWPR_GRADES };
#define RWPR_ENCODER_422_MAX 3u           /* spec 5 #3 (unchecked): 4 and up selects ProRes RAW */

typedef struct {
    uint32_t encoder_value;               /* what the encoder start parameter gets */
    uint8_t  format[4];                   /* MOV data format, in file order */
    uint32_t rate_weight;                 /* bit rate relative to row RWPR_HQ */
    uint8_t  compressor[RWPR_NAME_FIELD]; /* length byte, text, zeros: as in the file */
} RwprPolicyRow;

typedef struct {
    uint32_t magic;
    uint16_t version, bytes;
    uint32_t grades;                      /* bit n = grade n is offered; HQ always is */
    RwprPolicyRow row[RWPR_GRADES];       /* rows that are not offered are all zero */
    uint32_t check;                       /* CRC-32 of everything before it */
} RwprPolicyRecord;

_Static_assert(sizeof(RwprPolicyRow) == 44u, "policy row ABI");
_Static_assert(sizeof(RwprPolicyRecord) == 192u, "policy record ABI");
_Static_assert(offsetof(RwprPolicyRecord, check) == 188u, "the check covers the whole record");
_Static_assert(sizeof(RwprPolicyRecord) <= 768u, "fits one service exchange (FX_SERVICE_BYTES)");

/* CRC-32 (IEEE 802.3, reflected). Bitwise: at most 188 bytes, never on a recording path. */
static inline uint32_t rwpr_crc32(const void *data, uint32_t bytes) {
    const uint8_t *p = data;
    uint32_t crc = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < bytes; ++i) {
        crc ^= p[i];
        for (uint32_t b = 0; b < 8u; ++b) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

/* The one place that ties a grade number to its public MOV identifier. The Port
 * checks records against it: a swapped identifier would mislabel files. */
static inline bool rwpr_format_is(const uint8_t format[4], uint32_t grade) {
    static const char last[RWPR_GRADES] = {'h', 'n', 's', 'o'};
    return grade < RWPR_GRADES && format[0] == 'a' && format[1] == 'p' && format[2] == 'c' &&
           format[3] == (uint8_t)last[grade];
}

static inline bool rwpr_name_valid(const uint8_t field[RWPR_NAME_FIELD]) {
    uint32_t length = field[0];
    if (!length || length >= RWPR_NAME_FIELD) return false;
    for (uint32_t i = 1; i < RWPR_NAME_FIELD; ++i) {
        bool text = field[i] >= 0x20u && field[i] < 0x7Fu;
        if (i <= length ? !text : field[i] != 0u) return false;
    }
    return true;
}

static inline bool rwpr_row_empty(const RwprPolicyRow *row) {
    const uint8_t *p = (const uint8_t *)row;
    uint8_t any = 0;
    for (uint32_t i = 0; i < sizeof(*row); ++i) any |= p[i];
    return !any;
}

/* Complete, version 3, and safe to act on. The caller passes a private copy. */
static inline bool rwpr_policy_valid(const RwprPolicyRecord *p) {
    if (!p || p->magic != RWPR_POLICY_MAGIC || p->version != RWPR_POLICY_VERSION || p->bytes != sizeof(*p))
        return false;
    if (p->check != rwpr_crc32(p, offsetof(RwprPolicyRecord, check))) return false;
    if (!(p->grades & 1u) || p->grades >> RWPR_GRADES) return false;
    if (p->row[RWPR_HQ].encoder_value != 0u) return false;
    uint32_t heavier = UINT32_MAX, encoders = 0u;
    for (uint32_t g = 0; g < RWPR_GRADES; ++g) {
        const RwprPolicyRow *row = &p->row[g];
        if (!(p->grades >> g & 1u)) {
            if (!rwpr_row_empty(row)) return false;
            continue;
        }
        if (row->encoder_value > RWPR_ENCODER_422_MAX || (encoders >> row->encoder_value & 1u)) return false;
        encoders |= 1u << row->encoder_value;
        if (!rwpr_format_is(row->format, g) || !rwpr_name_valid(row->compressor)) return false;
        if (!row->rate_weight || row->rate_weight >= heavier) return false;
        heavier = row->rate_weight;
    }
    return true;
}
static inline bool rwpr_policy_offers(const RwprPolicyRecord *p, uint32_t grade) {
    return grade < RWPR_GRADES && (p->grades >> grade & 1u);
}
#endif
