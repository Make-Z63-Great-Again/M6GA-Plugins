/* An addition to camera.display.scene v1 (fenestra_scene_sdk.h): where the live picture is on the screen.
 *
 * A Port that has it sets FX_SCENE_CAP_VIEW in FxSceneInfo.capabilities. Such a Port draws a global scene over live
 * view only. The scene covers the whole screen layer, of which the picture may be a part (16:9 leaves bars), so ask
 * for the view first and submit in the layer's own pixels.
 *
 * A scene belongs to the picture area it was submitted for: when the area changes, the scene is not drawn until the
 * next submission. Ask again a few times a second and submit when the area differs.
 *
 * Ports may host multiple concurrent client bindings (see FxSceneInfo.contexts) composited in fixed slot order; each
 * client owns its own command list, hide/detach lifecycle, and per-binding status. */
#ifndef FENESTRA_PORT_SCENE_VIEW_H
#define FENESTRA_PORT_SCENE_VIEW_H
#include "fenestra_scene_sdk.h"

enum { FX_SCENE_CAP_VIEW = 1u << 16 };
enum { FX_SCENE_VIEW = 0x100u };                /* no data; answers FxSceneView */
enum { FX_SCENE_VIEW_LIVE = 1u };               /* flags: live view is on the screen now; else the area is 0 */
typedef struct {
    uint32_t abi, bytes, flags;
    uint16_t width, height;                     /* the layer */
    uint16_t x, y, w, h;                        /* the live picture in it */
    /* What the drawing did and cost, since the binding was opened. Times are of one buffer. */
    uint32_t draws, refused, missed, last_us, max_us;
} FxSceneView;
_Static_assert(sizeof(FxSceneView) == 44u, "scene view ABI");

static inline FxResult fx_sdk_scene_view(FxSdkClient *c, const FxServiceModule *a, uint64_t binding)
{
    return fx_sdk_platform(c, a, FX_BIND_CALL, binding, FX_SCENE_VIEW, 0u, 0, 0u);
}
static inline FxResult fx_sdk_scene_take_view(const FxServiceReply *reply, FxSceneView *out)
{
    if (!reply || !out) return FX_ARGUMENT;
    if (reply->result != FX_OK) return (FxResult)reply->result;
    if (reply->bytes != sizeof *out) return FX_INTEGRITY;
    for (uint32_t i = 0u; i < sizeof *out; ++i) ((uint8_t *)out)[i] = reply->data[i];
    return out->abi == FX_SCENE_ABI && out->bytes == sizeof *out ? FX_OK : FX_INTEGRITY;
}
#endif
