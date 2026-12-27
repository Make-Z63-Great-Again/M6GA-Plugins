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

uint32_t vcl_menu_strength_to_idx(uint32_t strength)
{
    if (strength == 75u) return 1u;
    if (strength == 50u) return 2u;
    if (strength == 25u) return 3u;
    return 0u;
}

uint32_t vcl_menu_idx_to_strength(uint32_t idx)
{
    static const uint32_t vals[4] = {100u, 75u, 50u, 25u};
    return idx < 4u ? vals[idx] : 100u;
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
    PUT_TEXT(options[1], u"仅预览");
    PUT_TEXT(options[2], u"仅录制");
    PUT_TEXT(options[3], u"预览+录制");
}

static void fill_sub_options(uint32_t which,
                             uint16_t options[FX_Z63_MENU2_OPTIONS]
                                             [FX_Z63_MENU2_OPTION_UTF16])
{
    if (which == VCL_SUB_STRENGTH) {
        PUT_TEXT(options[0], u"100%");
        PUT_TEXT(options[1], u"75%");
        PUT_TEXT(options[2], u"50%");
        PUT_TEXT(options[3], u"25%");
    } else if (which == VCL_SUB_KIND) {
        PUT_TEXT(options[0], u"创意");
        PUT_TEXT(options[1], u"直通");
    } else if (which == VCL_SUB_ROUTE) {
        fill_va_options(options);
    } else if (which == VCL_SUB_PHOTO) {
        PUT_TEXT(options[0], u"关闭");
        PUT_TEXT(options[1], u"开启");
    }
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
    PUT_TEXT(row->title_zh, u"视频色彩 LUT");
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
    PUT_TEXT(row->title_zh, u"LUT 设置");
    PUT_TEXT(row->title_en, u"LUT settings");
    PUT_TEXT(row->help_zh, u"进入 3D LUT 文件与参数子页。");
    PUT_TEXT(row->help_en, u"Open 3D LUT settings page.");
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
    row->order = (int32_t)(10u + which * 10u);
    row->visible = 1u;
    row->enabled = 1u;
    switch (which) {
    case VCL_SUB_FILE:
        put_id(row->id, "videocol.file");
        row->control = FX_Z63_MENU2_CONTROL_LIST;
        PUT_TEXT(row->title_zh, u"3D LUT 文件");
        PUT_TEXT(row->title_en, u"3D LUT file");
        PUT_TEXT(row->help_zh, u"从存储卡选择要应用的 3D LUT 文件。");
        PUT_TEXT(row->help_en, u"Pick a card 3D LUT file.");
        row->option_count = 0u;
        row->value = value < FX_Z63_MENU2_LIST_MAX ? value : 0u;
        break;
    case VCL_SUB_STRENGTH:
        put_id(row->id, "videocol.str");
        row->control = FX_Z63_MENU2_CONTROL_CHOICE;
        PUT_TEXT(row->title_zh, u"强度");
        PUT_TEXT(row->title_en, u"Strength");
        PUT_TEXT(row->help_zh, u"调节 LUT 预览效果的强弱比例。");
        PUT_TEXT(row->help_en, u"Adjust LUT preview strength.");
        fill_sub_options(which, row->options);
        row->option_count = 4u;
        row->value = value < 4u ? value : 0u;
        break;
    case VCL_SUB_KIND:
        put_id(row->id, "videocol.kind");
        row->control = FX_Z63_MENU2_CONTROL_CHOICE;
        PUT_TEXT(row->title_zh, u"类型");
        PUT_TEXT(row->title_en, u"Type");
        PUT_TEXT(row->help_zh, u"选择 LUT 使用的色彩处理类型。");
        PUT_TEXT(row->help_en, u"Choose LUT processing type.");
        fill_sub_options(which, row->options);
        row->option_count = 2u;
        row->value = value < 2u ? value : 0u;
        break;
    case VCL_SUB_ROUTE:
        put_id(row->id, "videocol.route");
        row->control = FX_Z63_MENU2_CONTROL_CHOICE;
        PUT_TEXT(row->title_zh, u"路线");
        PUT_TEXT(row->title_en, u"Route");
        PUT_TEXT(row->help_zh, u"选择预览画面应用 LUT 的位置。");
        PUT_TEXT(row->help_en, u"Choose LUT apply route.");
        fill_sub_options(which, row->options);
        row->option_count = 4u;
        row->value = value < 4u ? value : 3u;
        break;
    case VCL_SUB_PHOTO:
        put_id(row->id, "videocol.photo");
        row->control = FX_Z63_MENU2_CONTROL_CHOICE;
        PUT_TEXT(row->title_zh, u"照片联动");
        PUT_TEXT(row->title_en, u"Photo link");
        PUT_TEXT(row->help_zh, u"拍照时是否同时联动应用此色彩设置。");
        PUT_TEXT(row->help_en, u"Link color setting to photos.");
        fill_sub_options(which, row->options);
        row->option_count = 2u;
        row->value = value < 2u ? value : 0u;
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
    if (which == VCL_SUB_FILE) {
        change->value = value < FX_Z63_MENU2_LIST_MAX ? value : 0u;
        return;
    }
    fill_sub_options(which, change->options);
    uint32_t max_n = (which == VCL_SUB_KIND || which == VCL_SUB_PHOTO) ? 2u : 4u;
    change->value = value < max_n ? value : 0u;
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

static void format_lut_label(char out[64], const char *name)
{
    uint32_t nlen = 0u;
    while (nlen < 63u && name[nlen])
        ++nlen;
    if (nlen > 5u && ascii_eq_at(name, nlen, nlen - 5u, ".cube"))
        nlen -= 5u;
    else if (nlen > 4u && ascii_eq_at(name, nlen, nlen - 4u, ".cub"))
        nlen -= 4u;
    uint32_t start = 0u;
    if (ascii_eq_at(name, nlen, 0u, "red_") && nlen > 4u)
        start = 4u;
    else if (ascii_eq_at(name, nlen, 0u, "slog3sgamut3.cineto") && nlen > 19u)
        start = 19u;
    uint32_t end = nlen;
    if (end - start > 31u && ascii_eq_at(name, end, end - 31u, "_rec2020_n-log_to_rec709_bt1886"))
        end -= 31u;
    else if (end - start > 17u && ascii_eq_at(name, end, end - 17u, "_to_rec709_bt1886"))
        end -= 17u;
    else if (end - start > 32u && ascii_eq_at(name, end, end - 32u, "_bt2020_to_rec709_bt1886_size_33"))
        end -= 32u;
    uint32_t pos = 0u;
    for (uint32_t i = start; i < end && pos < 63u; ++i)
        out[pos++] = name[i];
    if (pos == 0u) {
        for (uint32_t i = 0u; i < nlen && pos < 63u; ++i)
            out[pos++] = name[i];
    }
    out[pos] = '\0';
}

void vcl_menu_fill_file_chunk(FxZ63Menu2ListChunk *chunk, uint32_t handle,
                              const char (*names)[64], uint32_t file_count,
                              uint32_t selected_file_idx, uint32_t offset)
{
    if (!chunk) return;
    zero_bytes(chunk, (uint32_t)sizeof(*chunk));
    uint32_t capped = file_count < (FX_Z63_MENU2_LIST_MAX - 1u)
        ? file_count : (FX_Z63_MENU2_LIST_MAX - 1u);
    uint32_t total = 1u + capped;
    uint32_t selected = selected_file_idx < capped ? (selected_file_idx + 1u) : 0u;
    if (offset >= total) offset = 0u;
    uint32_t count = total - offset;
    if (count > FX_Z63_MENU2_LIST_CHUNK)
        count = FX_Z63_MENU2_LIST_CHUNK;
    chunk->handle = handle;
    chunk->total = total;
    chunk->offset = offset;
    chunk->count = count;
    chunk->selected = selected;
    for (uint32_t i = 0u; i < count; ++i) {
        uint32_t g = offset + i;
        if (g == 0u) {
            PUT_TEXT(chunk->labels[i], u"关闭");
        } else {
            char short_name[64];
            format_lut_label(short_name, names[g - 1u]);
            put_ascii(chunk->labels[i], FX_Z63_MENU2_LIST_LABEL_UTF16, short_name);
        }
    }
}
