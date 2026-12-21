#ifndef M6GA_OPEN_GATE_POLICY_H
#define M6GA_OPEN_GATE_POLICY_H

#include <stdint.h>

/*
 * Pure Open Gate policy: plan selection, geometry table sync, plan-record /
 * N-RAW header / leaf / dims / sensor-copy rewrites, and the AF map rules for
 * latched N-RAW 4K/6K and the H.265 3:2 session.
 *
 * Extracted from M6GA-Fenestra PR #31 (opengate.c, opengate.h, opengate_af.c).
 * Every input and output here is a plain value or caller-owned buffer: the
 * Port owns fixed addresses, locks, atomics, snapshot/rollback and the
 * z63.opengate write primitives.
 */

enum {
    OG_KIND_OFF = 0u,
    OG_KIND_4K = 4u,
    OG_KIND_6K = 6u,
};

/* Which stock record a sensor-copy source pointer names. */
enum {
    OG_SOURCE_NONE = 0u,
    OG_SOURCE_4K = 4u,
    OG_SOURCE_6K = 6u,
};

#define OG_NRAW_BUFFER_SIZE 0x400u

/* N-RAW rate slot codes accepted by the open-gate latch (30/25/24p). */
#define OG_NRAW_RATE_30 6u
#define OG_NRAW_RATE_25 7u
#define OG_NRAW_RATE_24 8u

#define OG_SYNC_WORD_COUNT 10u
#define OG_BLOCK_WORD_COUNT 8u
#define OG_AF_GRID_KIND_COUNT 76u

/* One geometry table word: it only moves between stock and open. kind is
 * 0 (either plan), 4 (4K only) or 6 (6K only). */
typedef struct {
    uint16_t stock;
    uint16_t open;
    uint8_t kind;
} OgSyncWord;

extern const OgSyncWord og_sync_words[OG_SYNC_WORD_COUNT];

/* 6K plan record fields the post-fix owns, lifted out of the fixed record. */
typedef struct {
    uint16_t width;   /* record + 6: 6064 for the 6K record */
    uint16_t row_lo;  /* record + 2 */
    uint16_t row_mid; /* record + 0x19E */
    uint16_t row_hi;  /* record + 0x1F4 */
    uint16_t block[OG_BLOCK_WORD_COUNT]; /* record + 0x202 */
} OgPlanRecord;

typedef struct {
    uint32_t type;
    uint32_t area;
    uint32_t ext;   /* spec + 8 */
    uint32_t flags; /* caller's a1 */
} OgPlanSpec;

typedef struct {
    uint32_t latch;
    uint32_t plan_mode;
    int state_present;
    OgPlanSpec spec;
    int spec_present;
    int h265_active;
    int result_is_6k_record;
    int result_is_4k_record;
    uint32_t movie_word;
    uint32_t pipe_state;
    uint32_t pipe_class;
    uint32_t file_type;
    uint32_t size_key;
    uint32_t rate_key;
    uint16_t geometry[OG_SYNC_WORD_COUNT];
    OgPlanRecord record6;
    OgPlanRecord record4;
    uint16_t stock_block[OG_BLOCK_WORD_COUNT];
    uint16_t open_block[OG_BLOCK_WORD_COUNT];
} OgPlanState;

typedef struct {
    int ran;
    int latch_stored;
    uint32_t latch;
    int mode_stored;
    uint32_t plan_mode;
    int sync_ran;
    uint32_t sync_kind;
    int clean;
    uint32_t patch_kind; /* 0: none, 4 or 6 */
    int patch_ok;
} OgPlanResult;

typedef struct {
    int h265_active;
    uint32_t latch;
    uint32_t plan_mode;
    uint32_t movie_word;
    uint32_t pipe_state;
    uint32_t pipe_class;
    uint32_t movie_work;
    uint32_t movie_out;
    uint32_t file_type;
    uint32_t size_key;
    uint32_t rate_key;
    uint32_t want; /* item51's candidate N-RAW kind, already feature-gated */
    uint16_t geometry[OG_SYNC_WORD_COUNT];
} OgReplanState;

typedef struct {
    int ran;
    int latch_stored;
    uint32_t latch;
    int mode_stored;
    uint32_t plan_mode;
    int sync_ran;
    uint32_t sync_kind;
    int clean;
} OgReplanResult;

typedef struct {
    uint16_t width;
    uint16_t rows;
} OgDims;

typedef struct {
    uint16_t copy1_width;    /* sensor copy 1 + 6 */
    uint16_t copy1_rows;     /* sensor copy 1 + 2 */
    uint16_t copy2_rows;     /* sensor copy 2 + 2 */
    uint16_t copy2_rows_hi;  /* sensor copy 2 + 0x58 */
    uint16_t copy2_block[OG_BLOCK_WORD_COUNT]; /* sensor copy 2 + 0x66 */
} OgSensState;

typedef struct {
    uint8_t flag0;    /* in[0] */
    uint8_t flag28;   /* in[0x28] */
    uint32_t field4;  /* in + 4 */
    uint32_t field0c; /* in + 0x0C */
    uint32_t field14; /* in + 0x14 */
    uint32_t field1c; /* in + 0x1C */
    uint32_t field20; /* in + 0x20 */
    uint32_t field24; /* in + 0x24 */
    uint32_t field2c; /* in + 0x2C */
} OgLeafInput;

