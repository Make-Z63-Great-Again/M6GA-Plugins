/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
#ifndef VR_OPT_MENU_H
#define VR_OPT_MENU_H
#include <stdint.h>

/* Subset of z63.menu v1, Menu2 wire format. FXBPKG02 owns the toggle. */
enum { VR_REGISTER = 2u * 256u, VR_UPDATE, VR_ASSIST = 18u, VR_STATUS = 4u };
typedef struct {
    uint32_t size, version;
    char id[32];
    uint32_t place, control;
    int32_t order;
    uint16_t title_zh[24], title_en[24], help_zh[48], help_en[48];
    uint16_t options[4][16];
    uint32_t option_count, value, visible, enabled, reserved;
} VrRow;
typedef struct {
    uint32_t handle, value, visible, enabled, reserved;
    uint16_t options[4][16];
} VrUpdate;
_Static_assert(sizeof(VrRow) == 488u && sizeof(VrUpdate) == 148u, "z63.menu v2");

typedef enum {
    MSG_WAIT, MSG_OFF, MSG_SPORT, MSG_VIDEO, MSG_PREPARE, MSG_STILL, MSG_HOLD,
    MSG_FREE, MSG_LAST_STILL, MSG_LAST_HOLD, MSG_LAST_FREE, MSG_RESTORE,
    MSG_OCCUPIED, MSG_PAUSE, MSG_CHECK, MSG_UNSUPPORTED, MSG_ERROR,
    MSG_UNCERTAIN, MSG_SHIFT, MSG_COUNT
} VrMessage;
extern const VrRow vr_row;
void vr_update(VrUpdate *update, uint32_t handle, VrMessage message);
#endif
