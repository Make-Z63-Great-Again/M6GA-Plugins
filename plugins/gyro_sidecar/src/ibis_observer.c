#include "gyro_sidecar_policy.h"

#ifdef FX_FREESTANDING
#include "fenestra_memory.h"
#else
#include <string.h>
#endif

static int abs_i32(int32_t value)
{
    return value < 0 ? (value == INT32_MIN ? INT32_MAX : -value) : value;
}

static int quiet_input(const ibis_observer *observer)
{
    for (uint32_t axis = 0u; axis < 3u; ++axis) {
        int32_t low = observer->window[0][axis];
        int32_t high = low;
        for (uint32_t i = 1u; i < observer->window_count; ++i) {
            int32_t value = observer->window[i][axis];
            if (value < low) low = value;
            if (value > high) high = value;
        }
        int64_t total = 0;
        for (uint32_t i = 0u; i < observer->window_count; ++i)
            total += observer->window[i][axis];
        int32_t mean = (int32_t)(total / (int64_t)observer->window_count);
        if (abs_i32(mean) > IBIS_OBSERVER_INPUT_ABS_LIMIT ||
            high - low > IBIS_OBSERVER_INPUT_SPAN_LIMIT)
            return 0;
    }
    return 1;
}

static void compute_bias(ibis_observer *observer)
{
    for (uint32_t axis = 0u; axis < 3u; ++axis) {
        int64_t total = 0;
        for (uint32_t i = 0u; i < observer->window_count; ++i)
            total += observer->window[i][axis];
        observer->bias[axis] = (int32_t)(total / (int64_t)observer->window_count);
    }
}

static void clear_bias(ibis_observer *observer)
{
    observer->bias[0] = 0;
    observer->bias[1] = 0;
    observer->bias[2] = 0;
}

void ibis_observer_reset(ibis_observer *observer)
{
    if (!observer) return;
    memset(observer, 0, sizeof(*observer));
    observer->status = IBIS_OBSERVER_NO_DATA;
    observer->fallback = IBIS_FALLBACK_NEED_WINDOW;
}

int ibis_observer_push(ibis_observer *observer, uint64_t ticks,
                       const int16_t channels[6])
{
    if (!observer || !channels || ticks == UINT64_MAX)
        return 0;
    if (observer->samples && ticks <= observer->last_ticks) {
        observer->status = IBIS_OBSERVER_REJECT;
        observer->fallback = IBIS_FALLBACK_TIMESTAMP;
        ++observer->rejected;
        observer->stable_run = 0u;
        observer->window_count = 0u;
        clear_bias(observer);
        return 0;
    }
    observer->first_ticks = observer->samples ? observer->first_ticks : ticks;
    observer->last_ticks = ticks;
    ++observer->samples;
    if (observer->window_count < IBIS_OBSERVER_WINDOW_SAMPLES) {
        for (uint32_t axis = 0u; axis < 3u; ++axis)
            observer->window[observer->window_count][axis] = channels[axis];
        ++observer->window_count;
    } else {
        for (uint32_t i = 1u; i < IBIS_OBSERVER_WINDOW_SAMPLES; ++i)
            for (uint32_t axis = 0u; axis < 3u; ++axis)
                observer->window[i - 1u][axis] = observer->window[i][axis];
        for (uint32_t axis = 0u; axis < 3u; ++axis)
            observer->window[IBIS_OBSERVER_WINDOW_SAMPLES - 1u][axis] = channels[axis];
    }
    if (observer->window_count < IBIS_OBSERVER_WINDOW_SAMPLES) {
        observer->status = IBIS_OBSERVER_HOLD;
        observer->fallback = IBIS_FALLBACK_NEED_WINDOW;
        observer->stable_run = 0u;
        clear_bias(observer);
        return 0;
    }
    if (!quiet_input(observer)) {
        observer->status = IBIS_OBSERVER_HOLD;
        observer->fallback = IBIS_FALLBACK_INPUT_MOTION;
        observer->stable_run = 0u;
        clear_bias(observer);
        return 0;
    }
    ++observer->stable_run;
    compute_bias(observer);
    if (observer->stable_run >= IBIS_OBSERVER_STABLE_CONFIRMATIONS) {
        observer->status = IBIS_OBSERVER_READY;
        observer->fallback = IBIS_FALLBACK_NONE;
        return 1;
    }
    observer->status = IBIS_OBSERVER_HOLD;
    observer->fallback = IBIS_FALLBACK_NEED_WINDOW;
    clear_bias(observer);
    return 0;
}

int ibis_observer_ready(const ibis_observer *observer)
{
    return observer && observer->status == IBIS_OBSERVER_READY;
}

const char *ibis_observer_status(const ibis_observer *observer)
{
    if (!observer || observer->status == IBIS_OBSERVER_NO_DATA) return "no_data";
    if (observer->status == IBIS_OBSERVER_READY) return "ready";
    if (observer->status == IBIS_OBSERVER_REJECT) return "reject";
    return "hold";
}

const char *ibis_observer_fallback(const ibis_observer *observer)
{
    if (!observer || observer->fallback == IBIS_FALLBACK_NEED_WINDOW) return "need_quiet_window";
    if (observer->fallback == IBIS_FALLBACK_TIMESTAMP) return "non_monotonic_timestamp";
    if (observer->fallback == IBIS_FALLBACK_INPUT_MOTION) return "input_window_not_quiet";
    if (observer->fallback == IBIS_FALLBACK_FEEDBACK_UNAVAILABLE) return "feedback_unavailable";
    if (observer->fallback == IBIS_FALLBACK_DROPPED_SAMPLES) return "dropped_samples";
    return "none";
}

static int feedback_quiet(const ibis_feedback_gate *gate)
{
    for (uint32_t axis = 0u; axis < 3u; ++axis) {
        int position_min = gate->window[0].position[axis];
        int position_max = position_min;
        for (uint32_t i = 0u; i < gate->window_count; ++i) {
            const ibis_feedback_sample *sample = &gate->window[i];
            if (abs_i32(sample->p0[axis]) > 256 || abs_i32(sample->p1[axis]) > 512)
                return 0;
            if (sample->position[axis] < position_min) position_min = sample->position[axis];
            if (sample->position[axis] > position_max) position_max = sample->position[axis];
        }
        if (position_max - position_min > 16) return 0;
    }
    return 1;
}

void ibis_feedback_gate_reset(ibis_feedback_gate *gate)
{
    if (!gate) return;
    memset(gate, 0, sizeof(*gate));
}

int ibis_feedback_gate_update(ibis_feedback_gate *gate,
                              const ibis_feedback_sample *sample)
{
    if (!gate || !sample) {
        if (gate) ibis_feedback_gate_reset(gate);
        return 0;
    }
    if (gate->window_count < IBIS_OBSERVER_WINDOW_SAMPLES)
        gate->window[gate->window_count++] = *sample;
    else {
        for (uint32_t i = 1u; i < IBIS_OBSERVER_WINDOW_SAMPLES; ++i)
            gate->window[i - 1u] = gate->window[i];
        gate->window[IBIS_OBSERVER_WINDOW_SAMPLES - 1u] = *sample;
    }
    if (gate->window_count < IBIS_OBSERVER_WINDOW_SAMPLES || !feedback_quiet(gate)) {
        gate->stable_run = 0u;
        gate->result = 0u;
        return 0;
    }
    ++gate->stable_run;
    gate->result = gate->stable_run >= IBIS_OBSERVER_STABLE_CONFIRMATIONS;
    return (int)gate->result;
}
