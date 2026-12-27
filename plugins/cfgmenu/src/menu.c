#include "cfgmenu_menu.h"

static void zero_bytes(void *dst, uint32_t bytes)
{
    uint8_t *p = (uint8_t *)dst;
    for (uint32_t i = 0u; i < bytes; ++i)
        p[i] = 0u;
}

static void put_text(uint16_t *out, uint32_t cap, const void *text,
                     uint32_t bytes)
{
    const uint8_t *src = (const uint8_t *)text;
    uint32_t units = bytes / 2u;
    if (units > cap)
        units = cap;
    for (uint32_t i = 0u; i < units; ++i)
        out[i] = (uint16_t)(src[2u * i] | ((uint16_t)src[2u * i + 1u] << 8));
    for (uint32_t i = units; i < cap; ++i)
        out[i] = 0u;
    out[cap - 1u] = 0u;
}

#define PUT_TEXT(field, literal) \
    put_text(field, (uint32_t)(sizeof(field) / sizeof((field)[0])), \
             literal, (uint32_t)sizeof(literal))

static void put_id(char *out, const char *id)
{
    uint32_t i = 0u;
    while (i + 1u < FX_Z63_MENU2_ID_BYTES && id[i]) {
        out[i] = id[i];
        ++i;
    }
    for (; i < FX_Z63_MENU2_ID_BYTES; ++i)
        out[i] = '\0';
}

void cfgmenu_menu_row(FxZ63Menu2Row *row, uint32_t value)
{
    if (!row)
        return;
    zero_bytes(row, (uint32_t)sizeof(*row));
    row->size = (uint32_t)sizeof(*row);
    row->version = FX_Z63_MENU2_VERSION;
    put_id(row->id, "cfgmenu.gate");
    row->place = FX_Z63_MENU_PLACE_NATIVE_SETUP;
    row->order = 120;
    row->control = FX_Z63_MENU2_CONTROL_TOGGLE;
    PUT_TEXT(row->title_zh, u"Z63 配置菜单");
    PUT_TEXT(row->title_en, u"Z63 Config Menu");
    PUT_TEXT(row->help_zh, u"开关扩展配置菜单，并记住此项选择。");
    PUT_TEXT(row->help_en, u"Remember config menu setting.");
    row->option_count = 0u;
    row->value = value ? 1u : 0u;
    row->visible = 1u;
    row->enabled = 1u;
    row->reserved = 0u;
}

void cfgmenu_ext_row(FxZ63Menu2Row *row, uint32_t value)
{
    if (!row)
        return;
    cfgmenu_menu_row(row, value);
    put_id(row->id, "cfgmenu.ext");
    row->place = FX_Z63_MENU_PLACE_CAT_SYSTEM;
    row->order = 10;
}

void cfgmenu_menu_update(FxZ63Menu2Update *change, uint32_t handle,
                         uint32_t value)
{
    if (!change)
        return;
    zero_bytes(change, (uint32_t)sizeof(*change));
    change->handle = handle;
    change->value = value ? 1u : 0u;
    change->visible = 1u;
    change->enabled = 1u;
}