typedef struct {
    uint16_t width;
    uint16_t rows;
} OgPair;

typedef struct {
    uint16_t width;
    uint16_t height;
    uint16_t x0;
    uint16_t y0;
    uint16_t x1;
    uint16_t y1;
} OgAfBounds;

/* ---- plan kind, slots, path and menu-plan selection ---- */

int fx_z63_opengate_running_movie(uint32_t pipe_state, uint32_t pipe_class);
uint32_t fx_z63_opengate_kind_rule(uint32_t latch, uint32_t plan_mode,
                                   uint32_t movie_word, uint32_t pipe_state,
                                   uint32_t pipe_class);
int fx_z63_opengate_slots_allow(uint32_t kind, uint32_t file_type,
                                uint32_t size_key, uint32_t rate_key);
uint32_t fx_z63_opengate_plan_path(uint32_t type, uint32_t area);
int fx_z63_opengate_plan_selects(uint32_t type, uint32_t area, uint32_t ext,
                                 uint32_t flags);
uint32_t fx_z63_opengate_value_rule(uint32_t stock, uint32_t open, uint32_t size,
                                    uint32_t kind);

/* ---- geometry table sync ---- */

uint16_t fx_z63_opengate_sync_want(const OgSyncWord *word, uint32_t kind);

/* Applies the stock/open exchange and rollback rule in place. Returns 1 when
 * the set is clean; 0 when a foreign word forced every open word back to
 * stock (the foreign word itself is left untouched). */
int fx_z63_opengate_sync(uint32_t kind, uint16_t *values, uint32_t count);

/* ---- record / header / consumer rewrites ---- */

int fx_z63_opengate_patch_plan_record(OgPlanRecord *record, uint32_t kind,
                                      const uint16_t *stock_block,
                                      const uint16_t *open_block);
int fx_z63_opengate_fix_nraw_header(uint8_t *buffer, uint32_t bytes, uint32_t kind);
int fx_z63_opengate_fix_dims(OgDims *dims, uint32_t path, int h265_active,
                             uint32_t plan_kind, int slots_allow_6k);
int fx_z63_opengate_fix_sens(OgSensState *state, int h265_active,
                             uint32_t plan_kind, int slots_allow_kind,
                             uint32_t source_kind, const uint16_t *stock_block,
                             const uint16_t *open_block);

/* Leaf adapters: return 1 when out's rows were rewritten, 0 when untouched. */
int fx_z63_opengate_leaf_eb40(const OgLeafInput *in, OgPair *out, int h265_active,
                              uint32_t plan_kind);
int fx_z63_opengate_leaf_ebc0(const OgLeafInput *in, OgPair *out, int h265_active,
                              uint32_t plan_kind);
int fx_z63_opengate_leaf_ec38(const OgLeafInput *in, OgPair *out, uint32_t plan_kind);
int fx_z63_opengate_leaf_ee00(const OgLeafInput *in, OgPair *out, int h265_active,
                              uint32_t plan_kind);
uint32_t fx_z63_opengate_classify(uint32_t plan_kind, int h265_active,
                                  uint32_t stock_result, uint32_t in0, uint32_t in1);

/* ---- frame adapter transforms ---- */

uint32_t fx_z63_opengate_frame_row_state(uint32_t state, int row_allowed);
uint32_t fx_z63_opengate_frame_select_row(uint32_t file_type, uint32_t row);

/* ---- replan and per-frame plan post-fix policies ---- */

/* Runs the live-view applier decision. Mutates state->latch/plan_mode and
 * state->geometry when result flags say so. When both latch_stored and
 * mode_stored are set, the Port stores plan_mode first when lowering and
 * latch first when raising (the atomics stay in the Port). */
void fx_z63_opengate_replan_policy(OgReplanState *state, OgReplanResult *result);

/* Runs the per-frame plan post-fix decision. Mutates latch/mode, geometry
 * and the named abstract record the same way the Port will persist them. */
void fx_z63_opengate_plan_policy(OgPlanState *state, OgPlanResult *result);

/* ---- AF map policy (opens only under a latched N-RAW plan) ---- */

int fx_z63_opengate_af_family_override(uint32_t plan_kind, uint32_t type,
                                       uint32_t area);
int fx_z63_opengate_af_area_override(uint32_t plan_kind, int stock_ok,
                                     uint32_t key, uint32_t *area);
int fx_z63_opengate_af_grid_lookup_kind(uint32_t type, uint32_t selector,
                                        uint32_t *index);
int fx_z63_opengate_af_grid_use_zero_area(uint32_t plan_kind, uint32_t type,
                                          uint32_t area, uint32_t selector,
                                          const uint64_t *kind_table,
                                          uint32_t kind_count,
                                          const uint32_t area0_record[7]);
uint32_t fx_z63_opengate_af_zoom_value(uint32_t plan_kind, uint32_t key,
                                       uint32_t stock_value);
int fx_z63_opengate_af_bounds_policy(uint32_t plan_kind, OgAfBounds *bounds);
int fx_z63_opengate_af_disp_redirect(uint32_t plan_kind, uint32_t area, uint32_t row);
uint32_t fx_z63_opengate_af_lit_value(uint32_t plan_kind, uint32_t area, uint32_t w1,
                                      uint32_t stock_result);

#endif
