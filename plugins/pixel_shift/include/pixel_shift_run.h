#ifndef PIXEL_SHIFT_RUN_H
#define PIXEL_SHIFT_RUN_H
#include "fenestra_z63_sdk.h"
#include "pixel_shift_nef.h"

/* Only a successful COMMIT response means a complete DNG is visible. */
void pxs_run_frame(uint32_t index, const pxs_nef_frame *frame);
FxResult pxs_run_begin(const pxs_nef_burst *burst);
FxResult pxs_run_send(FxSdkClient *client, const FxServiceModule *api, uint64_t binding);
FxResult pxs_run_take(const FxServiceReply *reply, uint32_t *percent, int *done);
#endif
