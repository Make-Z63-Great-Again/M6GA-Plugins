#include "prc_menu.h"
#include "prc_policy.h"

/*
 * The row is declared for FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE, so it is
 * listed on the stock 0x116 page next to "ProRes 422 HQ" and never inside
 * the Extensions menu. The Port draws the row text from its own native
 * text bank ("ProRes 422 10位 (MOV)" ...); these option labels only name the
 * value (Port rule: at most 12 UTF-16 units) and never say stock /
 * unselected / applied.
 */
#define PRC_MENU_GRADE_ID "prorctl.grade"
#define PRC_MENU_GRADE_ORDER 40

/* Pure ASCII: the row is never drawn from these labels, so no glyph check
 * can refuse the declaration. */
static const uint16_t k_title_zh[] = {'P', 'r', 'o', 'R', 'e', 's', 0u};
static const uint16_t k_title_en[] = {'P', 'r', 'o', 'R', 'e', 's', 0u};
static const uint16_t k_opt0[] = {'4', '2', '2', ' ', 'H', 'Q', 0u};
static const uint16_t k_opt1[] = {'4', '2', '2', 0u};
static const uint16_t k_opt2[] = {'4', '2', '2', ' ', 'L', 'T', 0u};
static const uint16_t k_opt3[] = {'4', '2', '2', ' ', 'P', 'r', 'o', 'x', 'y', 0u};

static void copy_text(uint16_t *dst, uint32_t cap, const uint16_t *src)
{
    uint32_t i = 0u;
    while (i + 1u < cap && src && src[i]) {
        dst[i] = src[i];
        ++i;
    }
    while (i < cap)
        dst[i++] = 0u;
}

static void copy_id(char *dst, uint32_t cap, const char *src)
{
    uint32_t i = 0u;
    while (i + 1u < cap && src && src[i]) {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = 0;
}

void prc_menu_fill_grade(FxZ63Menu2Row *row, uint32_t value)
{
    if (!row)
        return;
    for (uint32_t i = 0u; i < (uint32_t)sizeof(*row); ++i)
        ((uint8_t *)row)[i] = 0u;
    row->size = (uint32_t)sizeof(*row);
    row->version = FX_Z63_MENU2_VERSION;
    copy_id(row->id, FX_Z63_MENU2_ID_BYTES, PRC_MENU_GRADE_ID);
    row->place = FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE;
    row->control = FX_Z63_MENU2_CONTROL_CHOICE;
    row->order = PRC_MENU_GRADE_ORDER;
    copy_text(row->title_zh, FX_Z63_MENU2_TEXT_UTF16, k_title_zh);
    copy_text(row->title_en, FX_Z63_MENU2_TEXT_UTF16, k_title_en);
    copy_text(row->options[0], FX_Z63_MENU2_OPTION_UTF16, k_opt0);
    copy_text(row->options[1], FX_Z63_MENU2_OPTION_UTF16, k_opt1);
    copy_text(row->options[2], FX_Z63_MENU2_OPTION_UTF16, k_opt2);
    copy_text(row->options[3], FX_Z63_MENU2_OPTION_UTF16, k_opt3);
    row->option_count = PRC_GRADE_COUNT;
    row->value = value < PRC_GRADE_COUNT ? value : PRC_GRADE_HQ;
    row->visible = 1u;
    row->enabled = 1u;
}

void prc_menu_update_grade(FxZ63Menu2Update *change, uint32_t handle,
                           uint32_t value, uint32_t enabled)
{
    FxZ63Menu2Row row;
    if (!change)
        return;
    for (uint32_t i = 0u; i < (uint32_t)sizeof(*change); ++i)
        ((uint8_t *)change)[i] = 0u;
    prc_menu_fill_grade(&row, value);
    change->handle = handle;
    change->value = row.value;
    change->visible = 1u;
    change->enabled = enabled ? 1u : 0u;
    for (uint32_t o = 0u; o < FX_Z63_MENU2_OPTIONS; ++o)
        copy_text(change->options[o], FX_Z63_MENU2_OPTION_UTF16, row.options[o]);
}
