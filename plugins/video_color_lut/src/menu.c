#include "vcl_menu.h"
#include "vcl_alias.h"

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

static void put_ascii(uint16_t *out, uint32_t cap, const char *text)
{
    uint32_t i = 0u;
    while (i + 1u < cap && text && text[i]) {
        uint8_t c = (uint8_t)text[i];
        out[i] = (c >= 0x20u && c < 0x7fu) ? (uint16_t)c : (uint16_t)'?';
        ++i;
    }
    for (; i < cap; ++i)
        out[i] = 0u;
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

static uint32_t clamp_log(uint32_t value) { return value < 3u ? value : 0u; }
static uint32_t clamp_va(uint32_t value) { return value < 4u ? value : 0u; }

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
    PUT_TEXT(options[1], u"仅预览");
    PUT_TEXT(options[2], u"仅录制");
    PUT_TEXT(options[3], u"预览+录制");
}

void vcl_menu_fill_gate(FxZ63Menu2Row *row, uint32_t on)
{
    if (!row) return;
    zero_bytes(row, (uint32_t)sizeof(*row));
    row->size = (uint32_t)sizeof(*row);
    row->version = FX_Z63_MENU2_VERSION;
    put_id(row->id, "videocol.gate");
    row->place = FX_Z63_MENU_PLACE_CAT_VIDEO;
    row->order = 10;
    row->control = FX_Z63_MENU2_CONTROL_TOGGLE;
    PUT_TEXT(row->title_zh, u"Log 与Lut");
    PUT_TEXT(row->title_en, u"Video Color LUT");
    PUT_TEXT(row->help_zh, u"开关视频 Log 曲线与 3D LUT 预览功能。");
    PUT_TEXT(row->help_en, u"Toggle Log curve & LUT assist.");
    row->value = on ? 1u : 0u;
    row->visible = 1u;
    row->enabled = 1u;
}

void vcl_menu_update_gate(FxZ63Menu2Update *change, uint32_t handle,
                          uint32_t on)
{
    if (!change) return;
    zero_bytes(change, (uint32_t)sizeof(*change));
    change->handle = handle;
    change->value = on ? 1u : 0u;
    change->visible = 1u;
    change->enabled = 1u;
}

void vcl_menu_fill_log(FxZ63Menu2Row *row, uint32_t value)
{
    if (!row) return;
    zero_bytes(row, (uint32_t)sizeof(*row));
    row->size = (uint32_t)sizeof(*row);
    row->version = FX_Z63_MENU2_VERSION;
    put_id(row->id, "videocol.log");
    row->place = FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE;
    row->order = 40;
    row->control = FX_Z63_MENU2_CONTROL_CHOICE;
    PUT_TEXT(row->title_zh, u"Log 格式");
    PUT_TEXT(row->title_en, u"Log format");
    PUT_TEXT(row->help_zh, u"选视频 Log 曲线并开启预览还原效果。");
    PUT_TEXT(row->help_en, u"Video Log curve & LUT view.");
    fill_log_options(row->options);
    row->option_count = 3u;
    row->value = clamp_log(value);
    row->visible = 1u;
    row->enabled = 1u;
}

void vcl_menu_update_log(FxZ63Menu2Update *change, uint32_t handle,
                         uint32_t value)
{
    if (!change) return;
    zero_bytes(change, (uint32_t)sizeof(*change));
    change->handle = handle;
    change->value = clamp_log(value);
    change->visible = 1u;
    change->enabled = 1u;
    fill_log_options(change->options);
}

void vcl_menu_fill_va(FxZ63Menu2Row *row, uint32_t value)
{
    if (!row) return;
    zero_bytes(row, (uint32_t)sizeof(*row));
    row->size = (uint32_t)sizeof(*row);
    row->version = FX_Z63_MENU2_VERSION;
    put_id(row->id, "videocol.va");
    row->place = FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST;
    row->order = 41;
    row->control = FX_Z63_MENU2_CONTROL_CHOICE;
    PUT_TEXT(row->title_zh, u"预览辅助");
    PUT_TEXT(row->title_en, u"View assist");
    PUT_TEXT(row->help_zh, u"在监看画面上开启 Log 还原或 LUT 预览。");
    PUT_TEXT(row->help_en, u"Enable Log/LUT view assist.");
    fill_va_options(row->options);
    row->option_count = 4u;
    row->value = clamp_va(value);
    row->visible = 1u;
    row->enabled = 1u;
}

