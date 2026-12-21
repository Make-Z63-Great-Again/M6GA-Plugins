#ifndef AF_CODEC_GATE_CORE_H
#define AF_CODEC_GATE_CORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Pure C99 policy for extension plans. No firmware, AF, or recording hooks. */
typedef enum { AFCG_UNKNOWN = 0, AFCG_NO, AFCG_YES } afcg_support;
typedef enum {
    AFCG_CODEC_STOCK = 0, AFCG_PRORES_RAW, AFCG_PRORES_RAW_HQ, AFCG_H265_OPEN_GATE
} afcg_codec;
typedef enum { AFCG_STOCK_READOUT = 0, AFCG_OPEN_GATE } afcg_readout;
typedef enum { AFCG_AF_UNSPECIFIED = 0, AFCG_AF_SINGLE_POINT, AFCG_AF_OTHER } afcg_af;
typedef enum {
    AFCG_THERMAL_UNKNOWN = 0, AFCG_THERMAL_HOT, AFCG_THERMAL_WARM, AFCG_THERMAL_COOL
} afcg_thermal;
typedef enum { AFCG_SENSOR = 0, AFCG_ENCODER, AFCG_MEDIA, AFCG_RAIL_COUNT } afcg_rail;

typedef struct {
    afcg_codec codec;
    afcg_readout readout;
    afcg_af af;
    bool subject_overlay;  /* Visualization only; never drives AF or the lens. */
    uint32_t context_id;   /* Opaque identity for firmware/sensor/media/capture context. */
    uint32_t width, height;
    uint32_t fps_num, fps_den;
    uint8_t bit_depth;
} afcg_request;

typedef struct {
    afcg_request mode;     /* Exact tuple; no scaling, fps aliases, or tier substitution. */
    afcg_support supported;
    afcg_thermal minimum_thermal; /* WARM or COOL; HOT never admits an extension. */
    uint64_t required_bps[AFCG_RAIL_COUNT]; /* Total upper-bound demand per rail, including overlay. */
} afcg_profile;

typedef struct {
    afcg_support available; /* Only YES authorizes use; NO is explicitly unavailable. */
    uint64_t sustainable_bps, reserved_bps;
} afcg_budget;

typedef struct {
    uint32_t context_id;
    afcg_support fresh;     /* YES only for validated, current, matching telemetry. */
    afcg_support subject_overlay_capability;
    afcg_thermal thermal;
    afcg_budget budget[AFCG_RAIL_COUNT];
    const afcg_profile *profiles;
    size_t profile_count;
} afcg_evidence;

typedef struct {
    bool master_enabled;
    bool custom_active;
    afcg_request effective; /* Only valid when custom_active. Otherwise stock owns all settings. */
} afcg_state;

typedef enum {
    AFCG_OK = 0, AFCG_BAD_ARGUMENT, AFCG_BAD_MODE, AFCG_AF_NOT_SINGLE_POINT,
    AFCG_MODE_CONFLICT, AFCG_EVIDENCE_UNKNOWN, AFCG_PROFILE_UNKNOWN,
    AFCG_PROFILE_UNSUPPORTED, AFCG_PROFILE_AMBIGUOUS, AFCG_PROFILE_INVALID,
    AFCG_OVERLAY_UNKNOWN, AFCG_OVERLAY_UNSUPPORTED,
    AFCG_THERMAL_UNKNOWN_REASON, AFCG_THERMAL_LIMIT,
    AFCG_BANDWIDTH_UNKNOWN, AFCG_SENSOR_LIMIT, AFCG_ENCODER_LIMIT, AFCG_MEDIA_LIMIT
} afcg_reason;

typedef struct {
    afcg_reason request_reason; /* AFCG_OK for refresh/off; otherwise candidate verdict. */
    afcg_reason fallback_reason; /* Non-OK only when an active extension was cleared for safety. */
} afcg_result;

/*
 * Begin with afcg_init (or zero initialization), then treat state as read-only
 * outside these functions. Each transition validates before one state commit.
 * Caller serializes all calls/state readers and provides immutable, coherent evidence
 * for each call. This API does not promise C-level lock-free atomicity or perform
 * hardware transitions. A NULL state is rejected by apply/refresh.
 */
void afcg_init(afcg_state *state);

/*
 * master_enabled == false is unconditional one-step stock pass-through and does
 * not use request/evidence. An enabled stock/no-overlay request is pass-through as
 * well. Rejection never installs the attempted candidate; it preserves the
 * old active plan only if that plan also passes in the supplied snapshot.
 */
afcg_result afcg_apply(afcg_state *state, bool master_enabled,
                      const afcg_request *request, const afcg_evidence *evidence);

/*
 * Recheck as soon as context/telemetry changes, and before each use of a custom
 * plan. Unsafe or unknown evidence clears the entire extension plan in one commit.
 * Returning to safe pressure does not restore the rejected plan automatically.
 */
afcg_result afcg_refresh(afcg_state *state, const afcg_evidence *evidence);

#endif
