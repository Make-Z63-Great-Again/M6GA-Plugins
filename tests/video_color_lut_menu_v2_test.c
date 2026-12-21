#include "vcl_menu.h"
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
    check(strcmp(row.id, "video_color_lut.log") == 0,
          "video_color_lut row has stable declarative id");
    check(row.place == FX_Z63_MENU_PLACE_CAT_VIDEO && row.order == 40,
          "video_color_lut keeps video menu position 40");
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
        static const uint16_t help_zh[] = u"选择视频录制的 Log 曲线";
        static const uint16_t help_en[] = u"Select the video Log curve";
        check(text_eq(row.title_zh, title_zh, FX_Z63_MENU2_TEXT_UTF16) &&
              text_eq(row.title_en, title_en, FX_Z63_MENU2_TEXT_UTF16) &&
              text_eq(row.help_zh, help_zh, FX_Z63_MENU2_HELP_UTF16) &&
              text_eq(row.help_en, help_en, FX_Z63_MENU2_HELP_UTF16),
              "video_color_lut row owns the migrated zh and en title/help");
        check(ascii_eq(row.options[0], FX_Z63_MENU2_OPTION_UTF16, "N-Log") &&
              ascii_eq(row.options[1], FX_Z63_MENU2_OPTION_UTF16, "S-Log3") &&
              ascii_eq(row.options[2], FX_Z63_MENU2_OPTION_UTF16, "Log3G10"),
              "video_color_lut row keeps migrated option labels");
    }

    check(menu2_registry_add(3u, &row),
          "video_color_lut owner row installs");
    check(menu2_registry_add(8u, &row), "peer owner row installs");
    check(menu2_registry_count() == 2u,
          "two installed plugins own two menu rows");
    menu2_registry_release_owner(3u);
    check(menu2_registry_count() == 1u,
          "removing video_color_lut.wlm removes only its menu row");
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
    printf("PASS video_color_lut menu v2: %d/%d checks\n",
           checks - failures, checks);
    return failures ? 1 : 0;
}
