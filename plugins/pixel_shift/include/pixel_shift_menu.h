#ifndef M6GA_PIXEL_SHIFT_MENU_H
#define M6GA_PIXEL_SHIFT_MENU_H

#include <stdint.h>

#define PXM_FEATURE_ID 25u
#define PXM_MENU_MERGE_UNSUPPORTED (1u << 30)

enum {
    PXM_ACTION_NONE = 0u,
    PXM_ACTION_CYCLE_SIZE = 1u,
    PXM_ACTION_CLEAR = 2u,
    PXM_ACTION_MERGE = 3u,
    PXM_ACTION_TOGGLE = 4u,
    PXM_ACTION_RESCAN = 5u
};

uint32_t pxm_pack(uint32_t group, uint32_t selected, uint32_t frames,
                  uint32_t state, uint32_t allowed, uint32_t busy,
                  uint32_t extra);
uint32_t pxm_stock(void);
int pxm_decode_action(uint32_t value, uint32_t *action, uint32_t *index);

#endif