void vcl_menu_update_va(FxZ63Menu2Update *change, uint32_t handle,
                        uint32_t value)
{
    if (!change) return;
    zero_bytes(change, (uint32_t)sizeof(*change));
    change->handle = handle;
    change->value = clamp_va(value);
    change->visible = 1u;
    change->enabled = 1u;
    fill_va_options(change->options);
}

void vcl_menu_fill_lut_page(FxZ63Menu2Row *row)
{
    if (!row) return;
    zero_bytes(row, (uint32_t)sizeof(*row));
    row->size = (uint32_t)sizeof(*row);
    row->version = FX_Z63_MENU2_VERSION;
    put_id(row->id, "videocol.lut");
    row->place = FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE;
    row->order = 42;
    row->control = FX_Z63_MENU2_CONTROL_SUBPAGE;
    PUT_TEXT(row->title_zh, u"还原 LUT");
    PUT_TEXT(row->title_en, u"Restore LUT");
    PUT_TEXT(row->help_zh, u"选择当前 Log 的预览还原文件。");
    PUT_TEXT(row->help_en, u"Preview LUT for active Log.");
    row->visible = 1u;
    row->enabled = 1u;
}

void vcl_menu_fill_sub(FxZ63Menu2Row *row, uint32_t which, uint32_t value)
{
    if (!row || which >= VCL_SUB_COUNT) return;
    zero_bytes(row, (uint32_t)sizeof(*row));
    row->size = (uint32_t)sizeof(*row);
    row->version = FX_Z63_MENU2_VERSION;
    row->place = FX_Z63_MENU_PLACE_OWN_PAGE;
    row->order = which == VCL_SUB_AUTO ? 10 : which == VCL_SUB_LOOK ? 30 : 20;
    row->visible = 1u;
    row->enabled = 1u;
    switch (which) {
    case VCL_SUB_AUTO:
        put_id(row->id, "videocol.auto");
        row->control = FX_Z63_MENU2_CONTROL_TOGGLE;
        PUT_TEXT(row->title_zh, u"还原 LUT");
        PUT_TEXT(row->title_en, u"Restore LUT");
        PUT_TEXT(row->help_zh, u"自动匹配当前 Log，仅用于预览。");
        PUT_TEXT(row->help_en, u"Preview the active Log.");
        row->value = value != 0u;
        break;
    case VCL_SUB_FILE:
    case VCL_SUB_LOOK:
        if (which == VCL_SUB_LOOK) {
            put_id(row->id, "videocol.look");
            PUT_TEXT(row->title_zh, u"创意");
            PUT_TEXT(row->title_en, u"Creative");
        } else {
            put_id(row->id, "videocol.file");
            PUT_TEXT(row->title_zh, u"还原");
            PUT_TEXT(row->title_en, u"Conversion");
        }
        row->control = FX_Z63_MENU2_CONTROL_LIST;
        PUT_TEXT(row->help_zh, u"当前 Log 直通预览，不影响录制。");
        PUT_TEXT(row->help_en, u"Preview a LUT from the card.");
        row->option_count = 0u;
        row->value = value < FX_Z63_MENU2_LIST_MAX ? value : 0u;
        break;
    default:
        break;
    }
}

void vcl_menu_update_sub(FxZ63Menu2Update *change, uint32_t which,
                         uint32_t handle, uint32_t value)
{
    if (!change || which >= VCL_SUB_COUNT) return;
    zero_bytes(change, (uint32_t)sizeof(*change));
    change->handle = handle;
    change->visible = 1u;
    change->enabled = 1u;
    change->value = value < FX_Z63_MENU2_LIST_MAX ? value : 0u;
}

