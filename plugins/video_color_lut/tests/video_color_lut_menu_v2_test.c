#include "vcl_menu.h"
#include "vcl_alias.h"
#include "menu2_registry.h"

#include <stdio.h>
#include <string.h>

static int checks;
static int failures;

static void check(int ok, const char *name)
{
    ++checks;
    if (ok) {
        printf("PASS %s\n", name);
    } else {
        ++failures;
        printf("FAIL %s\n", name);
    }
}

static int ascii_eq(const uint16_t *text, uint32_t cap, const char *want)
{
    uint32_t i = 0u;
    while (want[i] && i < cap) {
        if (text[i] != (uint16_t)(unsigned char)want[i])
            return 0;
        ++i;
    }
    return i < cap && want[i] == '\0' && text[i] == 0u;
}


static int text_eq(const uint16_t *text, const uint16_t *want, uint32_t cap)
{
    for (uint32_t i = 0u; i < cap; ++i) {
        if (text[i] != want[i])
            return 0;
        if (want[i] == 0u)
            return 1;
    }
    return 0;
}

int main(void)
{
    FxZ63Menu2Row row;
    FxZ63Menu2Update change;

    for (uint32_t value = 0u; value < 3u; ++value) {
        vcl_menu_fill_log(&row, value);
        check(menu2_registry_validate(&row),
              "video_color_lut choice passes menu v2 validation");
        check(row.value == value, "video_color_lut choice keeps value");
    }
    vcl_menu_fill_log(&row, 0u);
    check(strcmp(row.id, "videocol.log") == 0,
          "video_color_lut row has stable declarative id");
    check(row.place == FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE && row.order == 40,
          "video_color_lut sits in the native Video tone page (0x117)");
    check(row.control == FX_Z63_MENU2_CONTROL_CHOICE &&
          row.option_count == 3u && row.value == 0u &&
          row.visible == 1u && row.enabled == 1u && row.reserved == 0u,
          "video_color_lut declares default-off N-Log choice");
    check(ascii_eq(row.options[0], FX_Z63_MENU2_OPTION_UTF16, "N-Log") &&
          ascii_eq(row.options[1], FX_Z63_MENU2_OPTION_UTF16, "S-Log3") &&
          ascii_eq(row.options[2], FX_Z63_MENU2_OPTION_UTF16, "Log3G10"),
          "video_color_lut keeps N-Log/S-Log3/Log3G10 options");
    {
        static const uint16_t title_zh[] = u"Log 格式";
        static const uint16_t title_en[] = u"Log format";
        check(text_eq(row.title_zh, title_zh, FX_Z63_MENU2_TEXT_UTF16) &&
              text_eq(row.title_en, title_en, FX_Z63_MENU2_TEXT_UTF16) &&
              row.help_zh[0] != 0u && row.help_en[0] != 0u,
              "video_color_lut row has a title and plain help text");
        check(ascii_eq(row.options[0], FX_Z63_MENU2_OPTION_UTF16, "N-Log") &&
              ascii_eq(row.options[1], FX_Z63_MENU2_OPTION_UTF16, "S-Log3") &&
              ascii_eq(row.options[2], FX_Z63_MENU2_OPTION_UTF16, "Log3G10"),
              "video_color_lut row keeps migrated option labels");
    }

    check(menu2_registry_add(3u, &row),
          "video_color_lut owner row installs");
    vcl_menu_fill_va(&row, 0u);
    check(menu2_registry_validate(&row) &&
          strcmp(row.id, "videocol.va") == 0 &&
          row.place == FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST &&
          row.option_count == 4u,
          "video_color_lut declares 4-choice View Assist on Monitor page");
    check(menu2_registry_add(3u, &row),
          "video_color_lut VA row installs");
    check(menu2_registry_add(8u, &row), "peer owner row installs");
    check(menu2_registry_count() == 3u,
          "two installed plugins own three menu rows");
    menu2_registry_release_owner(3u);
    check(menu2_registry_count() == 1u,
          "removing videocol.wlm removes only its menu rows");
    menu2_registry_release_owner(8u);
    check(menu2_registry_count() == 0u,
          "removing the last .wlm leaves no menu rows");

    vcl_menu_update_log(&change, 11u, 2u);
    check(change.handle == 11u && change.value == 2u &&
          change.visible == 1u && change.enabled == 1u &&
          change.reserved == 0u &&
          ascii_eq(change.options[2], FX_Z63_MENU2_OPTION_UTF16,
                   "Log3G10"),
          "video_color_lut update carries current choice options");

    /* Both lists attach to the Log submenu. */
    for (uint32_t i = 0u; i < VCL_SUB_COUNT; ++i) {
        vcl_menu_fill_sub(&row, i, 0u);
        check(menu2_registry_validate(&row),
              "video_color_lut own-page row passes menu v2 validation");
        check(row.place == FX_Z63_MENU_PLACE_OWN_PAGE &&
              row.help_zh[0] != 0u && row.help_en[0] != 0u,
              "video_color_lut own-page row lives on own page with help text");
        check(menu2_registry_add(3u, &row),
              "video_color_lut own-page row installs");
    }
    check(menu2_registry_count() == 3u,
          "toggle and both direct lists install under one owner");
    menu2_registry_release_owner(3u);
    check(menu2_registry_count() == 0u,
          "removing plugin clears all own-page rows");
    {
        char names[64][64] = {
            "01_technical\\ipp2_medium_r4.cube", "02_creative\\film.cube",
            "one\\mine.cube", "two\\mine.cube",
            "a_long_directory\\a_very_long_custom_name_here.cube",
            "a_long_directory\\b_very_long_custom_name_here.cube",
            [63] = "last.cube"
        };
        FxZ63Menu2ListChunk chunk;
        VclList list;
        vcl_menu_list(&list, VCL_SUB_FILE, names, 64u, 63u);
        vcl_menu_fill_file_chunk(&chunk, 7u, names, &list, 0u, VCL_SUB_FILE, 2u);
        check(chunk.total == 64u && chunk.selected == 63u &&
              ascii_eq(chunk.labels[1], FX_Z63_MENU2_LIST_LABEL_UTF16, "ipp2_medium_r4"),
              "unlisted files retain the original basename");
        check(ascii_eq(chunk.labels[2], FX_Z63_MENU2_LIST_LABEL_UTF16, "mine#02") &&
              ascii_eq(chunk.labels[3], FX_Z63_MENU2_LIST_LABEL_UTF16, "mine#03") &&
              chunk.labels[4][22] == '4' && chunk.labels[5][22] == '5',
              "same basenames and long custom paths remain distinguishable");
        vcl_menu_fill_file_chunk(&chunk, 7u, names, &list, 60u, VCL_SUB_FILE, 2u);
        check(chunk.count == 4u && chunk.selected == 63u &&
              ascii_eq(chunk.labels[3], FX_Z63_MENU2_LIST_LABEL_UTF16, "last"),
              "last page preserves the selected filename");
        vcl_menu_list(&list, VCL_SUB_LOOK, names, 64u, 1u);
        vcl_menu_fill_file_chunk(&chunk, 8u, names, &list, 0u, VCL_SUB_LOOK, 2u);
        check(chunk.total == 2u && chunk.selected == 1u &&
              ascii_eq(chunk.labels[1], FX_Z63_MENU2_LIST_LABEL_UTF16, "film"),
              "creative list uses its own index and label");
        const uint8_t json[] = "{\"LOG3G10/02_Creative/Film.cube\":\"My look\"}";
        check(vcl_alias_load(json, (uint32_t)sizeof(json) - 1u), "load optional short names");
        vcl_menu_fill_file_chunk(&chunk, 8u, names, &list, 0u, VCL_SUB_LOOK, 2u);
        check(ascii_eq(chunk.labels[1], FX_Z63_MENU2_LIST_LABEL_UTF16, "My look") &&
              list.index[1] == 1u, "alias changes only the visible label");
        vcl_menu_list(&list, VCL_SUB_FILE, names, 64u, 1u);
        check(list.total == 65u && list.selected == 64u && list.index[64] == 1u,
              "creative selection leaves Auto unchecked without exceeding capacity");
    }
    printf("PASS video_color_lut menu v2: %d/%d checks\n",
           checks - failures, checks);
    return failures ? 1 : 0;
}
