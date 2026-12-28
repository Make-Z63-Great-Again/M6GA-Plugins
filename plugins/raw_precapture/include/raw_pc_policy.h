#ifndef M6GA_RAW_PC_POLICY_H
#define M6GA_RAW_PC_POLICY_H

/*
 * Pure C15/C30/C60/C120 HE/HE* RAW pre-capture policy extracted from the
 * Fenestra Port implementation. No SDK headers, firmware addresses, memory
 * access or I/O live here: Port services read the stock objects/settings and
 * feed scalar fields into these decisions.
 */

#include <stdint.h>

#include "raw_pc_ring.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RAW_PC_FEATURE_ID             "raw_precapture"

/* Native setting keys (logical IDs, not firmware addresses). */
#define RAW_PC_KEY_RELEASE            UINT32_C(0x2026)
#define RAW_PC_KEY_HDR                UINT32_C(0x2100)
#define RAW_PC_KEY_RAW_LOSSLESS       UINT32_C(0x208c)
#define RAW_PC_KEY_QUALITY            UINT32_C(0x06000502)
#define RAW_PC_KEY_COMPRESSION        UINT32_C(0x06000507)
#define RAW_PC_KEY_JPEG_TIER          UINT32_C(0x06000503)
#define RAW_PC_KEY_STAR               UINT32_C(0x06000504)
#define RAW_PC_KEY_EFF_QUALITY        UINT32_C(0x2403)

/* Release modes sharing one stock HSFC/RAW path. */
enum {
    RAW_PC_C30 = 3u,
    RAW_PC_C120 = 4u,
    RAW_PC_C60 = 5u,
    RAW_PC_C15 = 6u,
};

/* Quality type, frame member mode and forced HSFC JPEG-only combination. */
enum {
    RAW_PC_TYPE_RAWJPEG = 0u,
    RAW_PC_TYPE_RAW = 1u,
    RAW_PC_TYPE_JPEG = 3u,
    RAW_PC_FRAME_MODE_RAWJPEG = 0u,
    RAW_PC_FRAME_MODE_RAW = 1u,
    RAW_PC_FRAME_MODE_JPEG = 3u,
    RAW_PC_COMBO_JPEG = 3u,
    RAW_PC_FRAME_KIND = 3u,
};

enum {
    RAW_PC_COMP_HE_STAR = 3u,
    RAW_PC_COMP_HE = 4u,
};

enum {
    RAW_PC_EFF_RAW = 3u,
    RAW_PC_EFF_JPEG_BASE = 5u,
};

#define RAW_PC_JPEG_TIER_MAX          2u
#define RAW_PC_STAR_MAX               1u
#define RAW_PC_BATCH_SCAN             8u
#define RAW_PC_DISPLAY_NONE           UINT32_MAX

/* Packed 3 bpp stream; 6064x4040 is the largest high-speed window. */
#define RAW_PC_MAX_WIDTH              6064u
#define RAW_PC_MAX_HEIGHT             4040u
#define RAW_PC_HE_MAX_BYTES \
    ((uint32_t)(((uint64_t)RAW_PC_MAX_WIDTH * RAW_PC_MAX_HEIGHT * 3u) / 8u))
#define RAW_PC_STRIP_FORMAT0          3u
#define RAW_PC_STRIP_FORMAT1          5u
#define RAW_PC_PAYLOAD_ALIGN          512u
#define RAW_PC_PREVIEW_TYPE           1u

/* Fail-closed refusal codes recorded in ring.last_refused / diagnostics. */
enum {
    RAW_PC_REFUSE_OK = 0u,
    RAW_PC_REFUSE_FRAME = 1u,
    RAW_PC_REFUSE_STRIP_ADDRESS = 2u,
    RAW_PC_REFUSE_STRIP_FORMAT = 3u,
    RAW_PC_REFUSE_STRIP_DIMS = 4u,
    RAW_PC_REFUSE_STRIP_LENGTH = 5u,
    RAW_PC_REFUSE_STRIP_PAYLOAD = 6u,
};

/* Frame id table: 1..4 groups of up to 2 ids each. */
#define RAW_PC_ID_GROUPS_MAX          4u
#define RAW_PC_IDS_PER_GROUP_MAX      2u
#define RAW_PC_RAW_ID_NIBBLE          2u

