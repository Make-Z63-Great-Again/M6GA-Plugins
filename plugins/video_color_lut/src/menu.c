#include "vcl_menu.h"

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

static uint32_t clamp_log(uint32_t value)
{
    return value < 3u ? value : 0u;
}

static uint32_t clamp_va(uint32_t value)
{
    return value < 4u ? value : 0u;
}

static void fill_log_options(uint16_t options[FX_Z63_MENU2_OPTIONS]
                                          [FX_Z63_MENU2_OPTION_UTF16])
{
    PUT_TEXT(options[0], u"N-Log");
    PUT_TEXT(options[1], u"S-Log3");
    PUT_TEXT(options[2], u"Log3G10");
}

static void fill_va_options(uint16_t options[FX_Z63_MENU2_OPTIONS]
                                         [FX_Z63_MENU2_OPTION_UTF16])
{
    /* Verified present in ZH_CN.HIF; no missing glyphs or hint text. */
    PUT_TEXT(options[0], u"关闭");
    PUT_TEXT(options[1], u"仅监看");
    PUT_TEXT(options[2], u"仅录制");
    PUT_TEXT(options[3], u"监看+录制");
}

void vcl_menu_fill_log(FxZ63Menu2Row *row, uint32_t value)
{
    if (!row)
        return;
    zero_bytes(row, (uint32_t)sizeof(*row));
    row->size = (uint32_t)sizeof(*row);
    row->version = FX_Z63_MENU2_VERSION;
    put_id(row->id, "videocol.log");
    row->place = FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE;
    row->order = 40;
    row->control = FX_Z63_MENU2_CONTROL_CHOICE;
    PUT_TEXT(row->title_zh, u"Log 格式");
    PUT_TEXT(row->title_en, u"Log format");
    fill_log_options(row->options);
    row->option_count = 3u;
    row->value = clamp_log(value);
    row->visible = 1u;
    row->enabled = 1u;
    row->reserved = 0u;
}

void vcl_menu_update_log(FxZ63Menu2Update *change, uint32_t handle,
                         uint32_t value)
{
    if (!change)
        return;
    zero_bytes(change, (uint32_t)sizeof(*change));
    change->handle = handle;
    change->value = clamp_log(value);
    change->visible = 1u;
    change->enabled = 1u;
    fill_log_options(change->options);
}

void vcl_menu_fill_va(FxZ63Menu2Row *row, uint32_t value)
{
    if (!row)
        return;
    zero_bytes(row, (uint32_t)sizeof(*row));
    row->size = (uint32_t)sizeof(*row);
    row->version = FX_Z63_MENU2_VERSION;
    put_id(row->id, "videocol.va");
    row->place = FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST;
    row->order = 41;
    row->control = FX_Z63_MENU2_CONTROL_CHOICE;
    PUT_TEXT(row->title_zh, u"监看辅助");
    PUT_TEXT(row->title_en, u"View assist");
    fill_va_options(row->options);
    row->option_count = 4u;
    row->value = clamp_va(value);
    row->visible = 1u;
    row->enabled = 1u;
    row->reserved = 0u;
}

void vcl_menu_update_va(FxZ63Menu2Update *change, uint32_t handle,
                        uint32_t value)
{
    if (!change)
        return;
    zero_bytes(change, (uint32_t)sizeof(*change));
    change->handle = handle;
    change->value = clamp_va(value);
    change->visible = 1u;
    change->enabled = 1u;
    fill_va_options(change->options);
}
