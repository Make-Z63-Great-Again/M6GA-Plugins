/* "camera.stabilizer.guide" version 1: what a Port must offer for the handheld guide.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * No Port has this service yet. A plugin opens it by name and calls it like any other named service: one copied
 * request, one copied reply, the operation number as the call's sub-operation, its length argument 0.
 *
 * SAFETY RULE. The Port never forwards packets, packet numbers, addresses or raw values to the stabiliser chip on
 * behalf of a plugin, and no operation that takes any of these may be added to this service. A plugin can only ask
 * for the named settings below; which bytes that means, and that they are right for this camera, is the Port's
 * knowledge. The Port itself uses two chip requests only, "read running memory" and "write running memory", within
 * the parameter areas it knows. The chip's other requests (they can reset it or write its flash) must not be
 * reachable through this service. Nothing here writes any flash.
 *
 * What the Port does on its own, because it must happen at once or inside the firmware: it watches exposure
 * commands and the chip's motion reports, changes exposure commands, leaves out screen-off steps, paints the
 * overlay into every new screen buffer before it is shown, and keeps the chip's parameters set.
 * What the plugin does: everything that may come 100 ms late: which settings, what the motion means, where the dot
 * is and how it looks, files, menu, texts.
 *
 * One plugin at a time: a second open gets FX_BUSY.
 * Every request: unknown operation, wrong size, unknown bit or a reserved field that is not 0: FX_ARGUMENT, and
 * nothing is changed. Before the camera is ready, or with the feature switched off in the Port: FX_CAPABILITY.
 *
 * When the module stops, faults or closes the binding, the Port acts as for CONFIGURE with settings 0, whether or
 * not the plugin asked for it: chip first, then the firmware, the overlay gone. A module that is only late changes
 * nothing: settings and overlay stay as they were last set.
 */
#ifndef PORT_STABILIZER_GUIDE_H
#define PORT_STABILIZER_GUIDE_H
#include <stdint.h>

#define SG_SERVICE "camera.stabilizer.guide"
#define SG_VERSION 1u

enum {
    SG_STATUS = 0u,        /* no data -> SgStatus */
    SG_CONFIGURE = 1u,     /* SgConfigure -> nothing */
    SG_NEXT = 2u,          /* SgNext -> SgEvents */
    SG_OVERLAY = 3u,       /* SgOverlay -> nothing */
    SG_READ = 4u           /* SgRead -> up to SG_READ_MAX bytes, value[0] = size of the area */
};

/* ---- CONFIGURE ----
 * The whole wanted state in one word; 0 is the state after power-on. The call checks the request and answers at
 * once; the Port then does the work on a task of its own (the chip can take seconds) and SG_STATUS tells when it is
 * done. While it works: FX_BUSY. FX_STATE: SG_HOLD_CENTER asked for although the parameters were not read yet.
 * The chip is not written during an exposure and not until 300 ms after its end.
 * A part that cannot be set is left as the camera had it; the others are set. `active` and `reason` tell.
 * The same settings again mean "look again": what the chip has lost is set again, and a keeper that had given up
 * starts anew. */
enum {
    SG_ENABLE = 1u << 0,             /* events and overlay. Needed by all others. */
    SG_SCREEN_PIXEL_SHIFT = 1u << 1, /* the rear screen stays on during a pixel-shift burst */
    SG_SCREEN_EXPOSURE = 1u << 2,    /* ... and during a long exposure */
    SG_PARAMETERS = 1u << 3,         /* when newly set: the chip's parameter block is read once, checked, and kept
                                        for restoring and for SG_AREA_PARAMETERS. Nothing is written. */
    SG_HOLD_CENTER = 1u << 4,        /* the chip does not pull the sensor back to the centre during an exposure;
                                        exposures of the Sport kind go out as Normal. The Port keeps this set when
                                        the chip loads its own values again. Needs SG_PARAMETERS done before. */
    SG_SLOW_DRIFT = 1u << 5,         /* the Port's second, tested set for the chip's drift filter. Needs HOLD. The
                                        numbers belong together and are therefore not single settings. */
    SG_STEADY_PIXEL_SHIFT = 1u << 6, /* pixel-shift frames are stabilised as well. Needs HOLD. */
    SG_SETTINGS = 0x7fu
};
typedef struct { uint32_t settings, reserved; } SgConfigure;

/* ---- STATUS ---- */
enum {
    SG_OFF = 0u,           /* nothing changed in the camera */
    SG_CHANGING = 1u,
    SG_ON = 2u,            /* `active` tells what is on; `reason` why something is missing */
    SG_STUCK = 3u          /* something could not be put back; settings 0 tries again */
};
enum {
    SG_FINE = 0u,
    SG_WHY_FIRMWARE = 1u,  /* the firmware code is not the one this Port knows. Nothing was changed. */
    SG_WHY_LEFTOVER = 2u,  /* changes of an earlier run are still in memory: battery out */
    SG_WHY_IN_USE = 3u,    /* another tool holds a place this one needs. Nothing was changed. */
    SG_WHY_HOOKS = 4u,     /* the firmware could not be changed; what was changed is put back */
    SG_WHY_SILENT = 5u,    /* the chip did not answer. The rest is on. */
    SG_WHY_UNKNOWN = 6u,   /* the chip holds other values than known: not touched. The rest is on. */
    SG_WHY_WRITE = 7u,     /* a chip value did not read back; the chip's own values are back. The rest is on. */
    SG_WHY_RESTORE = 8u    /* with SG_STUCK: battery out */
};
typedef struct {
    uint32_t state, settings, active;    /* settings: last accepted; active: bits really in effect now */
    uint32_t reason;
    int32_t detail;                      /* the Port's own number for the log; no meaning promised */
    uint32_t tick_hz;                    /* unit of SgEvent.ticks */
    uint32_t layer_width, layer_height;  /* the screen layer the overlay is painted on, pixels */
    uint32_t parameter_bytes, recorder_bytes;    /* sizes for SG_READ; 0: not there */
    /* counted since ENABLE was last set */
    uint32_t exposures, reports, events_lost;
    uint32_t sport_as_normal, shift_as_normal;           /* exposure commands changed */
    uint32_t shift_screen_kept, exposure_screen_kept;    /* screen-off steps left out */
    uint32_t draws, draws_refused;
    uint32_t keeper_checks, keeper_held, keeper_lost, keeper_restored, keeper_failed, keeper_guards;
    uint32_t reserved[3];
} SgStatus;

