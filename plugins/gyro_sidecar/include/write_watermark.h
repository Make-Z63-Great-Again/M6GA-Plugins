#ifndef FENESTRA_Z63_WRITE_WATERMARK_H
#define FENESTRA_Z63_WRITE_WATERMARK_H

#include <stdbool.h>
#include <stdint.h>

enum {
    FX_Z63_WM_OK = 0,
    FX_Z63_WM_STARVED,
    FX_Z63_WM_OVER_DEMAND,
    FX_Z63_WM_ERRORS,
};
typedef struct {
    uint32_t window_bytes;
    uint32_t window_ticks;
    uint32_t writes, errors;
} FxZ63WmWindow;
typedef struct {
    uint32_t window_ticks;
    uint32_t sustain_windows;
    uint32_t max_errors;
    uint32_t limit_Bps;
    uint32_t ticks_per_second;
    uint32_t headroom_pct;
    FxZ63WmWindow current;
    uint32_t window_start_tick;
    uint32_t bad_windows;
    uint32_t alarm;
} FxZ63WriteWatermark;

void fx_z63_write_watermark_sample(FxZ63WriteWatermark *wm, uint32_t tick,
                                   uint32_t bytes, bool failed);
void fx_z63_write_watermark_batch(FxZ63WriteWatermark *wm, uint32_t tick,
                                  uint32_t bytes, uint32_t writes,
                                  uint32_t errors);
void fx_z63_write_watermark_poll(FxZ63WriteWatermark *wm, uint32_t tick);
void fx_z63_write_watermark_reset(FxZ63WriteWatermark *wm, uint32_t tick);
void fx_z63_write_watermark_clear_alarm(FxZ63WriteWatermark *wm);

#endif
