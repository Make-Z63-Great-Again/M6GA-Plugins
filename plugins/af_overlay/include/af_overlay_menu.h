#ifndef M6GA_AF_OVERLAY_MENU_H
#define M6GA_AF_OVERLAY_MENU_H

#include <stdint.h>

typedef struct {
    uint32_t setting_af_area_key, setting_subject_key;
    uint32_t stock_page_id, option_page_id;
    uint32_t row_text_base, menu_row_id;
} AfOverlayMenuPlan;

_Static_assert(sizeof(AfOverlayMenuPlan) == 24u, "AF menu plan size");

void af_overlay_menu_plan(AfOverlayMenuPlan *out);
int af_overlay_menu_stock_valid(uint32_t stock_count,
                                const uint32_t row_ids[7],
                                uint32_t first_event);

#endif
