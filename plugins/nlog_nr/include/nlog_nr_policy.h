#ifndef M6GA_NLOG_NR_POLICY_H
#define M6GA_NLOG_NR_POLICY_H

/*
 * Pure N-Log High ISO NR policy extracted from the Fenestra port.
 * No SDK headers, firmware addresses, frame offsets, or I/O live here:
 * callers feed state and observed results in, then execute the returned
 * decisions through the z63 services declared in plugin.json.
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    NLOG_NR_TIER_OFF = 0u,
    NLOG_NR_TIER_LOW = 1u,
    NLOG_NR_TIER_NORMAL = 2u,
    NLOG_NR_TIER_HIGH = 3u,
    NLOG_NR_TIER_COUNT = 4u
};

enum {
    NLOG_NR_LOG_NLOG = 0u,
    NLOG_NR_LOG_SLOG3 = 1u,
    NLOG_NR_LOG_LOG3G10 = 2u,
    NLOG_NR_LOG_COUNT = 3u
};

#define NLOG_NR_FILE_H265 3u
#define NLOG_NR_FILE_PRORES 4u
#define NLOG_NR_STOCK_TONE_SHARED 2u
#define NLOG_NR_TONE_KEY_H265 UINT32_C(0x06000f3e)
#define NLOG_NR_TONE_KEY_PRORES UINT32_C(0x06000f3d)
#define NLOG_NR_FILE_TYPE_KEY UINT32_C(0x06000f06)

typedef enum {
    NLOG_NR_TONE_OTHER = 0,
    NLOG_NR_TONE_H265 = 1,
    NLOG_NR_TONE_PRORES = 2
} nlog_nr_tone_slot;

typedef enum {
    NLOG_NR_OK = 0,
    NLOG_NR_ERR_ARGUMENT,
    NLOG_NR_ERR_LEVEL,
    NLOG_NR_ERR_INACTIVE,
    NLOG_NR_ERR_BUSY,
    NLOG_NR_ERR_WRITE,
    NLOG_NR_ERR_READBACK,
    NLOG_NR_ERR_SELECT
} nlog_nr_result;

typedef struct {
    uint32_t master;
    uint32_t allow_nlog_nr;
    uint32_t allow_log_type;
    uint32_t log_type_selected;
    uint32_t log_type;
    uint32_t nlog_nr_selected;
    uint32_t nlog_nr;
    uint32_t saved_level;
    uint32_t saved_valid;
} nlog_nr_state;

typedef struct {
    uint32_t level;
    uint32_t nr_enabled;
} nlog_nr_frame_result;

typedef struct {
    nlog_nr_result result;
    uint32_t read_current;
    uint32_t tier;
} nlog_nr_apply_plan;

typedef struct {
    nlog_nr_result result;
    uint32_t needs_write;
    uint32_t level;
} nlog_nr_restore_plan;

int nlog_nr_tier_valid(uint32_t tier);
int nlog_nr_file_type_supported(uint32_t file_type);
int nlog_nr_log_type_effective(const nlog_nr_state *state, uint32_t *log_type);
int nlog_nr_active(const nlog_nr_state *state);
int nlog_nr_seed_from_native(nlog_nr_state *state, int readable,
                             uint32_t native_level);
uint32_t nlog_nr_selected_tier(const nlog_nr_state *state);

uint32_t nlog_nr_r115_result(const nlog_nr_state *state, nlog_nr_tone_slot slot,
                             uint32_t stock_result);
int nlog_nr_frame_should_apply(const nlog_nr_state *state, int frame_valid,
                               int snapshot_valid, uint32_t snapshot_tone,
                               int file_type_readable, uint32_t file_type);
nlog_nr_frame_result nlog_nr_frame_result_for(uint32_t stock_level);

nlog_nr_apply_plan nlog_nr_plan_apply(const nlog_nr_state *state, uint32_t tier,
                                      int record_busy);
nlog_nr_result nlog_nr_check_write(int set_ok, int readback_ok,
                                   uint32_t readback, uint32_t expected);
int nlog_nr_apply_rollback(nlog_nr_result result);
void nlog_nr_commit_apply(nlog_nr_state *state, uint32_t previous_level,
                          uint32_t tier);

nlog_nr_restore_plan nlog_nr_plan_restore(const nlog_nr_state *state);
nlog_nr_result nlog_nr_check_restore_write(const nlog_nr_state *state,
                                           int set_ok, int readback_ok,
                                           uint32_t readback);
void nlog_nr_commit_restore(nlog_nr_state *state);

#ifdef __cplusplus
}
#endif

#endif
