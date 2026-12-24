/* "camera.photo.wav_shutter" version 2: a sound of the user's in place of the camera's own shutter sound.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * A proposal that extends version 1 of the Fenestra Z63 SDK (FX_Z63_WAV_SHUTTER_BINDING). The operation numbers and
 * FxZ63WavPublish stay; new are the play mode, a longer status, and that no CONFIGURE is needed: the plugin has its
 * own menu, so the Port adds no row to the camera's sound menu for a binding opened as version 2.
 *
 * The Port copies the samples during PUBLISH and owns the places in the firmware where the shutter sound is asked for
 * and handed to the sound output. The camera plays its sound in two pieces, one when the shutter opens and one about
 * 50 ms later; a burst asks for one piece per frame. After CLEAR, and when the plugin stops, faults or closes the
 * binding, the camera's own sound is back. A request the Port does not recognise is always left to the camera.
 *
 * All messages are little endian; `module_address` lies inside the calling module; reserved fields are zero. */
#ifndef PORT_WAV_SHUTTER_H
#define PORT_WAV_SHUTTER_H
#include <stdint.h>
#include "fenestra_z63_sdk.h"
#define WAVS_VERSION 2u
/* FxZ63WavPublish.reserved is the play mode in version 2 (`preset` is 1). Replies: FX_OK; FX_ARGUMENT, a format or mode
   this Port does not play; FX_BUDGET, no memory for the samples; FX_STATE, not installed, see WavsStatus.reason */
enum {
    WAVS_AFTER_GAP = 0u,         /* the first piece is silent, the whole sound starts with the second */
    WAVS_AT_ONCE,                /* the whole sound starts with the first piece */
    WAVS_STOCK_LENGTH            /* each piece is replaced by the same length of the sound */
};
/* In the first two modes a new frame of a burst cuts the sound that is still playing and starts it again; the last
   one plays to its end. */
enum { WAVS_READY = 0u, WAVS_TAKEN, WAVS_FAILED };
typedef struct {                 /* reply of FX_Z63_WAV_OP_QUERY */
    FxZ63WavStatus v1;           /* as in version 1; `configured` is always 1 */
    uint32_t reason;             /* WAVS_READY.. */
    uint32_t play;
    uint32_t requests;           /* shutter sounds the camera asked for while a sound was active */
    uint32_t replaced;           /* pieces replaced */
    uint32_t left;               /* pieces left to the camera although a sound was active */
    uint32_t reserved;
} WavsStatus;
_Static_assert(sizeof(WavsStatus) == 40u, "camera.photo.wav_shutter v2");
#endif
