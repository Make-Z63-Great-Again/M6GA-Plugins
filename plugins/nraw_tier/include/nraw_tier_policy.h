#ifndef M6GA_NRAW_TIER_POLICY_H
#define M6GA_NRAW_TIER_POLICY_H

/*
 * Pure N-RAW tier, bitrate budget and remaining-time row policy extracted
 * from the Fenestra nraw / nraw_tier business logic. No SDK headers, firmware
 * addresses or I/O live here: callers read the stock request and tables
 * through Port services and feed scalar fields into these decisions.
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NRAW_TIER_BINDING              "camera.video.codec_nraw"
#define NRAW_TIER_BINDING_VERSION      2u
#define NRAW_TIER_MENU_TITLE           "N-RAW"
#define NRAW_TIER_CONFIG_PATH          "A:/DCIM/100NCZ63/b_nraw.cfg"
#define NRAW_TIER_CONFIG_MAGIC         UINT32_C(0x4e523236)
#define NRAW_TIER_CONFIG_BYTES         20u
#define NRAW_TIER_BUSY_RETRY_LIMIT     16u

/* The lease sentinel and the menu-plan pass-through result share this value. */
#define NRAW_TIER_NONE                 UINT32_MAX

#define NRAW_TIER_TIER_COUNT           4u
#define NRAW_TIER_TYPE_NRAW            10u
#define NRAW_TIER_INDEX_MAX            8u
#define NRAW_TIER_OPEN_USABLE          UINT32_C(0x670E00)
#define NRAW_TIER_6K_WIDTH             6060u
#define NRAW_TIER_6K_ROWS              4040u
#define NRAW_TIER_6K_WIDTH_MIN         4000u
#define NRAW_TIER_6K_WIDTH_MAX         6064u
#define NRAW_TIER_FACTOR_DEN           80u
#define NRAW_TIER_BYTES_ALIGN          512u
#define NRAW_TIER_ROW_COUNT            46u
#define NRAW_TIER_ROW_PAIR             23u
#define NRAW_TIER_MOVIE_FILE_TYPE      6u
#define NRAW_TIER_CODEC_STATUS_BYTES   72u
#define NRAW_TIER_WINDOW_STATUS_BYTES  28u
#define NRAW_TIER_MAP_INDICES          9u

enum {
    NRAW_TIER_BASIC = 0u,
    NRAW_TIER_FINE = 1u,
    NRAW_TIER_NORMAL = 2u,
    NRAW_TIER_HIGH = 3u,
};

enum {
    NRAW_TIER_OP_STATUS = 0u,
    NRAW_TIER_OP_SET = 1u,
    NRAW_TIER_OP_CLEAR = 2u,
};

enum {
    NRAW_TIER_PHASE_IDLE = 0u,
    NRAW_TIER_PHASE_ACTIVE = 1u,
};

/* UI ids from b_interactive.h and FX_INPUT_* from fenestra_platform.h. */
enum {
    NRAW_TIER_UI_OPTION_ID = 2u,
    NRAW_TIER_UI_ACTION_ID = 3u,
    NRAW_TIER_UI_INPUT_ACTIVATE = 1u,
    NRAW_TIER_UI_INPUT_CHANGE = 2u,
    NRAW_TIER_UI_INPUT_ACCEPT = 3u,
};

/* Stock factors in tenths of a bit per pixel, indices 0..8. */
uint32_t nraw_tier_factor10(uint32_t index);

/* Stock budget: factor * width * height / 80, rounded up to 512 bytes. */
uint32_t nraw_tier_bytes(uint32_t index, uint32_t dims);

/* Open-gate geometry: 4040 rows with width in 4000..6064. */
int nraw_tier_is_open_6k(uint32_t dims);

/*
 * Cap an index whose computed budget exceeds the 6,753,792-byte usable region
 * of a 6K open-gate slot. Returns NRAW_TIER_FINE (index 1) when capped,
 * otherwise the input index. The caller sets its own capped flag by comparing.
 */
uint32_t nraw_tier_cap_open_6k(uint32_t index, uint32_t dims);

/*
 * Lease-owned mapping: Fine lowers stock High (2) to 1, Basic lowers stock
 * Normal (7) to 0, High upgrades stock High (2) to 8 on 6K open gate; any
 * planned index over the 6K usable region is capped to 1. Non-NRAW types and
 * out-of-range tiers pass the index through unchanged.
 */
uint32_t nraw_tier_plan(uint32_t type, uint32_t dims, uint32_t index,
                        uint32_t tier, int *capped);

/*
 * Native-menu absolute mapping: Basic 0, Fine 1, Normal 7, High 2 (High on
 * 6K open gate 8), then the 6K usable-region cap. Returns NRAW_TIER_NONE for
 * non-NRAW types, zero dims or out-of-range tiers.
 */
