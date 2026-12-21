#include "thermal_guard.h"

enum { THERMAL_HYSTERESIS_C = 3 };

static const int16_t sensor_warn_c[FX_Z63_THERMAL_SENSOR_COUNT] = { 50, 47, 52, 62 };
static const int16_t sensor_critical_c[FX_Z63_THERMAL_SENSOR_COUNT] = { 58, 55, 60, 70 };
static const int16_t profile_margin_c[FX_Z63_THERMAL_PROFILE_COUNT] = { 0, 2, 1, 4 };

int fx_z63_thermal_guard_limits(uint32_t profile, uint32_t sensor,
                                int16_t *warn_c, int16_t *critical_c)
{
    if (profile >= FX_Z63_THERMAL_PROFILE_COUNT ||
        sensor >= FX_Z63_THERMAL_SENSOR_COUNT)
        return 0;
    if (warn_c) *warn_c = (int16_t)(sensor_warn_c[sensor] - profile_margin_c[profile]);
    if (critical_c)
        *critical_c = (int16_t)(sensor_critical_c[sensor] - profile_margin_c[profile]);
    return 1;
}

void fx_z63_thermal_guard_arm(FxZ63ThermalGuard *guard, uint32_t profile)
{
    if (!guard || profile >= FX_Z63_THERMAL_PROFILE_COUNT) return;
    guard->armed = 1u;
    guard->profile = profile;
    guard->state = FX_Z63_THERMAL_OK;
    guard->samples = 0u;
    guard->alarms = 0u;
    guard->peak_c = (int16_t)(-32768);
    guard->last_c = (int16_t)(-32768);
}

void fx_z63_thermal_guard_disarm(FxZ63ThermalGuard *guard)
{
    if (!guard) return;
    guard->armed = 0u;
}

static int16_t max_sensor(FxZ63ThermalSample sample)
{
    int16_t hottest = sample.sz;
    if (sample.main > hottest) hottest = sample.main;
    if (sample.wifi > hottest) hottest = sample.wifi;
    if (sample.cfx > hottest) hottest = sample.cfx;
    return hottest;
}

uint32_t fx_z63_thermal_guard_sample(FxZ63ThermalGuard *guard,
                                     FxZ63ThermalSample sample)
{
    if (!guard || !guard->armed)
        return guard ? guard->state : FX_Z63_THERMAL_OK;
    const int16_t values[FX_Z63_THERMAL_SENSOR_COUNT] = {
        sample.sz, sample.main, sample.wifi, sample.cfx,
    };
    const int16_t margin = profile_margin_c[guard->profile];
    uint32_t fresh = FX_Z63_THERMAL_OK;
    uint32_t cooled = 1u;
    for (uint32_t i = 0u; i < FX_Z63_THERMAL_SENSOR_COUNT; ++i) {
        if (values[i] >= (int16_t)(sensor_critical_c[i] - margin))
            fresh = FX_Z63_THERMAL_CRITICAL;
        else if (values[i] >= (int16_t)(sensor_warn_c[i] - margin) &&
                 fresh < FX_Z63_THERMAL_WARN)
            fresh = FX_Z63_THERMAL_WARN;
        if (values[i] > (int16_t)(sensor_warn_c[i] - margin - THERMAL_HYSTERESIS_C))
            cooled = 0u;
    }
    if (fresh == FX_Z63_THERMAL_CRITICAL) {
        if (guard->state != FX_Z63_THERMAL_CRITICAL) guard->alarms += 1u;
        guard->state = FX_Z63_THERMAL_CRITICAL;
    } else if (guard->state == FX_Z63_THERMAL_CRITICAL) {
        if (cooled) guard->state = fresh;
    } else {
        guard->state = fresh;
    }
    int16_t hottest = max_sensor(sample);
    guard->last_c = hottest;
    if (guard->samples == 0u || hottest > guard->peak_c) guard->peak_c = hottest;
    guard->samples += 1u;
    return guard->state;
}

uint32_t fx_z63_thermal_guard_state(const FxZ63ThermalGuard *guard)
{
    return guard ? guard->state : FX_Z63_THERMAL_OK;
}
