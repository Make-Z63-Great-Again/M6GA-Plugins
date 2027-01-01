#ifndef M6GA_GYRO_SIDECAR_POLICY_H
#define M6GA_GYRO_SIDECAR_POLICY_H

/*
 * Pure Gyroflow .gcsv sidecar and status-page policy extracted from the
 * M6GA-Fenestra port. No SDK headers, firmware addresses, route assembly,
 * atomics, seqlocks, or card I/O live here: the Port adapter observes
 * state and executes the returned decisions through declared services.
 */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GYRO_SIDECAR_PATH_MAX 96u
#define GYRO_SIDECAR_STEM_MAX 16u
#define GYRO_SIDECAR_LINE_MAX 48u
#define GYRO_SIDECAR_HEADER_MAX 512u
#define GYRO_SIDECAR_BASE_GSCALE_PPB 1000000u /* 0.001 rad/s/LSB */

/*
 * IBIS-R1 is deliberately an observer. It can label a quiet input window and
 * report a bias candidate, but it never writes a VR/IBIS controller parameter.
 * The limits are firmware-internal counts from the Z6III research replay; they
 * are not degrees/s, pixels, Hall units, or actuator travel.
 */
#define IBIS_OBSERVER_WINDOW_SAMPLES 8u
#define IBIS_OBSERVER_STABLE_CONFIRMATIONS 3u
#define IBIS_OBSERVER_INPUT_ABS_LIMIT 256
#define IBIS_OBSERVER_INPUT_SPAN_LIMIT 16

enum {
    IBIS_OBSERVER_NO_DATA = 0u,
    IBIS_OBSERVER_HOLD = 1u,
    IBIS_OBSERVER_READY = 2u,
    IBIS_OBSERVER_REJECT = 3u
};

enum {
    IBIS_FALLBACK_NONE = 0u,
    IBIS_FALLBACK_NEED_WINDOW = 1u,
    IBIS_FALLBACK_TIMESTAMP = 2u,
    IBIS_FALLBACK_INPUT_MOTION = 3u,
    IBIS_FALLBACK_FEEDBACK_UNAVAILABLE = 4u,
    IBIS_FALLBACK_DROPPED_SAMPLES = 5u
};

typedef struct {
    uint64_t first_ticks, last_ticks;
    int16_t window[IBIS_OBSERVER_WINDOW_SAMPLES][3];
    int32_t bias[3];
    uint32_t window_count, stable_run, samples, rejected;
    uint32_t status, fallback;
} ibis_observer;

typedef struct {
    int16_t p0[3], p1[3], position[3];
} ibis_feedback_sample;

typedef struct {
    ibis_feedback_sample window[IBIS_OBSERVER_WINDOW_SAMPLES];
    uint32_t window_count, stable_run, result;
} ibis_feedback_gate;

void ibis_observer_reset(ibis_observer *observer);
int ibis_observer_push(ibis_observer *observer, uint64_t ticks,
                       const int16_t channels[6]);
int ibis_observer_ready(const ibis_observer *observer);
const char *ibis_observer_status(const ibis_observer *observer);
const char *ibis_observer_fallback(const ibis_observer *observer);

void ibis_feedback_gate_reset(ibis_feedback_gate *gate);
int ibis_feedback_gate_update(ibis_feedback_gate *gate,
                              const ibis_feedback_sample *sample);

enum {
    GYRO_SCALE_BASE_ONLY = 0u,
    GYRO_SCALE_FPS_SCALED = 1u,
    GYRO_SCALE_MEASURED_RATE = 2u,
    GYRO_SCALE_CALIBRATED = 4u
};

typedef struct {
    uint64_t first, last, last_history;
    uint32_t fresh, repeated, points, unknown, incomplete;
    int16_t endpoint[3];
} gyro_packet_stats;

typedef struct {
    uint32_t tick_hz;
    uint64_t tscale_fs;      /* 0 -> round(1e15 / tick_hz) */
    uint32_t gscale_ppb;     /* 0 -> GYRO_SIDECAR_BASE_GSCALE_PPB (0.001) */
    uint32_t fps_num;        /* 0 if unknown */
    uint32_t fps_den;        /* > 0 when fps_num > 0 */
    uint32_t sample_rate_hz; /* 0 if unknown */
    uint32_t scale_flags;    /* GYRO_SCALE_* */
    uint32_t dropped;        /* sample gaps reported by the capture service */
    uint32_t has_meta;       /* 1 to emit fps/sample_rate_hz/scale_flags comments */
    const gyro_packet_stats *packets; /* only after a successful GVR commit */
    const ibis_observer *ibis; /* optional read-only IBIS observer summary */
} gyro_sidecar_header_meta;
#define GYRO_SIDECAR_MOVIE_PATH_MAX 260u
#define GYRO_SIDECAR_RESULT_NONE UINT32_MAX

