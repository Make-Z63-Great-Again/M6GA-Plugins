#ifndef M6GA_GYRO_MOVIE_TRACE_RUNTIME_H
#define M6GA_GYRO_MOVIE_TRACE_RUNTIME_H

#include "fenestra_z63_sdk.h"
#include "movie_trace_policy.h"
#include "thermal_guard.h"
#include "write_watermark.h"

#define GYRO_MOVIE_FLUSH_WATCHDOG_TICKS 150u
#define GYRO_MOVIE_TRACK_MASK 0x03u

typedef struct {
    FxZ63ThermalGuard thermal;
    FxZ63WriteWatermark watermark;
    FxZ63MovieTraceSet last_set;
    uint32_t have_set;
    uint32_t active;
    uint32_t epoch;
    uint32_t seen_tick;
    uint32_t seen_temp_sequence;
    uint32_t seen_event_sequence;
    uint32_t last_writes;
    uint32_t last_bytes;
    uint32_t last_errors;
    uint32_t flush_requested;
    uint32_t stop_requested;
    uint32_t flush_start_tick;
} GyroMovieTraceState;

typedef struct {
    FxZ63MovieTraceSet set;
    FxZ63MovieTraceCommand command;
    uint32_t want_set;
    uint32_t want_command;
} GyroMovieTraceAction;

void gyro_movie_trace_reset(GyroMovieTraceState *state);
int gyro_movie_trace_step(GyroMovieTraceState *state,
                          const FxZ63MovieTraceStatus *status,
                          GyroMovieTraceAction *action);

#endif
