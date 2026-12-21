#include "cfgmenu_menu.h"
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

    cfgmenu_menu_row(&row, 0u);
    check(menu2_registry_validate(&row),
          "cfgmenu row off passes menu v2 validation");
    check(strcmp(row.id, "cfgmenu.gate") == 0,
          "cfgmenu row keeps declarative gate row id");
    check(row.place == FX_Z63_MENU_PLACE_NATIVE_SETUP && row.order == 120,
          "cfgmenu keeps Setup menu position 120");
    check(row.control == FX_Z63_MENU2_CONTROL_TOGGLE &&
          row.option_count == 0u && row.value == 0u &&
          row.visible == 1u && row.enabled == 1u && row.reserved == 0u,
          "cfgmenu declares default-off visible toggle");
    {
        static const uint16_t title_zh[] = u"Z63 配置菜单";
        static const uint16_t title_en[] = u"Z63 Config Menu";
        static const uint16_t help_zh[] = u"查看与管理卡内扩展配置参数";
        static const uint16_t help_en[] = u"Manage card extension settings";
        check(text_eq(row.title_zh, title_zh, FX_Z63_MENU2_TEXT_UTF16) &&
              text_eq(row.title_en, title_en, FX_Z63_MENU2_TEXT_UTF16) &&
              text_eq(row.help_zh, help_zh, FX_Z63_MENU2_HELP_UTF16) &&
              text_eq(row.help_en, help_en, FX_Z63_MENU2_HELP_UTF16),
              "cfgmenu row owns the migrated zh and en title/help");
    }

    cfgmenu_menu_row(&row, 1u);
    check(menu2_registry_validate(&row) && row.value == 1u,
          "cfgmenu row on still validates");

    check(menu2_registry_add(2u, &row), "cfgmenu owner row installs");
    cfgmenu_menu_row(&row, 0u);
    check(menu2_registry_add(9u, &row), "peer owner row installs");
    check(menu2_registry_count() == 2u,
          "two installed plugins own two menu rows");
    menu2_registry_release_owner(2u);
    check(menu2_registry_count() == 1u,
          "removing cfgmenu.wlm removes only its menu row");
    menu2_registry_release_owner(9u);
    check(menu2_registry_count() == 0u,
          "removing the last .wlm leaves no menu rows");

    cfgmenu_menu_update(&change, 7u, 1u);
    check(change.handle == 7u && change.value == 1u &&
          change.visible == 1u && change.enabled == 1u &&
          change.reserved == 0u && change.options[0][0] == 0u,
          "cfgmenu update keeps handle and toggle state");
    printf("PASS cfgmenu menu v2: %d/%d checks\n", checks - failures, checks);
    return failures ? 1 : 0;
}