/* ---- HSFC predicate, quality combination and UI effective-quality ---- */

typedef struct {
    uint32_t type;        /* Shadow +0x0c: 0 RAW+JPEG, 1 RAW, 3 JPEG. */
    uint32_t compression; /* Shadow +0xdc: 3 HE*, 4 HE. */
    uint32_t jpeg_tier;   /* Shadow +0x37c: 0..2. */
    uint32_t star;        /* Shadow +0x3a8: 0..1. */
} raw_pc_quality_shadow_t;

int raw_pc_release_in_hsfc(uint32_t release);
int raw_pc_he_release(uint32_t release, uint32_t compression);

/* Nonzero and writes the frame mode when RAW/RAW+JPEG is selected. */
int raw_pc_selection(uint32_t release, uint32_t quality,
                     uint32_t compression, uint32_t *frame_mode);

/* RAW+JPEG tier/star callbacks keep the stock stack inputs. */
int raw_pc_combo_enabled(uint32_t release,
                         const raw_pc_quality_shadow_t *shadow,
                         int control_on);

/* Stock HSFC predicate: hdr==1 && raw_lossless==0 && release in 3..6. */
uint32_t raw_pc_stock_hsfc(uint32_t hdr_mode, uint32_t raw_lossless,
                           uint32_t release);

/* Stock HSFC predicate is left intact; Port temporarily switches marked frames. */
uint32_t raw_pc_hsfc(uint32_t stock_hsfc, int control_on,
                     uint32_t release, uint32_t compression);

/* Stock forced-combination gate: HSFC active forces JPEG-only (3). */
uint32_t raw_pc_combo(uint32_t hsfc, uint32_t candidate);

/* Leaving releases 3..6 with a non-JPEG combination needs restore. */
int raw_pc_exit_restore_needed(uint32_t release, uint32_t effective);

/*
 * Mirror of the stock non-HSFC effective-quality producer: RAW -> 3,
 * RAW+JPEG -> tier (0..2), JPEG -> tier+5. Returns RAW_PC_DISPLAY_NONE when
 * the Port is not holding the HSFC predicate open or an input is invalid.
 */
uint32_t raw_pc_display_quality(uint32_t release, uint32_t type,
                                uint32_t compression, uint32_t jpeg_tier,
                                int control_on);

uint32_t raw_pc_quality_read(uint32_t key, uint32_t stock_value,
                             uint32_t display);

/*
 * Apply the 0x2403 substitute to a stock batch snapshot (first 8 keys).
 * Returns stock_result unchanged and only patches when the stock call
 * succeeded and display is valid.
 */
int32_t raw_pc_quality_batch(int32_t stock_result, const uint32_t *keys,
                             int32_t *values, uint32_t count,
                             uint32_t display);

/* ---- Frame and HE strip validation ---- */

typedef struct {
    uint32_t groups;
    uint32_t counts[RAW_PC_ID_GROUPS_MAX];
    uint32_t ids[RAW_PC_ID_GROUPS_MAX][RAW_PC_IDS_PER_GROUP_MAX];
} raw_pc_id_list_t;

int raw_pc_has_raw(const raw_pc_id_list_t *ids);
int raw_pc_frame_meta_ok(uint32_t kind, uint32_t mode, uint32_t write);
int raw_pc_sequence_ok(uint32_t request_sequence, uint32_t meta_sequence);
int raw_pc_marked_ok(uint32_t kind, uint32_t mode, uint32_t write,
                     int has_raw);

typedef struct {
    uint32_t format0;
    uint32_t format1;
    uint32_t dims;
    uint32_t bytes;
    uint64_t payload;
    int payload_window_ok;
} raw_pc_strip_t;

/*
 * Validate the encoder-produced HE strip and return its real byte length,
 * or zero with a refusal code. Header reachability is checked by the Port
 * first and reported as RAW_PC_REFUSE_STRIP_ADDRESS.
 */
uint32_t raw_pc_strip_check(const raw_pc_strip_t *strip, uint32_t *reason);

/* ---- Admission, mark, keep, restore and fill decisions ---- */

