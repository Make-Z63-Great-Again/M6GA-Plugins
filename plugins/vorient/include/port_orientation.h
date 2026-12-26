/* "camera.video.orientation" version 1: the direction written into the header of each new movie.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * Each movie writer samples its direction at recording start. Later SET requests affect new recordings only.
 * The Port changes only the track display matrix (ISO/IEC 14496-12, QuickTime). Missing or OFF samples keep the
 * camera's matrix. Stopping, faulting or closing the writer lease discards the samples.
 *
 * Sharing model (ABI-compatible with v1): multiple clients may ATTACH concurrently.
 * ORIENTATION_STATUS is read-only and lock-free for every attached client (never returns FX_BUSY).
 * ORIENTATION_SET is exclusive to the first client that acquires the writer lease; other attached
 * clients receive FX_BUSY until the writer calls DETACH, triggers PANIC, or the service stops,
 * which releases the writer lease and restores ORIENTATION_OFF.
 *
 * All messages are little endian, without pointers; reserved fields are zero. */
#ifndef PORT_ORIENTATION_H
#define PORT_ORIENTATION_H
#include <stdint.h>
#define ORIENTATION_NAME "camera.video.orientation"
#define ORIENTATION_VERSION 1u
enum {
    ORIENTATION_STATUS = 1u,        /* no data. Reply: OrientationStatus */
    ORIENTATION_SET                 /* OrientationSet. Reply: OrientationStatus with the new state.
                                       FX_ARGUMENT: unknown direction; FX_STATE: not installed, see `reason` */
};
enum { ORIENTATION_OFF = 0u, ORIENTATION_CW90, ORIENTATION_CCW90, ORIENTATION_180,
       ORIENTATION_AUTO };          /* use the posture sampled at recording start */
enum { ORIENTATION_READY = 0u,      /* installed, or can be when a direction is set */
       ORIENTATION_TAKEN,           /* the place holds neither the camera's instruction nor the Port's */
       ORIENTATION_FAILED };
enum { POSTURE_LEVEL = 0u,          /* needs no turn */
       POSTURE_NEEDS_CCW90, POSTURE_NEEDS_CW90, POSTURE_UPSIDE_DOWN, POSTURE_UNKNOWN };
typedef struct { uint32_t direction, reserved; } OrientationSet;
typedef struct {
    uint32_t direction, reason;     /* ORIENTATION_..., ORIENTATION_READY.. */
    uint32_t posture;               /* how the camera is held now, POSTURE_... */
    uint32_t reserved;
} OrientationStatus;
_Static_assert(sizeof(OrientationSet) == 8u && sizeof(OrientationStatus) == 16u, "camera.video.orientation v1");
#endif