#define GYRO_SIDECAR_STATUS_BYTES 16u
#define GYRO_SIDECAR_STATUS_DELAY 64u
#define GYRO_SIDECAR_OPEN_RETRY_MS 5000u
#define GYRO_SIDECAR_OPEN_ERR_NO_BINDING 4

enum {
    GYRO_MOVIE_IDLE = 0u,
    GYRO_MOVIE_STARTING = 1u,
    GYRO_MOVIE_LIVE = 2u,
    GYRO_MOVIE_STOPPING = 3u
};

/* ------------------------------------------------------------------ */
/* Movie path, sidecar path, temp path, and .gcsv formatting          */
/* ------------------------------------------------------------------ */

int gyro_sidecar_movie_file(const char *path);
int gyro_sidecar_derive_path(const char *video_path, char *out,
                             size_t out_cap);
int gyro_sidecar_make_temp_path(const char *path, char *out, size_t out_cap);

/* Returns the formatted byte count (excluding NUL), or -1 on bad args or
 * insufficient capacity. Format: "<ticks>,<v0>,<v1>,<v2>\n". */
int gyro_sidecar_format_row(char *out, size_t cap, uint64_t ticks,
                            const int16_t v[6]);

/* Returns the Gyroflow 1.3 header length (excluding NUL), or -1 when
 * tick_hz is zero or the buffer cannot hold the full header. */
int gyro_sidecar_format_header(char *out, size_t cap, uint32_t tick_hz);

/* Extended header formatter supporting dynamic gscale_ppb (default 0.001),
 * tscale_fs (derived from tick_hz when 0), and metadata comment lines for
 * fps, sample_rate_hz, and scale_flags (explicitly marked uncalibrated when
 * GYRO_SCALE_CALIBRATED is unset). */
int gyro_sidecar_format_header_ex(char *out, size_t cap,
                                  const gyro_sidecar_header_meta *meta);

/* ------------------------------------------------------------------ */
/* Ring bookkeeping (same one-slot-reserved drop policy as the Port)  */
/* ------------------------------------------------------------------ */

typedef struct {
    uint32_t capacity;
    uint32_t head;
    uint32_t tail;
    uint32_t dropped;
} gyro_sidecar_ring;

void gyro_sidecar_ring_reset(gyro_sidecar_ring *ring, uint32_t capacity);
int gyro_sidecar_ring_push(gyro_sidecar_ring *ring);
int gyro_sidecar_ring_pop(gyro_sidecar_ring *ring);
uint32_t gyro_sidecar_ring_count(const gyro_sidecar_ring *ring);

/* ------------------------------------------------------------------ */
/* Capture gating, movie tick transitions, and timeline origin        */
/* ------------------------------------------------------------------ */

typedef struct {
    uint32_t enabled;
    uint32_t app_ready;
    uint32_t armed;
    uint32_t movie_state;
} gyro_sidecar_gate;

int gyro_sidecar_tick_allowed(uint32_t app_ready, uint32_t enabled);
int gyro_sidecar_capture_allowed(const gyro_sidecar_gate *gate);
int gyro_sidecar_open_allowed(uint32_t app_ready, uint32_t enabled, int created,
                              uint32_t movie_state, const char *path);

typedef struct {
    uint32_t live;
    uint32_t started;
    uint32_t ended;
} gyro_sidecar_tick_events;

gyro_sidecar_tick_events gyro_sidecar_tick_events_for(uint32_t movie_state,
                                                      uint32_t was_live);

typedef struct {
    uint32_t capturing;
    uint32_t samples;
    uint64_t start_ticks;
    uint32_t tick_hz;
} gyro_sidecar_capture;

void gyro_sidecar_capture_init(gyro_sidecar_capture *capture);
void gyro_sidecar_capture_reset(gyro_sidecar_capture *capture);
int gyro_sidecar_capture_accept(gyro_sidecar_capture *capture,
                                uint64_t now_ticks, uint64_t tick_rate_hz);
int gyro_sidecar_relative_ticks(uint64_t sample_ticks, uint64_t origin,
                                uint64_t *relative);

/* ------------------------------------------------------------------ */
/* Clip results, enable/disable plan, stop plan, close and commit     */
/* ------------------------------------------------------------------ */

typedef struct {
    uint32_t rows;
    uint32_t open_rc;
    uint32_t write_rc;
    uint32_t close_rc;
    uint32_t commit_rc;
    uint32_t last_result;
} gyro_sidecar_clip_results;

gyro_sidecar_clip_results gyro_sidecar_clip_results_begin(void);
uint32_t gyro_sidecar_record_io_result(uint32_t *slot, uint32_t last_result,
                                       uint32_t rc);

