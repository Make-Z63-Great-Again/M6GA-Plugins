#ifndef M6GA_PIXEL_SHIFT_NATIVE_H
#define M6GA_PIXEL_SHIFT_NATIVE_H

#include "fenestra_z63_sdk.h"
#include "pixel_shift_policy.h"

typedef struct PxnView {
    const pxs_frame *frames;
    uint32_t count, group, mask, active, busy, progress, result, state, revision, can_continue, read_only;
    /* Preserve an open LIST, but neither show partial frames nor accept input. */
    uint32_t scanning;
    uint32_t stop_ready;
} PxnView;

/* Private pxshift.retouch UPDATE.value, shared with the C2.01 menu projection. */
#define Z63_PIXEL_IDLE_ACK UINT32_C(0x50584944)

/* Raw menu value, distinct from the decoded PXM_ACTION_RESCAN. */
#define PXN_CANCEL 5u
#define PXN_CONTINUE 6u

/* Increment revision when replacing the scan, even for an unchanged count.
 * Drain the pending reply before sharing the exchange with another client. */
int pxn_waiting(const FxServiceModule *api);
int pxn_step(FxSdkClient *client, const FxServiceModule *api, uint64_t menu_binding,
             const PxnView *v, uint32_t *action);

#endif
