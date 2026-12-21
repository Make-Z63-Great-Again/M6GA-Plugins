#ifndef M6GA_PRO_RES_CTRL_RECORD_POLICY_H
#define M6GA_PRO_RES_CTRL_RECORD_POLICY_H

/*
 * Pure H.265 3:2 recording-session policy published through
 * camera.video.record_session/v2. No SDK headers, firmware addresses or I/O
 * live here: the WLM owns the decision data, Port executes the stock calls.
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PRC_REC_REG_RULES 2u
#define PRC_REC_SIZE_RULES 2u
#define PRC_REC_HALF_RULES 4u

typedef struct {
    uint32_t stock_slot, open_slot, stock_count, open_count;
    uint32_t stock_header, handle_tag, handle_index_max;
    uint32_t file_type_h265, file_type_h26510, uhd_size, rate_first, rate_last;
    uint32_t mode_explicit, opengate_kind, auto_enabled, stage_reject, kind_h265;
    uint32_t pair_key, pair_open[2];
    uint32_t reg_in_size[PRC_REC_REG_RULES];
    uint32_t reg_in_half[PRC_REC_REG_RULES];
    uint32_t reg_in_rows[PRC_REC_REG_RULES];
    uint32_t reg_out_size[PRC_REC_REG_RULES];
    uint32_t reg_out_half[PRC_REC_REG_RULES];
    uint32_t reg_out_rows[PRC_REC_REG_RULES];
    uint32_t bld_rows_low[2], bld_rows_high;
    uint32_t bld_size_in[PRC_REC_SIZE_RULES];
    uint32_t bld_size_out[PRC_REC_SIZE_RULES];
    uint32_t bld_half_in[PRC_REC_HALF_RULES];
    uint32_t bld_half_out[PRC_REC_HALF_RULES];
    uint32_t bld_rows_out, bld_rows_out_low, bld_extra_in, bld_extra_out;
    uint32_t stop_open_arg, stop_stock_arg, stop_surface_rows;
    uint32_t geom_width, geom_height_in, geom_height_out;
    uint32_t geom_sel_idx, geom_default_idx;
    uint32_t rate_k0, rate_k1_max, rate_k2, rate_in_rows, rate_out_rows;
    uint32_t nctg_mode, nctg_proxy, nctg_in, nctg_out;
    uint32_t reserved[4];
} prc_record_policy_config_t;

int prc_record_policy_config(prc_record_policy_config_t *out);

uint32_t prc_record_choice(const prc_record_policy_config_t *policy,
                           uint32_t type, uint32_t uhd_size, uint32_t rate,
                           uint32_t size10, uint32_t rate10, uint32_t mode);
int prc_record_reg_rewrite(const prc_record_policy_config_t *policy,
                           uint32_t *size, uint32_t *half, uint32_t *rows);
int prc_record_bld_rewrite(const prc_record_policy_config_t *policy,
                           uint32_t *size, uint32_t *half, uint32_t *rows,
                           uint32_t *extra);
uint32_t prc_record_stop_arg(const prc_record_policy_config_t *policy,
                             uint32_t arg, uint32_t record_id,
                             uint32_t surface_id, uint32_t surface_rows,
                             int surface_ok);
uint32_t prc_record_fix_rows(const prc_record_policy_config_t *policy,
                             uint32_t width, uint32_t height);
uint32_t prc_record_rate_rows(const prc_record_policy_config_t *policy,
                              const uint32_t key[4], uint32_t rows);
uint32_t prc_record_nctg_value(const prc_record_policy_config_t *policy,
                               uint32_t mode, uint32_t proxy, uint32_t value);

#ifdef __cplusplus
}
#endif

#endif
