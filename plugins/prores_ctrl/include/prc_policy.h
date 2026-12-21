#ifndef M6GA_PRO_RES_CTRL_POLICY_H
#define M6GA_PRO_RES_CTRL_POLICY_H

/*
 * Pure ProRes grade / writer / restore policy extracted from the Fenestra
 * port. No SDK headers, firmware addresses, or I/O live here: callers feed
 * state in and execute the returned decisions through z63.prores / z63.menu /
 * z63.gate services.
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PRC_GRADE_COUNT 4u
#define PRC_FILE_TYPE_PRO_RES 4u
#define PRC_FILE_TYPE_MAX 15u
#define PRC_TONE_SDR 0u
#define PRC_TONE_NLOG 2u
#define PRC_TONE_MAX 2u

#define PRC_TEMPLATE_LEN 86u
#define PRC_TEMPLATE_NAME_LEN_OFF 50u
#define PRC_TEMPLATE_NAME_OFF 51u
#define PRC_TEMPLATE_NAME_BYTES 31u

#define PRC_RATE_DEN 220u
#define PRC_RATE_ROWS 12u
#define PRC_RETIRE_SLOTS 4u

enum {
    PRC_GRADE_HQ = 0,
    PRC_GRADE_422 = 1,
    PRC_GRADE_LT = 2,
    PRC_GRADE_PROXY = 3
};

typedef enum {
    PRC_OK = 0,
    PRC_ERR_ARGUMENT,
    PRC_ERR_CAPABILITY,
    PRC_ERR_STATE,
    PRC_ERR_BUSY,
    PRC_ERR_INTERRUPTED,
    PRC_ERR_INTEGRITY,
    PRC_ERR_IO
} prc_result;

typedef enum {
    PRC_SLOT_STOCK = 0,
    PRC_SLOT_OWN,
    PRC_SLOT_FOREIGN
} prc_slot;

typedef struct {
    uint32_t file_type;
    uint32_t tone;
    uint32_t saved_type;
    uint32_t saved_tone;
    uint32_t grade;
    uint32_t movie;
    uint32_t owner;
    uint64_t token;
    prc_slot writer_slot;
    int master;
    int admitted;
    int writer_ready;
    int writer_active;
    int captured;
    int pending;
} prc_state;

typedef struct {
    uint32_t value;
    int readable;
    int writable;
} prc_row_status;

typedef struct {
    prc_result result;
    int capture;
    int set_type;
    int reset_tone;
    int writer_install;
    int writer_restore;
} prc_apply_plan;

typedef struct {
    prc_result result;
    int restore_type;
    int restore_tone;
    int clear_capture;
    int reset_grade;
    int writer_restore;
} prc_restore_plan;

typedef struct {
    int settings_restore;
    int defer;
    int writer_restore;
} prc_master_off_plan;

typedef struct {
    uint32_t grade;
    uint32_t mode;
    uint32_t range1;
    uint32_t range2;
    uint32_t value;
    uint64_t x8;
    uint64_t passed;
    uint32_t out;
    int writer_active;
} prc_type_gate;

typedef struct {
    uint32_t grade;
    uint32_t stock_result;
    uint32_t guard;
    uint32_t request_type;
    uint32_t current_class;
    int writer_active;
    int in_range;
} prc_nctg_gate;

typedef struct {
    uint32_t owner;
    uint64_t token;
    int used;
} prc_retire_entry;

typedef struct {
    prc_retire_entry slots[PRC_RETIRE_SLOTS];
} prc_retire_queue;

typedef enum {
    PRC_MENU_REFRESH = 0,
    PRC_MENU_READONLY,
    PRC_MENU_SUBMIT,
    PRC_MENU_NOOP
} prc_menu_action;

int prc_grade_valid(uint32_t grade);
int prc_prores_selection_active(uint32_t file_type, uint32_t tone);
uint32_t prc_effective_grade(const prc_state *state);
prc_row_status prc_read_row(const prc_state *state);

prc_apply_plan prc_plan_apply(const prc_state *state, uint32_t grade);
void prc_capture_before_apply(prc_state *state);
void prc_commit_apply(prc_state *state, uint32_t grade);
void prc_fail_apply(prc_state *state);
prc_result prc_verify_after_apply(uint32_t file_type, uint32_t tone);

prc_restore_plan prc_plan_restore(const prc_state *state);
void prc_commit_restore(prc_state *state, prc_result result);
prc_master_off_plan prc_plan_master_off(const prc_state *state);

uint32_t prc_writer_type_value(uint32_t grade);
int prc_writer_type_rewrite(uint32_t *type_field, uint32_t grade);
int prc_writer_template(const uint8_t *stock, uint8_t *out, uint32_t length,
                        uint32_t grade);
uint32_t prc_writer_nctg(uint32_t grade, uint32_t file_type,
                         uint32_t current_class);
uint32_t prc_writer_fourcc(uint32_t fourcc);

int prc_writer_active(const prc_state *state);
void prc_writer_probe(prc_state *state, prc_slot slot);
prc_result prc_writer_install(prc_state *state, int *need_swap);
prc_result prc_writer_install_verify(prc_state *state, prc_slot after);
void prc_writer_restore(prc_state *state, int *need_restore);
int prc_writer_route_available(const prc_state *state);
int prc_type_gate_should_write(const prc_type_gate *gate);
int prc_template_gate_should_rewrite(int writer_active, uint32_t grade,
                                     int address_matches, uint32_t length);
int prc_nctg_gate_should_set_class(const prc_nctg_gate *gate);

int prc_row_bps_eligible(const prc_state *state, int row_matches_stock);
uint64_t prc_scale_row_bps(uint64_t stock_bps, uint32_t grade);

int prc_retire_identity_matches(const prc_state *state, uint32_t owner,
                                uint64_t token);
int prc_retire_enqueue(prc_retire_queue *queue, uint32_t owner, uint64_t token);
int prc_retire_process(prc_retire_queue *queue, prc_state *state);

prc_menu_action prc_menu_select(uint32_t current_grade, uint32_t selected_grade,
                                int writable, int recording_active);
int prc_config_restore_needed(uint32_t saved_grade, uint32_t current_grade,
                              int writable, int recording_active);

/* Complete pointer-free writer/rate policy published by z63.prores/v2. */
typedef struct {
    uint32_t file_type_prores, file_type_max, tone_max, grade_count;
    uint32_t template_len, name_len_off, name_off, name_capacity;
    uint32_t fourcc_tail[PRC_GRADE_COUNT];
    uint32_t type_value[PRC_GRADE_COUNT];
    uint32_t name_len[PRC_GRADE_COUNT];
    uint8_t names[PRC_GRADE_COUNT][24];
    uint32_t fourcc_count;
    uint32_t fourcc_from[4];
    uint32_t fourcc_to[4];
    uint32_t rate_rows, rate_den;
    uint32_t rate_num[PRC_GRADE_COUNT];
    uint32_t rate_round, rate_unit;
    uint32_t nctg_grade, nctg_file_type, nctg_from_class, nctg_to_class;
    uint32_t type_min_grade, type_max_grade, type_stock_value;
    uint32_t reserved[3];
} prc_policy_config_t;

int prc_policy_config(prc_policy_config_t *out);

#ifdef __cplusplus
}
#endif

#endif
