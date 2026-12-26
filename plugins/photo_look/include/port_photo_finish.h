/* Contract between a Fenestra Port and portable modules that work on the camera's finished photos.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * The Z6III C2.01 Port provides "camera.photo.finish" and registers the "camera.photo.log" slot
 * (N-Log photo development still requires real-camera validation; keep it optional for modules).
 * The file is the same in photolut, photofx and filmlook.
 *
 * "camera.photo.finish" version 1: a photo after development and before it is compressed (JPEG and the previews
 * stored with it). The Port owns the hook in the firmware and all addresses. While at least one module is registered
 * the camera's photo task stops there and hands the picture to the registered modules one after the other, smaller
 * `order` first, one picture at a time. A module copies rows into its own memory and back; it never sees an address
 * of the picture. With no module registered the firmware runs its own code.
 *
 * How long the camera waits for a module
 *   - It must TAKE the picture within FX_PHOTO_TAKE_MS after its turn began, and be DONE within the limit granted by
 *     REGISTER, counted from the same moment.
 *   - When either time is over the Port ends the lease and the registration, and the picture goes on to the next
 *     module: a module that hangs delays one photo, not every one. The module sees FX_STALE (READ, WRITE, DONE) or
 *     FX_STATE (TAKE) and may REGISTER again.
 *   - The same happens at once when the module stops, faults or is removed. A stopped module gets very few calls
 *     from the Core, so it cannot count on finishing a picture then.
 * What the photo looks like after that
 *   - The Port keeps no copy. Rows already written stay written, all others stay as they were: a picture that was
 *     never taken, or of which nothing was written, is unchanged; otherwise it is worked on in part.
 *   - The Port finishes a running copy before it lets the picture go: a row is never half written, and nothing is
 *     written to a picture the camera has moved on with.
 *
 * Every message has exactly the size given here and reserved fields are zero, else FX_ARGUMENT. Each module has its own
 * registration and lease. The Port does the cache maintenance around the first and the last module.
 *
 * "camera.photo.log" version 1 is a service of its own: it is another place in the firmware, a Port may have either
 * one without the other, only one module at a time can own it, and it is also used without a registration above
 * (N-Log photos without a LUT). */
#ifndef PORT_PHOTO_FINISH_H
#define PORT_PHOTO_FINISH_H
#include <stdint.h>

#define FX_PHOTO_FINISH_BINDING "camera.photo.finish"
#define FX_PHOTO_FINISH_VERSION 1u
#define FX_PHOTO_TAKE_MS 2000u
#define FX_PHOTO_LIMIT_MIN_MS 1000u
#define FX_PHOTO_LIMIT_MAX_MS 30000u
#define FX_PHOTO_ROWS_MAX 256u           /* rows in one READ or WRITE */

enum {
    /* FxPhotoRegister. reply.value[0]: the limit in ms. Again while registered: new values from the next picture on.
     * FX_BUDGET: no place left; FX_BUSY: a picture is with this module, or the hook is being changed: try again;
     * FX_STALE: the hook place in the firmware holds something else. After an error nothing is registered, except
     * after FX_BUSY, which changes nothing. */
    FX_PHOTO_REGISTER = 1,
    /* no data. FX_OK also when not registered. A picture that is waiting for this module goes on, as after DONE. */
    FX_PHOTO_UNREGISTER = 2,
    /* no data. Never waits. FX_OK: reply is an FxPhotoPicture; FX_EMPTY: nothing new; FX_STATE: not registered.
     * While a lease is open the same picture is returned again. */
    FX_PHOTO_TAKE = 3,
    /* FxPhotoRows: from the picture to the module's memory, and back. All rows are copied or none.
     * FX_STALE: the lease has ended; FX_BOUNDS: rows outside the picture, or memory that is not the module's own
     * (READ: writable); FX_ARGUMENT: rows 0 or above FX_PHOTO_ROWS_MAX, every 0, stride below width, no plane. */
    FX_PHOTO_READ = 4,
    FX_PHOTO_WRITE = 5,
    /* FxPhotoDone: the picture goes on. FX_STALE: the lease had already ended. */
    FX_PHOTO_DONE = 6
};

