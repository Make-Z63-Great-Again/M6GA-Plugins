#include "movie_trace_runtime.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint32_t checks, failures;

static void check(int ok, const char *name)
{
    ++checks;
    if (ok) {
        printf("PASS %s\n", name);
    } else {
        ++failures;
        printf("FAIL %s\n", name);
    }
}

static FxZ63MovieTraceStatus initial_status(void)
{
    FxZ63MovieTraceStatus status;
    memset(&status, 0, sizeof(status));
    status.revision = 1u;
    status.writable = 1u;
    status.recording = 1u;
    status.movie_state = 2u;
    status.recording_epoch = 1u;
    status.file_type = 2u;
    status.rec_size = 2u;
    status.tier = 0u;
    status.thermal_policy = 2u;
    status.thermal_peak_c = (int16_t)(-32768);
    status.thermal_last_c = (int16_t)(-32768);
    return status;
}

static void test_limits_and_thermal_policy(void)
{
    check(gyro_movie_watermark_limit(2u, 2u, 0u) == GYRO_WM_NRAW_4K,
          "H.265 basic maps to N-RAW 4K watermark");
    check(gyro_movie_watermark_limit(2u, 2u, 3u) == GYRO_WM_NRAW_6K,
          "H.265 high maps to N-RAW 6K watermark");
    check(gyro_movie_watermark_limit(4u, 2u, 0u) == GYRO_WM_PRORES_HQ &&
          gyro_movie_watermark_limit(4u, 2u, 1u) == GYRO_WM_PRORES_422 &&
          gyro_movie_watermark_limit(4u, 2u, 2u) == GYRO_WM_PRORES_LT &&
          gyro_movie_watermark_limit(4u, 2u, 3u) == GYRO_WM_PRORES_PROXY,
          "ProRes grades select distinct watermarks");
    check(gyro_movie_watermark_limit(2u, 1u, 0u) == 0u &&
          gyro_movie_watermark_limit(3u, 2u, 0u) == 0u,
          "uncalibrated types and sizes disable watermark");
    check(gyro_movie_thermal_profile(2u, 0u) == FX_Z63_THERMAL_PROFILE_NRAW &&
          gyro_movie_thermal_profile(4u, 0u) == FX_Z63_THERMAL_PROFILE_PRORES_HQ &&
          gyro_movie_thermal_profile(4u, 1u) == FX_Z63_THERMAL_PROFILE_PRORES_422,
          "recording type and grade select thermal profile");

    FxZ63ThermalGuard guard;
    fx_z63_thermal_guard_arm(&guard, FX_Z63_THERMAL_PROFILE_NRAW);
    FxZ63ThermalSample sample = { 57, 40, 40, 40 };
    check(fx_z63_thermal_guard_sample(&guard, sample) == FX_Z63_THERMAL_WARN,
          "sample at warning threshold warns");
    sample.sz = 58;
    check(fx_z63_thermal_guard_sample(&guard, sample) == FX_Z63_THERMAL_CRITICAL &&
          guard.alarms == 1u && guard.peak_c == 58,
          "critical latches on first warning crossing");
    sample.sz = 55;
    check(fx_z63_thermal_guard_sample(&guard, sample) == FX_Z63_THERMAL_CRITICAL,
          "critical stays latched above hysteresis");
    sample.sz = 46;
    check(fx_z63_thermal_guard_sample(&guard, sample) == FX_Z63_THERMAL_OK,
          "cooling below hysteresis releases critical");
    fx_z63_thermal_guard_disarm(&guard);
    check(fx_z63_thermal_guard_state(&guard) == FX_Z63_THERMAL_OK,
          "disarmed guard reports OK");
}

