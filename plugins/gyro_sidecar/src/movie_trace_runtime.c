#include "movie_trace_runtime.h"

#include <stddef.h>

enum {
    THERMAL_POLICY_STOCK = 0u,
    THERMAL_POLICY_SAFE_STOP = 2u,
};

static void zero(void *out, uint32_t bytes)
{
    uint8_t *p = (uint8_t *)out;
    for (uint32_t i = 0u; i < bytes; ++i) p[i] = 0u;
}

void gyro_movie_trace_reset(GyroMovieTraceState *state)
{
    if (state) zero(state, (uint32_t)sizeof(*state));
}

static void configure_watermark(GyroMovieTraceState *state, uint32_t limit,
                                uint32_t tick)
{
    FxZ63WriteWatermark *wm = &state->watermark;
    if (!limit) {
        wm->limit_Bps = 0u;
        return;
    }
    wm->window_ticks = 30u;
    wm->sustain_windows = 5u;
    wm->max_errors = 0u;
    wm->ticks_per_second = 30u;
    wm->headroom_pct = 10u;
    wm->limit_Bps = limit;
    fx_z63_write_watermark_clear_alarm(wm);
    fx_z63_write_watermark_reset(wm, tick);
}

static void fill_set(const GyroMovieTraceState *state, uint32_t active,
                     FxZ63MovieTraceSet *set)
{
    zero(set, (uint32_t)sizeof(*set));
    set->track_mask = active ? GYRO_MOVIE_TRACK_MASK : 0u;
    set->thermal_armed = state->thermal.armed;
    set->thermal_profile = state->thermal.profile;
    set->thermal_state = state->thermal.state;
    set->thermal_samples = state->thermal.samples;
    set->thermal_alarms = state->thermal.alarms;
    set->thermal_peak_c = state->thermal.peak_c;
    set->thermal_last_c = state->thermal.last_c;
    set->watermark_limit = state->watermark.limit_Bps;
    set->watermark_alarm = state->watermark.alarm;
}

static int same_set(const FxZ63MovieTraceSet *left, const FxZ63MovieTraceSet *right)
{
    return left->track_mask == right->track_mask &&
        left->thermal_armed == right->thermal_armed &&
        left->thermal_profile == right->thermal_profile &&
        left->thermal_state == right->thermal_state &&
        left->thermal_samples == right->thermal_samples &&
        left->thermal_alarms == right->thermal_alarms &&
        left->thermal_peak_c == right->thermal_peak_c &&
        left->thermal_last_c == right->thermal_last_c &&
        left->watermark_limit == right->watermark_limit &&
        left->watermark_alarm == right->watermark_alarm;
}

static int begin_recording(GyroMovieTraceState *state,
                           const FxZ63MovieTraceStatus *status,
                           GyroMovieTraceAction *action)
{
    state->active = 1u;
    state->epoch = status->recording_epoch;
    state->seen_tick = status->tick;
    state->seen_temp_sequence = status->temp_sequence;
    state->seen_event_sequence = status->thermal_event_sequence;
    state->last_writes = status->writes;
    state->last_bytes = status->bytes_lo;
    state->last_errors = status->errors;
    state->flush_requested = 0u;
    state->stop_requested = 0u;
    state->flush_start_tick = 0u;
    uint32_t profile =
        gyro_movie_thermal_profile(status->file_type, status->tier);
    if (status->thermal_policy != THERMAL_POLICY_STOCK)
        fx_z63_thermal_guard_arm(&state->thermal, profile);
    else
        fx_z63_thermal_guard_disarm(&state->thermal);
    uint32_t limit = gyro_movie_watermark_limit(
        status->file_type, status->rec_size, status->tier);
    configure_watermark(state, limit, status->tick);
    fill_set(state, 1u, &action->set);
    action->want_set = 1u;
    state->last_set = action->set;
    state->have_set = 1u;
    return 1;
}

int gyro_movie_trace_step(GyroMovieTraceState *state,
                          const FxZ63MovieTraceStatus *status,
                          GyroMovieTraceAction *action)
{
    if (!state || !status || !action) return 0;
    zero(action, (uint32_t)sizeof(*action));
    if (!status->writable) {
        gyro_movie_trace_reset(state);
        return 0;
    }
    if (!status->recording) {
        if (state->active) {
            state->active = 0u;
            state->flush_requested = 0u;
            state->stop_requested = 0u;
            fx_z63_thermal_guard_disarm(&state->thermal);
            state->watermark.limit_Bps = 0u;
            fill_set(state, 0u, &action->set);
            if (!state->have_set || !same_set(&state->last_set, &action->set))
                action->want_set = 1u;
            state->last_set = action->set;
        }
        return 1;
    }
    if (!state->active || state->epoch != status->recording_epoch)
        return begin_recording(state, status, action);

    if (status->temp_sequence != state->seen_temp_sequence) {
        state->seen_temp_sequence = status->temp_sequence;
        if (state->thermal.armed) {
            FxZ63ThermalSample sample = {
                (int16_t)status->temp[0], (int16_t)status->temp[1],
                (int16_t)status->temp[2], (int16_t)status->temp[3],
            };
            (void)fx_z63_thermal_guard_sample(&state->thermal, sample);
        }
    }
    state->seen_event_sequence = status->thermal_event_sequence;

    uint32_t write_count = status->writes;
    uint32_t write_bytes = status->bytes_lo;
    uint32_t write_errors = status->errors;
    if (write_count != state->last_writes || write_bytes != state->last_bytes ||
        write_errors != state->last_errors || status->tick != state->seen_tick) {
        uint32_t bytes = write_bytes - state->last_bytes;
        uint32_t writes = write_count - state->last_writes;
        uint32_t errors = write_errors - state->last_errors;
        if (state->watermark.limit_Bps)
            fx_z63_write_watermark_batch(&state->watermark, status->tick,
                                         bytes, writes, errors);
        state->last_writes = write_count;
        state->last_bytes = write_bytes;
        state->last_errors = write_errors;
        state->seen_tick = status->tick;
    }

    if (status->thermal_policy == THERMAL_POLICY_SAFE_STOP && state->thermal.armed &&
        state->thermal.state == FX_Z63_THERMAL_CRITICAL) {
        if (!state->flush_requested) {
            state->flush_requested = 1u;
            state->flush_start_tick = status->tick;
            action->command.flush_request = 1u;
            action->want_command = 1u;
        } else if (!state->stop_requested && !status->stop_started) {
            uint32_t elapsed = status->tick - state->flush_start_tick;
            if (status->flush_done || status->handle_count == 0u) {
                state->stop_requested = 1u;
                action->command.stop_request = 1u;
                action->want_command = 1u;
            } else if (elapsed >= GYRO_MOVIE_FLUSH_WATCHDOG_TICKS) {
                state->stop_requested = 1u;
                action->command.stop_request = 2u;
                action->want_command = 1u;
            }
        }
    }

    fill_set(state, 1u, &action->set);
    if (!state->have_set || !same_set(&state->last_set, &action->set)) {
        action->want_set = 1u;
        state->last_set = action->set;
        state->have_set = 1u;
    }
    return 1;
}