/* FxPhotoRegister.order: what works on colour as the camera made it comes first, what belongs to the film last */
#define FX_PHOTO_ORDER_LUT  100u
#define FX_PHOTO_ORDER_LENS 200u
#define FX_PHOTO_ORDER_FILM 300u
typedef struct {
    uint32_t order;                      /* equal orders: the module registered first */
    uint32_t limit_ms;                   /* wanted; the Port brings it into LIMIT_MIN..LIMIT_MAX and may grant less */
    uint32_t reserved[2];
} FxPhotoRegister;

/* FxPhotoPicture.flags */
#define FX_PHOTO_LOG     1u              /* developed as N-Log by "camera.photo.log" */
#define FX_PHOTO_CHANGED 2u              /* an earlier module changed it */
/* FxPhotoPicture.refused: the Port cannot offer this picture */
enum { FX_PHOTO_FORMAT = 1, FX_PHOTO_SIZE = 2, FX_PHOTO_MEMORY = 3,
       FX_PHOTO_BURST = 4 /* one of a fast series: the camera must not wait for each of them */ };
/* FxPhotoPicture.posture: how the camera is held when the picture is finished */
enum { FX_PHOTO_LEVEL = 0, FX_PHOTO_TURN_LEFT = 1 /* upright after a quarter turn counter-clockwise */,
       FX_PHOTO_TURN_RIGHT = 2, FX_PHOTO_UPSIDE_DOWN = 3, FX_PHOTO_POSTURE_UNKNOWN = 255 };
typedef struct {
    uint32_t lease;                      /* for READ, WRITE, DONE; 0 when refused: only a report, the camera did not
                                          * wait. The last such report is kept until it is taken or a picture comes */
    uint32_t sequence;                   /* counts pictures since power-on; a gap: some passed without this module */
    uint32_t step;                       /* which of the pipeline's last steps made it; only for logs */
    uint32_t flags, refused, posture;
    uint32_t format;                     /* the firmware's number; 0: 8 bit full range BT.601 4:2:2, the only one
                                          * offered. One luma plane and one plane of chroma pairs */
    uint32_t width, height;              /* the usable part without black borders; width even; bytes per row = width
                                          * in both planes; 0 when unknown */
    uint32_t reserved[3];
} FxPhotoPicture;

typedef struct {
    uint32_t lease;
    uint32_t first, rows, every;         /* picture rows first, first + every, ...: `rows` of them; every 1 = all */
    uint32_t stride;                     /* bytes from row to row in the module's buffers, at least width */
    uint32_t reserved;
    uint64_t y, c;                       /* addresses in the module's own memory; 0 leaves that plane out */
} FxPhotoRows;

typedef struct {
    uint32_t lease;
    uint32_t changed;                    /* 0 or 1: 1 sets FX_PHOTO_CHANGED for the modules that follow */
} FxPhotoDone;

/* ---- */
#define FX_PHOTO_LOG_BINDING "camera.photo.log"
#define FX_PHOTO_LOG_VERSION 1u
/* FxPhotoLog. on 1: from the next photo on, photos whose tone mode is the ordinary SDR one are developed with the
 * camera's own N-Log set (curve, colour and level tables) and carry FX_PHOTO_LOG. HLG photos, live view, video and the
 * raw data are not touched. on 0: back to the camera's own way; FX_OK also when it was off. The Port does this
 * itself when the module stops, faults or is removed. FX_BUSY: another module owns it; FX_STALE: the place in the
 * firmware holds something else. */
enum { FX_PHOTO_LOG_SET = 1 };
typedef struct { uint32_t on, reserved; } FxPhotoLog;

_Static_assert(sizeof(FxPhotoRegister) == 16u, "camera.photo.finish v1");
_Static_assert(sizeof(FxPhotoPicture) == 48u, "camera.photo.finish v1");
_Static_assert(sizeof(FxPhotoRows) == 40u, "camera.photo.finish v1");
_Static_assert(sizeof(FxPhotoDone) == 8u, "camera.photo.finish v1");
_Static_assert(sizeof(FxPhotoLog) == 8u, "camera.photo.log v1");
#endif
