#ifndef FX_Z63_PORT_CAMERA_EVENTS_H
#define FX_Z63_PORT_CAMERA_EVENTS_H
#include <stdint.h>

#define FX_Z63_EVENTS_BINDING "camera.events"
#define FX_Z63_EVENTS_VERSION 1u

/* SNAPSHOT, NEXT and DISPLAY_GET take no payload. SETTING_GET passes one u32 DSID key
 * as its 4-byte payload and returns a 4-byte value. Key 0 or keys >= 0x10000000 return
 * FX_ARGUMENT. An unknown or invalid DSID reads as 0, matching the stock getter.
 * SETTING_FILTER (optional, command 4) takes u32 count (0..32) plus count u32 keys in
 * q->data (4 + 4*count bytes); only SETTING events for those keys are delivered, while
 * non-SETTING events still reach every reader. count=0 clears the filter. Applying a
 * filter drops this reader's queued events and resumes from the next event. Readers
 * that never call SETTING_FILTER receive every event exactly as before. */
enum {
    FX_Z63_EVENTS_SNAPSHOT, FX_Z63_EVENTS_NEXT,
    FX_Z63_EVENTS_SETTING_GET, FX_Z63_EVENTS_DISPLAY_GET,
    FX_Z63_EVENTS_SETTING_FILTER
};
enum {
    FX_Z63_EV_PREPARE = 1, FX_Z63_EV_WRITER_OPEN, FX_Z63_EV_ACTIVE,
    FX_Z63_EV_REJECT, FX_Z63_EV_DRAIN, FX_Z63_EV_ABORT, FX_Z63_EV_IDLE,
    FX_Z63_EV_SETTING, FX_Z63_EV_FILE_CREATE, FX_Z63_EV_SPLIT,
    FX_Z63_EV_PHOTO_PASS, FX_Z63_EV_MEDIA, FX_Z63_EV_VIEW, FX_Z63_EV_SWITCH,
    FX_Z63_EV_FILE_OPEN, FX_Z63_EV_FILE_CLOSE, FX_Z63_EV_FILE_WRITE,
    FX_Z63_EV_SHUTTER_KEY, FX_Z63_EV_PHOTO_REQ, FX_Z63_EV_PRECAP, FX_Z63_EV_OUTPUT,
    FX_Z63_EV_OSD = 22, FX_Z63_EV_GESTURE, FX_Z63_EV_LENS_OP
};
/* OSD: published after the stock OSD enable or disable function returns.
 * key = OSD ready byte (1 enabled, 0 cleared), value = 0.
 * GESTURE: key = (x & 0xffff) | ((y & 0xffff) << 16) for contact 1 in TP coordinates,
 * value = bits 0..7 active (0..2), bits 8..15 gesture code (0..11), bits 16..23 direction code.
 * LENS_OP: key = raw lens command dispatcher op (0..0x16), value = first u32 of payload
 * (0 when payload is NULL or unreadable). Payload layouts differ by op and are not decoded. */
typedef struct {
    uint32_t view, evf_selected, osd_ready, disp_state;
} FxZ63CameraDisplay;
enum { FX_Z63_TAKE_IDLE, FX_Z63_TAKE_PREPARE, FX_Z63_TAKE_ACTIVE, FX_Z63_TAKE_FINISHING };
enum { FX_Z63_MEDIA_LOST = 1u, FX_Z63_MEDIA_FORMAT_BUSY = 2u,
       FX_Z63_MEDIA_HOLD_FILES = 4u, FX_Z63_MEDIA_HOLD_SETTINGS = 8u };
enum { FX_Z63_VIEW_UNKNOWN, FX_Z63_VIEW_PHOTO, FX_Z63_VIEW_VIDEO };

typedef struct {
    uint64_t sequence;
    uint32_t session, phase, media_flags, capacity;
    uint32_t view, kinds_mask; /* Bit (1u << kind). */
} FxZ63CameraSnapshot;

typedef struct {
    uint64_t sequence;
    uint32_t kind, session, key, value;
} FxZ63CameraEvent;

_Static_assert(sizeof(FxZ63CameraSnapshot) == 32u, "camera.events snapshot v1");
_Static_assert(sizeof(FxZ63CameraEvent) == 24u, "camera.events event v1");
_Static_assert(sizeof(FxZ63CameraDisplay) == 16u, "camera.events display v1");
#endif