static int ascii_eq_at(const char *s, uint32_t len, uint32_t pos, const char *lit)
{
    uint32_t i = 0u;
    while (lit[i]) {
        if (pos + i >= len || s[pos + i] != lit[i])
            return 0;
        ++i;
    }
    return 1;
}

void vcl_menu_list(VclList *list, uint32_t which, const char (*names)[64],
                   uint32_t files, uint32_t selected)
{
    list->total = 1u;
    list->selected = 0u;
    if (files >= FX_Z63_MENU2_LIST_MAX) files = FX_Z63_MENU2_LIST_MAX - 1u;
    for (uint32_t i = 0; i < files; ++i) {
        if (ascii_eq_at(names[i], 63u, 0u, "02_creative\\") != (which == VCL_SUB_LOOK))
            continue;
        if (selected == i) list->selected = list->total;
        list->index[list->total++] = (uint8_t)i;
    }
    /* Keep Auto available without checking it while a look is active. */
    if (which == VCL_SUB_FILE && selected < files && !list->selected) {
        list->selected = list->total;
        list->index[list->total++] = (uint8_t)selected;
    }
}

static uint32_t display_name(char out[64], const char *path, uint32_t log_type)
{
    const char *label = vcl_alias_get(log_type, path);
    int fallback = !label || !*label;
    if (fallback) {
        label = path;
        for (uint32_t i = 0u; i < 63u && path[i]; ++i)
            if (path[i] == '\\') label = path + i + 1u;
    }
    uint32_t n = 0u;
    while (n < 63u && label[n]) {
        out[n] = label[n];
        ++n;
    }
    if (fallback) {
        if (n > 5u && ascii_eq_at(out, n, n - 5u, ".cube")) n -= 5u;
        else if (n > 4u && ascii_eq_at(out, n, n - 4u, ".cub")) n -= 4u;
    }
    out[n] = 0;
    return n;
}

void vcl_menu_fill_file_chunk(FxZ63Menu2ListChunk *chunk, uint32_t handle,
                              const char (*names)[64], const VclList *list,
                              uint32_t offset, uint32_t which, uint32_t log_type)
{
    if (!chunk) return;
    zero_bytes(chunk, (uint32_t)sizeof(*chunk));
    if (offset >= list->total) offset = 0u;
    uint32_t count = list->total - offset;
    if (count > FX_Z63_MENU2_LIST_CHUNK) count = FX_Z63_MENU2_LIST_CHUNK;
    chunk->handle = handle;
    chunk->total = list->total;
    chunk->offset = offset;
    chunk->count = count;
    chunk->selected = list->selected;
    for (uint32_t i = 0u; i < count; ++i) {
        uint32_t g = offset + i;
        if (g == 0u) {
            if (which == VCL_SUB_LOOK) PUT_TEXT(chunk->labels[i], u"关");
            else PUT_TEXT(chunk->labels[i], u"自动");
            continue;
        }
        const char *path = names[list->index[g]];
        if (which == VCL_SUB_FILE && ascii_eq_at(path, 63u, 0u, "02_creative\\")) {
            PUT_TEXT(chunk->labels[i], u"创意");
            continue;
        }
        char label[64], other[64];
        uint32_t n = display_name(label, path, log_type);
        int suffix = n >= FX_Z63_MENU2_LIST_LABEL_UTF16;
        for (uint32_t j = 1u; !suffix && j < list->total; ++j) {
            if (j == g) continue;
            if (display_name(other, names[list->index[j]], log_type) == n &&
                ascii_eq_at(label, n, 0u, other)) suffix = 1;
        }
        if (suffix) {
            if (n > 20u) {
                label[9] = '~';
                for (uint32_t j = 0; j < 10u; ++j)
                    label[10u+j] = label[n-10u+j];
                n = 20u;
            }
            label[n++] = '#';
            label[n++] = (char)('0' + g / 10u);
            label[n++] = (char)('0' + g % 10u);
            label[n] = 0;
        }
        put_ascii(chunk->labels[i], FX_Z63_MENU2_LIST_LABEL_UTF16, label);
    }
}
