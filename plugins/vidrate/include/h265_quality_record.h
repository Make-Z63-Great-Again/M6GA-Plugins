/* camera.video.quality, version 2: the messages between the plugin and the Port.
 * Both sides include this file. No address or pointer crosses it.
 *
 * The plugin sends the percentage itself, not a tier number, so the list of
 * tiers lives in the plugin alone. */
#ifndef H265_QUALITY_RECORD_H
#define H265_QUALITY_RECORD_H
#include <stdint.h>

#define RWHQ_BINDING "camera.video.quality"
#define RWHQ_VERSION 2u              /* must be higher than the version it replaces */
#define RWHQ_PERCENT_STOCK 100u
#define RWHQ_PERCENT_MIN 10u         /* anything lower is taken for a broken request */

enum { RWHQ_OP_STATUS = 0u, RWHQ_OP_SET = 1u, RWHQ_OP_CLEAR = 2u, RWHQ_OP_COPIES = 3u };

/* One bit per picture size and bit depth; all frame rates of that size are meant. */
#define RWHQ_FORMAT_BIT(size, ten_bit) (1u << ((size) * 2u + (ten_bit)))
enum { RWHQ_SIZE_5376 = 0u, RWHQ_SIZE_3840 = 1u, RWHQ_SIZE_1920 = 2u, RWHQ_SIZES = 3u };
#define RWHQ_FORMATS_ALL 0x3Fu

/* Why the service cannot be used now, or why the last request was refused. */
enum {
    RWHQ_REASON_NONE = 0u,
    RWHQ_REASON_UNVERIFIED,      /* this build still has unchecked firmware facts */
    RWHQ_REASON_NO_HOOK,         /* the route is not installed */
    RWHQ_REASON_SHUTDOWN,
    RWHQ_REASON_RECORDING,       /* preparing, recording or finishing */
    RWHQ_REASON_NO_LEASE,
    RWHQ_REASON_OLD_REVISION,
    RWHQ_REASON_BAD_RECORD,
    RWHQ_REASON_BAD_PERCENT,
    RWHQ_REASON_BAD_FORMATS,
    RWHQ_REASON_CONTENT          /* stock code is not what this build expects */
};

/* What happened to the last format row the camera asked for. */
enum {
    RWHQ_ROW_NONE = 0u,          /* none seen since something was set */
    RWHQ_ROW_SCALED,
    RWHQ_ROW_FULL_RATE,          /* 100%: left as it is */
    RWHQ_ROW_NOT_FROM_TABLE,     /* not 36 bytes out of the stock table */
    RWHQ_ROW_UNKNOWN_FORMAT,     /* 8K, unused or unexpected row */
    RWHQ_ROW_NOT_SELECTED,       /* known, but not in `formats` */
    RWHQ_ROW_TOO_LOW,            /* the result would be 0 */
    RWHQ_ROW_KEEPS_CLASS         /* left at the stock rate: the lower one would change how stock code treats
                                    the recording, and that has not been cleared (RWHQ_UNVERIFIED_RATE_CLASS) */
};

/* SET. STATUS and CLEAR carry no data. */
typedef struct {
    uint32_t size, version;
    uint32_t expected_revision;  /* RwhqStatus.revision the caller has seen */
    uint32_t percent;            /* RWHQ_PERCENT_MIN..100 */
    uint32_t formats;            /* RWHQ_FORMAT_BIT, at least one */
    uint32_t reserved;
} RwhqRequest;
_Static_assert(sizeof(RwhqRequest) == 24u, "h265 quality request v2");

/* Optional on v2. A successful STATUS advertises the history version and
 * newest ordinal in reply.value[0:2]. COPIES takes the last consumed ordinal
 * (one uint32_t, initially zero) and returns oldest first. COPIES value[2]
 * counts busy publishers since attach, separate from ring overflow.
 * A row is an encoder
 * copy, not evidence of a successful recording, file bitrate or playback. */
#define RWHQ_COPIES_VERSION 1u
#define RWHQ_COPIES_MAX 8u
typedef struct {
    uint32_t session, phase, percent, row, result, width, height, bits;
    uint32_t fps_num, fps_den, stock_bps, target_bps;
} RwhqCopy;
typedef struct {
    uint32_t version, next, count, skipped;
    RwhqCopy rows[RWHQ_COPIES_MAX];
} RwhqCopies;
_Static_assert(sizeof(RwhqCopy) == 48u && sizeof(RwhqCopies) == 400u, "H.265 copy history v1");

/* Reply to STATUS, SET and CLEAR. */
typedef struct {
    uint32_t size, version;
    uint32_t revision;
    uint32_t available;          /* 0: the camera records as stock, see blocked_by */
    uint32_t writable;           /* a SET would be accepted now */
    uint32_t percent;            /* requested percentage, 100 = stock */
    uint32_t formats;            /* 0 when nothing is set */
    uint32_t applied;            /* the encoder copy was lowered to target_bps */
    uint32_t restoring;          /* going back to stock once this recording ends */
    uint32_t blocked_by;         /* RWHQ_REASON_* that holds now */
    uint32_t last_failure;       /* RWHQ_REASON_* of the last refused request */
    uint32_t unverified;         /* RWHQ_UNVERIFIED_* */
    uint32_t row_result;         /* RWHQ_ROW_*, and the row it is about: */
    uint32_t row, width, height, bits, fps_num, fps_den;
    uint32_t stock_bps, target_bps;
} RwhqStatus;
_Static_assert(sizeof(RwhqStatus) == 84u, "h265 quality status v2");

/* RATE_CLASS and IDLE_ROWS alone do not make the feature unavailable. RATE_CLASS: see RWHQ_ROW_KEEPS_CLASS.
 * IDLE_ROWS: rows read outside a recording stay stock, so the remaining time is the stock one until a recording runs. */
enum { RWHQ_UNVERIFIED_ROW_COPY = 1u, RWHQ_UNVERIFIED_SESSION = 2u, RWHQ_UNVERIFIED_RATE_CLASS = 4u,
       RWHQ_UNVERIFIED_RATE_USERS = 8u, RWHQ_UNVERIFIED_IDLE_ROWS = 16u };

/* RWHQ_REASON_NONE, or what is wrong with a SET record. Revision and lease are not looked at. */
static inline uint32_t rwhq_request_validate(const RwhqRequest *q, uint32_t bytes) {
    if (!q || bytes != sizeof(*q) || q->size != sizeof(*q) || q->version != RWHQ_VERSION || q->reserved)
        return RWHQ_REASON_BAD_RECORD;
    if (q->percent < RWHQ_PERCENT_MIN || q->percent > RWHQ_PERCENT_STOCK) return RWHQ_REASON_BAD_PERCENT;
    if (!q->formats || (q->formats & ~RWHQ_FORMATS_ALL)) return RWHQ_REASON_BAD_FORMATS;
    return RWHQ_REASON_NONE;
}
#endif
