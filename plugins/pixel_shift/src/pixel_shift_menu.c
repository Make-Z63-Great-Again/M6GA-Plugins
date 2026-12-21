#include "pixel_shift_menu.h"
#include "pixel_shift_policy.h"

uint32_t pxm_pack(uint32_t group, uint32_t selected, uint32_t frames,
                  uint32_t state, uint32_t allowed, uint32_t busy,
                  uint32_t extra)
{
    return (group & 0xffu) | ((selected & 0xffu) << 8) |
           ((frames & 0xffu) << 16) | ((state & 0xfu) << 24) |
           ((allowed & 1u) << 28) | ((busy & 1u) << 29) | extra;
}

uint32_t pxm_stock(void)
{
    return pxm_pack(PXS_GROUP_DEFAULT, 0u, 0u, PXS_MERGE_IDLE,
                    0u, 0u, 0u);
}

int pxm_decode_action(uint32_t value, uint32_t *action, uint32_t *index)
{
    if (!action || !index)
        return 0;
    *action = PXM_ACTION_NONE;
    *index = UINT32_MAX;
    if (value == PXM_ACTION_CYCLE_SIZE ||
        value == PXM_ACTION_CLEAR || value == PXM_ACTION_MERGE) {
        *action = value;
        return 1;
    }
    if (value == 4u) {
        *action = PXM_ACTION_RESCAN;
        return 1;
    }
    if (value >= 16u && value < 16u + PXS_MAX_FRAMES) {
        *action = PXM_ACTION_TOGGLE;
        *index = value - 16u;
        return 1;
    }
    return 0;
}