typedef struct {
    int control_on;       /* Master switch && feature gate allowed. */
    uint32_t release;
    uint32_t quality;
    uint32_t compression;
} raw_pc_admit_input_t;

typedef struct {
    int links_ok;         /* Request/frame/metadata/Q links matched. */
    int strip_ok;         /* Strip header reachable and strip_reason == 0. */
    uint32_t strip_reason;
    uint32_t meta_kind;
    uint32_t meta_mode;
    uint32_t meta_write;
    uint32_t request_sequence;
    uint32_t meta_sequence;
} raw_pc_frame_view_t;

typedef struct {
    int admitted;
    uint32_t frame_mode;
    uint32_t refuse_reason;
} raw_pc_admit_decision_t;

/*
 * Decide one stock member-tables mark call. A frame selected for RAW but
 * rejected sets refuse_reason (to be recorded in the ring); a disabled or
 * unselected frame has refuse_reason == 0 and passes through untouched.
 */
void raw_pc_admit_plan(const raw_pc_admit_input_t *input,
                       const raw_pc_frame_view_t *view,
                       raw_pc_admit_decision_t *out);

typedef enum {
    RAW_PC_MODE_STOCK = 0,
    RAW_PC_MODE_TEMPORARY_OVERRIDE = 1,
} raw_pc_mode_action_t;

/* Temporarily rewrite M+mode from JPEG to 0/1 for the stock mark call. */
raw_pc_mode_action_t raw_pc_mark_mode_action(int admitted,
                                             uint32_t frame_mode,
                                             uint32_t observed_mode);

typedef enum {
    RAW_PC_KEEP_STOCK_FREE = 0,
    RAW_PC_KEEP_PINNED = 1,
} raw_pc_keep_action_t;

/*
 * Pin a marked frame's strip so the caller can skip the stock free. Falls
 * back to the stock free when ineligible, the ring is missing, or the
 * ledger is full. On RAW_PC_KEEP_PINNED, *slot_value receives the strip.
 */
raw_pc_keep_action_t raw_pc_keep_plan(raw_pc_ring_t *ring,
                                      int strip_nonzero, int slot_nonzero,
                                      int frame_marked, int strip_matches,
                                      uintptr_t strip, uint64_t tag,
                                      uintptr_t *slot_value);

/* Put the pinned strip back into R+strip only when that field is empty. */
int raw_pc_restore_needed(uintptr_t slot_value, int frame_marked,
                          uintptr_t frame_strip);

typedef struct {
    uint64_t format;    /* Strip +0x30 qword: format0 | format1 << 32. */
    uint64_t dims;      /* Strip +0x38 qword: width | height << 16. */
    uint64_t payload;   /* Strip +0x40 qword. */
    uint32_t bytes;     /* Strip +0x48: encoded length. */
} raw_pc_raw_desc_t;

/*
 * Fill gate: only a marked frame whose valid strip is still held by the ring
 * may publish the RAW descriptor.
 */
int raw_pc_fill_ready(int entry_wmode_ok, int entry_desc_ok, int y_ok,
                      int frame_y_ok, int frame_marked, int desc_empty,
                      const raw_pc_strip_t *strip,
                      const raw_pc_ring_t *ring, uintptr_t strip_id);

int raw_pc_fill_descriptor(const raw_pc_strip_t *strip,
                           raw_pc_raw_desc_t *out);

/* Entry preview pointers must name Y+PFULL / Y+PFHD / Y+PVGA. */
int raw_pc_previews_enabled(int full_ok, int fhd_ok, int vga_ok);

/* Validate one JPEG preview descriptor copy from source to destination. */
int raw_pc_preview_ready(int dest_empty, uint32_t source_type, uint32_t dims,
                         uint32_t length, uint32_t capacity, uint64_t address,
                         int source_window_ok);

/*
 * Complete a published RAW descriptor: bump the published counter and drop
 * the pin so stock job teardown owns the strip exactly once. Returns zero
 * when the ring does not hold the strip.
 */
int raw_pc_fill_complete(raw_pc_ring_t *ring, uintptr_t strip_id);

#ifdef __cplusplus
}
#endif

#endif
