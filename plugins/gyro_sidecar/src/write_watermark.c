#include "write_watermark.h"

static void wm_close_window(FxZ63WriteWatermark *wm)
{
    uint32_t verdict = FX_Z63_WM_OK;
    uint64_t demand_Bps = (uint64_t)wm->current.window_bytes * wm->ticks_per_second;
    uint64_t limit_Bps = (uint64_t)wm->limit_Bps * wm->current.window_ticks;
    uint64_t headroom = limit_Bps + (limit_Bps * wm->headroom_pct) / 100u;
    if (wm->current.writes == 0u)
        verdict = FX_Z63_WM_STARVED;
    else if (wm->current.errors > wm->max_errors)
        verdict = FX_Z63_WM_ERRORS;
    else if (demand_Bps > headroom)
        verdict = FX_Z63_WM_OVER_DEMAND;
    if (verdict == FX_Z63_WM_OK)
        wm->bad_windows = 0u;
    else if (++wm->bad_windows >= wm->sustain_windows)
        wm->alarm = verdict;
    wm->current.window_bytes = 0u;
    wm->current.window_ticks = 0u;
    wm->current.writes = 0u;
    wm->current.errors = 0u;
}

static void wm_advance(FxZ63WriteWatermark *wm, uint32_t tick)
{
    if (!wm->window_ticks) return;
    uint32_t elapsed = tick - wm->window_start_tick;
    while (elapsed >= wm->window_ticks) {
        wm->current.window_ticks = wm->window_ticks;
        wm_close_window(wm);
        wm->window_start_tick += wm->window_ticks;
        elapsed -= wm->window_ticks;
    }
    wm->current.window_ticks = elapsed;
}

void fx_z63_write_watermark_sample(FxZ63WriteWatermark *wm, uint32_t tick,
                                   uint32_t bytes, bool failed)
{
    if (!wm) return;
    wm_advance(wm, tick);
    wm->current.window_bytes += bytes;
    wm->current.writes += 1u;
    if (failed) wm->current.errors += 1u;
}

void fx_z63_write_watermark_batch(FxZ63WriteWatermark *wm, uint32_t tick,
                                  uint32_t bytes, uint32_t writes,
                                  uint32_t errors)
{
    if (!wm) return;
    wm_advance(wm, tick);
    wm->current.window_bytes += bytes;
    wm->current.writes += writes;
    wm->current.errors += errors;
}

void fx_z63_write_watermark_poll(FxZ63WriteWatermark *wm, uint32_t tick)
{
    if (!wm) return;
    wm_advance(wm, tick);
}

void fx_z63_write_watermark_reset(FxZ63WriteWatermark *wm, uint32_t tick)
{
    if (!wm) return;
    wm->current.window_bytes = 0u;
    wm->current.window_ticks = 0u;
    wm->current.writes = 0u;
    wm->current.errors = 0u;
    wm->window_start_tick = tick;
    wm->bad_windows = 0u;
}

void fx_z63_write_watermark_clear_alarm(FxZ63WriteWatermark *wm)
{
    if (!wm) return;
    wm->alarm = FX_Z63_WM_OK;
}