static void test_watermark_policy(void)
{
    FxZ63WriteWatermark wm;
    memset(&wm, 0, sizeof(wm));
    wm.window_ticks = 10u;
    wm.sustain_windows = 2u;
    wm.max_errors = 0u;
    wm.limit_Bps = 1000u;
    wm.ticks_per_second = 30u;
    wm.headroom_pct = 10u;
    fx_z63_write_watermark_reset(&wm, 0u);
    fx_z63_write_watermark_batch(&wm, 10u, 0u, 0u, 0u);
    fx_z63_write_watermark_batch(&wm, 20u, 0u, 0u, 0u);
    check(wm.alarm == FX_Z63_WM_STARVED, "two empty windows alarm starved");
    fx_z63_write_watermark_clear_alarm(&wm);
    fx_z63_write_watermark_batch(&wm, 30u, 5000u, 1u, 0u);
    fx_z63_write_watermark_batch(&wm, 40u, 5000u, 1u, 0u);
    check(wm.alarm == FX_Z63_WM_OVER_DEMAND, "sustained high demand alarms");
    fx_z63_write_watermark_clear_alarm(&wm);
    fx_z63_write_watermark_batch(&wm, 50u, 10u, 1u, 1u);
    fx_z63_write_watermark_batch(&wm, 60u, 10u, 1u, 1u);
    check(wm.alarm == FX_Z63_WM_ERRORS, "sustained failed writes alarm");
}

static void test_runtime_state_machine(void)
{
    GyroMovieTraceState state;
    GyroMovieTraceAction action;
    gyro_movie_trace_reset(&state);
    FxZ63MovieTraceStatus status = initial_status();
    check(gyro_movie_trace_step(&state, &status, &action) &&
          action.want_set &&
          action.set.track_mask == GYRO_MOVIE_TRACK_MASK &&
          action.set.thermal_armed == 1u &&
          action.set.thermal_profile == FX_Z63_THERMAL_PROFILE_NRAW &&
          action.set.watermark_limit == GYRO_WM_NRAW_4K &&
          !action.want_command,
          "recording start arms thermal and watermark policy");

    status.revision = 2u;
    status.temp[0] = 58;
    status.temp[1] = 40;
    status.temp[2] = 40;
    status.temp[3] = 40;
    status.temp_sequence = 1u;
    status.tick = 1u;
    check(gyro_movie_trace_step(&state, &status, &action) &&
          action.want_set && action.set.thermal_state == FX_Z63_THERMAL_CRITICAL &&
          action.want_command && action.command.flush_request == 1u &&
          action.command.stop_request == 0u,
          "critical sample requests mechanical flush");

    status.revision = 3u;
    status.tick = 2u;
    status.flush_requested = 1u;
    status.handle_count = 0u;
    check(gyro_movie_trace_step(&state, &status, &action) &&
          action.want_command && action.command.stop_request == 1u,
          "zero handles allow stock stop after flush request");

    status.recording = 0u;
    status.handle_count = 0u;
    check(gyro_movie_trace_step(&state, &status, &action) &&
          action.want_set && action.set.track_mask == 0u &&
          action.set.thermal_armed == 0u && action.set.watermark_limit == 0u,
          "recording stop disarms policy and clears tracking");

    gyro_movie_trace_reset(&state);
    status = initial_status();
    (void)gyro_movie_trace_step(&state, &status, &action);
    status.temp_sequence = 1u;
    status.tick = 1u;
    status.temp[0] = 58;
    (void)gyro_movie_trace_step(&state, &status, &action);
    status.tick = 1u + GYRO_MOVIE_FLUSH_WATCHDOG_TICKS;
    status.handle_count = 1u;
    status.flush_done = 0u;
    check(gyro_movie_trace_step(&state, &status, &action) &&
          action.want_command && action.command.stop_request == 2u,
          "stalled flush watchdog requests forced stop");

    status.writable = 0u;
    check(!gyro_movie_trace_step(&state, &status, &action) &&
          !action.want_set && !action.want_command,
          "gate loss resets local state without commands");
}

int main(void)
{
    test_limits_and_thermal_policy();
    test_watermark_policy();
    test_runtime_state_machine();
    printf("movie trace host tests: %u/%u passed\n",
           checks - failures, checks);
    return failures == 0u ? 0 : 1;
}
