/* "camera.exposure.highlight" version 1: a wider fine-tuning of the camera's highlight-weighted metering.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * Cameras have a menu item that shifts this metering by up to 1 EV. The Port adds an extra amount to the copy of
 * that value which the metering works with. The camera's saved setting is never changed, and matrix, centre and spot
 * metering are left alone. With 0, and when the plugin stops, faults or closes the binding, the camera meters as
 * its own menu says. Nothing happens in a mode in which the camera does not set the exposure by its metering.
 *
 * Amounts are sixths of an EV with the sign of the camera's menu item. All messages are little endian, without
 * pointers; reserved fields are zero. */
#ifndef PORT_HIGHLIGHT_METERING_H
#define PORT_HIGHLIGHT_METERING_H
#include <stdint.h>
#define HIGHLIGHT_NAME "camera.exposure.highlight"
#define HIGHLIGHT_VERSION 1u
enum {
    HIGHLIGHT_STATUS = 1u,          /* no data. Reply: HighlightStatus */
    HIGHLIGHT_SET                   /* HighlightSet. Reply: HighlightStatus with the new state.
                                       FX_ARGUMENT: outside -extra_max..extra_max; FX_STATE: not installed, see `reason` */
};
enum { HIGHLIGHT_READY = 0u,
       HIGHLIGHT_TAKEN,             /* the place holds neither the camera's instruction nor the Port's */
       HIGHLIGHT_FAILED };
enum { HIGHLIGHT_NO = 0u, HIGHLIGHT_YES, HIGHLIGHT_UNKNOWN };
typedef struct { int32_t extra; uint32_t reserved; } HighlightSet;
typedef struct {
    int32_t extra;                  /* as set; 0: the camera's own metering */
    int32_t extra_max;              /* the largest amount, up and down */
    int32_t total_max;              /* the camera's value and `extra` together are held within this */
    int32_t camera;                 /* the camera's own value, as the metering got it last; 0 while updates is 0 */
    int32_t total;                  /* what the metering works with since then */
    uint32_t updates;               /* how often the metering took the value; does not count on while it rests */
    uint32_t photo, video;          /* is highlight-weighted metering selected? HIGHLIGHT_NO, _YES, _UNKNOWN */
    uint32_t reason;                /* HIGHLIGHT_READY.. */
    uint32_t reserved;
} HighlightStatus;
_Static_assert(sizeof(HighlightSet) == 8u && sizeof(HighlightStatus) == 40u, "camera.exposure.highlight v1");
#endif
