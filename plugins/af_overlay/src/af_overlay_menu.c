#include "af_overlay_menu.h"

#if defined(FX_FREESTANDING)
#include "fenestra_memory.h"
#else
#include <string.h>
#endif

void af_overlay_menu_plan(AfOverlayMenuPlan *out)
{
    if (!out)
        return;
    memset(out, 0, sizeof(*out));
    out->setting_af_area_key = 0x0600056Du;
    out->setting_subject_key = 0x0600058Du;
    out->stock_page_id = 0x92u;
    /* Avoid Z63_PAGE_CAT_* range [0x7010..0x7019] (0x7011 collides with Z63_PAGE_CAT_VIDEO). */
    out->option_page_id = 0x7031u;
    /* C2.01 reserves Z63_TEXT_BASE + 58..62 for AF, menu2 starts at +64. */
    out->row_text_base = 3369u;
    out->menu_row_id = 0x7f88u;
}

int af_overlay_menu_stock_valid(uint32_t stock_count,
                                const uint32_t row_ids[7],
                                uint32_t first_event)
{
    static const uint32_t expected[7] = {
        0x2d7fu, 0x2d80u, 0x2d81u, 0x2e75u, 0x2d82u, 0x2e76u, 0x2d83u,
    };
    if (stock_count != 7u || !row_ids || !first_event)
        return 0;
    for (uint32_t i = 0u; i < 7u; ++i)
        if (row_ids[i] != expected[i])
            return 0;
    return 1;
}