uint32_t nraw_tier_menu_plan(uint32_t type, uint32_t dims, uint32_t tier,
                             int *capped);

typedef struct {
    uint32_t type;
    uint32_t index;
    uint32_t primary_dims;
    uint32_t secondary_dims;
    int has_primary;
    int has_secondary;
} nraw_tier_request_t;

typedef struct {
    int master_on;
    int feature_allowed;
    int menu_active;
    uint32_t menu_tier;
    int lease_bound;
    uint32_t lease_tier;
    int open_gate;
} nraw_tier_budget_input_t;

typedef struct {
    uint32_t index;
    uint32_t bytes;
    int pass_through;
    int copy_request;
    int update_status;
    int capped;
} nraw_tier_budget_decision_t;

/*
 * Decide one stock budget call. The Port keeps all pointer copies and writes;
 * the decision says whether the caller's request passes through unchanged,
 * whether stock must receive a per-call copy carrying a lowered index, and
 * whether the last-request status fields should be updated after the call.
 */
void nraw_tier_budget_plan(const nraw_tier_budget_input_t *input,
                           const nraw_tier_request_t *request,
                           nraw_tier_budget_decision_t *out);

/* Row pairing: rows 0..22 pair with 23..45 as the stock High/Normal pair. */
int nraw_tier_row_pair_rows(uint32_t row_index, uint32_t *high_row,
                            uint32_t *norm_row);

/* Linear interpolation between the stock Normal and High row bitrates. */
uint64_t nraw_tier_scale_row_bps(uint64_t stock_bps, uint64_t high_bps,
                                 uint64_t norm_bps, uint32_t factor);

typedef struct {
    uint32_t row_index;
    uint64_t stock_bps;
    uint32_t row_dims;
    uint64_t high_bps;
    uint64_t norm_bps;
    uint32_t file_type;
    int file_type_ok;
    int master_on;
    int feature_allowed;
    int menu_active;
    uint32_t menu_tier;
    int lease_bound;
    uint32_t lease_tier;
} nraw_tier_row_input_t;

/*
 * MovieFileType 6 remaining-time row bitrate. Port supplies the row geometry
 * and the stock High/Normal pair values; every other codec, invalid row,
 * master off or disabled feature passes stock_bps through unchanged.
 */
uint64_t nraw_tier_row_bps(const nraw_tier_row_input_t *input);

/* Complete pointer-free policy for camera.video.codec_nraw/v2. The module
 * maps this pure C layout into the SDK wire struct; no policy number needs
 * to be duplicated in Port. */
typedef struct {
    uint32_t type, index_count, factor_den, bytes_align;
    uint32_t open_rows, open_width_min, open_width_max;
    uint32_t open_usable_bytes, cap_index;
    uint32_t row_count, row_pair, row_high_index, row_norm_index;
    uint32_t row_bias, row_den;
    uint32_t factor10[NRAW_TIER_MAP_INDICES];
    uint32_t lease_map[NRAW_TIER_TIER_COUNT][NRAW_TIER_MAP_INDICES];
    uint32_t open_lease_map[NRAW_TIER_TIER_COUNT][NRAW_TIER_MAP_INDICES];
} nraw_tier_policy_config_t;

int nraw_tier_policy_config(nraw_tier_policy_config_t *out);

/* WLM menu and card-config rules. */
uint32_t nraw_tier_ui_option(uint32_t observed_tier);
int nraw_tier_set_tier_valid(uint32_t tier);
int nraw_tier_config_restore(int loaded, uint32_t saved_tier,
                             uint32_t observed_tier, int writable);
int nraw_tier_retry_busy(uint32_t *attempts);
const char *nraw_tier_label(uint32_t tier);

typedef enum {
    NRAW_TIER_UI_REDRAW = 0,
    NRAW_TIER_UI_REFRESH,
    NRAW_TIER_UI_READONLY,
    NRAW_TIER_UI_SELECT,
} nraw_tier_ui_action_t;

nraw_tier_ui_action_t nraw_tier_ui_event(uint32_t control, uint32_t event,
                                         uint32_t value,
                                         uint32_t observed_tier, int writable,
                                         uint32_t *selected_tier);

typedef struct {
    uint32_t revision;
    uint32_t readable;
    uint32_t writable;
    uint32_t observed_tier;
    uint32_t bound;
    uint32_t owner, generation;
} nraw_tier_codec_status_t;

typedef struct {
    uint32_t revision;
    uint32_t writable;
    uint32_t x;
    uint32_t y;
    uint32_t w;
    uint32_t h;
    uint32_t applied;
} nraw_tier_window_status_t;

int nraw_tier_parse_codec_status(const uint8_t *data, uint32_t bytes,
                                 nraw_tier_codec_status_t *out);
int nraw_tier_parse_window_status(const uint8_t *data, uint32_t bytes,
                                  nraw_tier_window_status_t *out);

#ifdef __cplusplus
}
#endif

#endif