typedef struct {
    uint32_t enabled;
    uint32_t disarm_hook;
    uint32_t close_recording;
    uint32_t reset_capture;
    uint32_t clear_path;
    uint32_t reset_clip_results;
    uint32_t reset_last_live;
    uint32_t reset_last_movie_state;
} gyro_sidecar_enable_plan;

gyro_sidecar_enable_plan gyro_sidecar_plan_enable(int on, uint32_t app_ready,
                                                  uint32_t current_enabled,
                                                  uint32_t recording);

typedef enum {
    GYRO_SIDECAR_STOP_READY = 0,
    GYRO_SIDECAR_STOP_NO_PATH,
    GYRO_SIDECAR_STOP_BAD_TEMP,
    GYRO_SIDECAR_STOP_NO_ORIGIN,
    GYRO_SIDECAR_STOP_NO_SAMPLES,
    GYRO_SIDECAR_STOP_NO_RATE,
    GYRO_SIDECAR_STOP_HEADER_OVERFLOW
} gyro_sidecar_stop_status;

typedef struct {
    gyro_sidecar_stop_status status;
    char path[GYRO_SIDECAR_PATH_MAX];
    char temp[GYRO_SIDECAR_PATH_MAX];
    char header[GYRO_SIDECAR_HEADER_MAX];
    uint32_t header_length;
} gyro_sidecar_stop_plan;

gyro_sidecar_stop_plan gyro_sidecar_plan_stop(const char *sidecar_path,
                                              uint32_t samples,
                                              uint64_t start_ticks,
                                              uint32_t tick_hz);
gyro_sidecar_stop_plan gyro_sidecar_plan_stop_ex(
    const char *sidecar_path, uint32_t samples, uint64_t start_ticks,
    uint32_t tick_hz, const gyro_sidecar_header_meta *meta);
int gyro_sidecar_close_succeeded(int flush_ok, uint32_t close_rc);
int gyro_sidecar_commit_clip(int rename_ok, uint32_t *clips_done);

/* ------------------------------------------------------------------ */
/* Route branch word decoding and enable/arm plan                     */
/* ------------------------------------------------------------------ */

int gyro_sidecar_decode_branch(uint32_t word, uint64_t site, uint64_t *target);
int gyro_sidecar_route_target_ok(uint32_t word, uint64_t site,
                                 uint64_t stock_target,
                                 uint64_t veneer_begin, uint64_t veneer_end);

typedef struct {
    int32_t result;
    uint32_t hook_armed;
    uint32_t route_installed;
} gyro_sidecar_route_plan;

gyro_sidecar_route_plan gyro_sidecar_plan_route(int on, int app_ready,
                                                int enabled, int branch_valid,
                                                uint32_t current_route_installed);

/* ------------------------------------------------------------------ */
/* camera.motion.gyro status page policy                              */
/* ------------------------------------------------------------------ */

typedef struct {
    uint32_t clips_done;
    uint32_t rows;
    uint32_t recording;
    uint32_t last_error;
} gyro_sidecar_status;

typedef enum {
    GYRO_SIDECAR_OPEN_ACCEPT = 0,
    GYRO_SIDECAR_OPEN_RETRY,
    GYRO_SIDECAR_OPEN_ERROR
} gyro_sidecar_open_outcome;

typedef struct {
    gyro_sidecar_open_outcome outcome;
    uint64_t binding;
    uint32_t retry_at_ms;
    int32_t error;
} gyro_sidecar_open_plan;

gyro_sidecar_open_plan gyro_sidecar_plan_open_reply(int32_t reply_result,
                                                    int capability_denied,
                                                    uint64_t binding_value,
                                                    uint32_t now_ms);
int gyro_sidecar_retry_due(uint32_t now_ms, uint32_t retry_at_ms);

typedef struct {
    int available;
    gyro_sidecar_status status;
    uint32_t auto_delay;
} gyro_sidecar_status_reply;

gyro_sidecar_status_reply gyro_sidecar_status_from_reply(int reply_ok,
                                                         const uint8_t *data,
                                                         size_t bytes);
int gyro_sidecar_format_status_text(char *out, size_t cap,
                                    const gyro_sidecar_status_reply *reply);

typedef struct {
    int submit_status;
    int refresh_ui;
    int reset_auto_delay;
} gyro_sidecar_ui_plan;

gyro_sidecar_ui_plan gyro_sidecar_plan_ui_event(int is_action_control,
                                                int is_activate);

typedef enum {
    GYRO_SIDECAR_POLL_WAIT = 0,
    GYRO_SIDECAR_POLL_SUBMIT_STATUS
} gyro_sidecar_poll_decision;

gyro_sidecar_poll_decision gyro_sidecar_poll_step(uint32_t *auto_delay);

#ifdef __cplusplus
}
#endif

#endif