/* ---- NEXT ----
 * Takes up to SG_EVENTS_MAX events from the Port's queue, oldest first. With none there the Port waits up to
 * wait_ms (0..50) for one, on the module's own worker, never in a hook. FX_OK with count 0 when none came: not
 * FX_EMPTY, so that the worker does not fall into its idle interval during a burst. FX_STATE without ENABLE.
 * The queue holds at least 256 events, about 8 s of reports; when it is full the oldest go and `lost` counts them.
 * Events carry the time at which they happened, so a late plugin gets the same result as a prompt one. */
#define SG_WAIT_MAX 50u
#define SG_EVENTS_MAX 23u
enum {
    SG_EV_EXPOSURE = 1u,   /* an exposure command went to the chip. A long exposure has a second one at its end. */
    SG_EV_REPORT = 2u,     /* a motion report of the chip, 24-30 a second in live view. Queued: the first one after
                              each exposure command; all within 1 s after one; all between BLANK and SHOW. */
    SG_EV_BLANK = 3u,      /* the firmware asked for a dark screen for an exposure (left out: SG_F_KEPT) */
    SG_EV_SHOW = 4u        /* ... and for the picture again */
};
enum {
    SG_F_PIXEL_SHIFT = 1u << 0,   /* pixel-shift shooting is set in the camera */
    SG_F_STEADY = 1u << 1,        /* SG_STEADY_PIXEL_SHIFT is in effect */
    SG_F_KEPT = 1u << 2
};
typedef struct {
    uint64_t ticks;
    uint16_t kind, flags;
    uint32_t exposure_us;         /* EXPOSURE: the commanded time, 0 if not known; else 0 */
    int16_t motion[3];            /* REPORT: turn rate left-right, up-down, rotation, in the chip's own unit */
    int16_t position[3];          /* REPORT: where the sensor is; on the Z6III about 95 units are one pixel */
    uint32_t reserved;
} SgEvent;
typedef struct { uint32_t wait_ms, reserved; } SgNext;
typedef struct { uint32_t count, lost, reserved[2]; SgEvent event[SG_EVENTS_MAX]; } SgEvents;   /* lost: since the last NEXT */

/* ---- OVERLAY ----
 * One area of the live-view screen layer, described by filled boxes. The Port keeps the copy and paints it into
 * every new buffer of the layer before that buffer is shown, and into the shown buffer when the copy changes (only
 * the pixels that differ, so nothing flickers). It may be sent before ENABLE; it is painted while ENABLE is active.
 * count 0: no overlay.
 * Painting: the whole area becomes transparent, then the boxes in order. Two neighbouring pixels (even x, x + 1)
 * share u and v; the box painted last decides. Colours are 8-bit video range Y, U, V.
 * The Port paints only while motion reports arrive (live view or shooting), only on a layer of the size told in
 * SgStatus, and never over a menu or playback.
 * FX_BOUNDS: area outside the layer, x or width odd, width or height over 256, a box empty or outside the area. */
#define SG_BOXES_MAX 48u
typedef struct { uint16_t x, y, width, height; uint8_t luma, u, v, alpha; } SgBox;   /* x, y from the area's corner */
typedef struct { uint32_t count; uint16_t x, y, width, height; uint32_t reserved; SgBox box[SG_BOXES_MAX]; } SgOverlay;

/* ---- READ ----
 * Read-only copies for files on the card. FX_CAPABILITY: the area does not exist; FX_BOUNDS: beyond its end. */
#define SG_READ_MAX 704u
enum {
    SG_AREA_PARAMETERS = 0u,   /* the chip's parameter block as it was read, before any change */
    SG_AREA_RECORDER = 1u      /* optional: what the Port noted about chip and keeper, with its own header. On the
                                  Z6III: the bytes the native version's GUIDEn.DAT has from offset 6656. */
};
typedef struct { uint32_t area, offset, bytes, reserved; } SgRead;

_Static_assert(sizeof(SgConfigure) == 8u && sizeof(SgNext) == 8u && sizeof(SgRead) == 16u, "small requests");
_Static_assert(sizeof(SgStatus) == 112u, "status");
_Static_assert(sizeof(SgEvent) == 32u && sizeof(SgEvents) == 752u, "events");
_Static_assert(sizeof(SgBox) == 12u && sizeof(SgOverlay) == 592u, "overlay");
#endif
