#ifndef FENESTRA_Z63_THERMAL_GUARD_H
#define FENESTRA_Z63_THERMAL_GUARD_H

#include <stdint.h>

/* Plugin-owned advisory thermal policy for C2.01 recordings. The Port
 * supplies raw SZ/MAIN/WiFi/CFX readings only. */

enum {
    FX_Z63_THERMAL_OK = 0,
    FX_Z63_THERMAL_WARN = 1,
    FX_Z63_THERMAL_CRITICAL = 2,
};
enum {
    FX_Z63_THERMAL_PROFILE_NRAW = 0,
    FX_Z63_THERMAL_PROFILE_PRORES_HQ,
    FX_Z63_THERMAL_PROFILE_PRORES_422,
    FX_Z63_THERMAL_PROFILE_OPEN_GATE,
    FX_Z63_THERMAL_PROFILE_COUNT,
};
enum {
    FX_Z63_THERMAL_SENSOR_SZ = 0,
    FX_Z63_THERMAL_SENSOR_MAIN,
    FX_Z63_THERMAL_SENSOR_WIFI,
    FX_Z63_THERMAL_SENSOR_CFX,
    FX_Z63_THERMAL_SENSOR_COUNT,
};
typedef struct {
    int16_t sz, main, wifi, cfx;
} FxZ63ThermalSample;
typedef struct {
    uint32_t armed;
    uint32_t profile;
    uint32_t state;
    uint32_t samples;
    uint32_t alarms;
    int16_t peak_c;
    int16_t last_c;
} FxZ63ThermalGuard;

int fx_z63_thermal_guard_limits(uint32_t profile, uint32_t sensor,
                                int16_t *warn_c, int16_t *critical_c);
void fx_z63_thermal_guard_arm(FxZ63ThermalGuard *guard, uint32_t profile);
void fx_z63_thermal_guard_disarm(FxZ63ThermalGuard *guard);
uint32_t fx_z63_thermal_guard_sample(FxZ63ThermalGuard *guard,
                                     FxZ63ThermalSample sample);
uint32_t fx_z63_thermal_guard_state(const FxZ63ThermalGuard *guard);

#endif
