#include "prc_menu.h"
#include "prc_policy.h"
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

/* None of the wording the camera must not show (stock / unselected /
 * applied / in effect / failed), compared case-insensitively. */
static int no_hint_words(const uint16_t *text, uint32_t cap)
{
    static const char *const banned[] = {"stock", "unselected", "applied",
                                         "effect", "failed", "\x88\xab",
                                         "\xe9\x80\x89", "\xe7\x94\x9f"};
    char flat[FX_Z63_MENU2_TEXT_UTF16 * 4u + 1u];
    size_t n = 0u;
    for (uint32_t i = 0u; i < cap && text[i]; ++i) {
        uint16_t unit = text[i];
        if (unit < 0x80u) {
            char c = (char)unit;
            if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
            flat[n++] = c;
        } else if (unit < 0x800u) {
            flat[n++] = (char)(0xc0u | (unit >> 6));
            flat[n++] = (char)(0x80u | (unit & 0x3fu));
        } else {
            flat[n++] = (char)(0xe0u | (unit >> 12));
            flat[n++] = (char)(0x80u | ((unit >> 6) & 0x3fu));
            flat[n++] = (char)(0x80u | (unit & 0x3fu));
        }
    }
    flat[n] = '\0';
    for (size_t b = 0u; b < sizeof(banned) / sizeof(banned[0]); ++b)
        if (strstr(flat, banned[b]))
            return 0;
    return 1;
}

int main(void)
{
    FxZ63Menu2Row row;
    FxZ63Menu2Update change;

    for (uint32_t value = 0u; value < 4u; ++value) {
        prc_menu_fill_grade(&row, value);
        check(menu2_registry_validate(&row),
              "prores_ctrl grade row passes menu v2 validation");
        check(row.value == value, "prores_ctrl grade row keeps value");
    }
    prc_menu_fill_grade(&row, 99u);
    check(row.value == PRC_GRADE_HQ,
          "prores_ctrl out-of-range grade falls back to HQ");
    check(strcmp(row.id, "prorctl.grade") == 0,
          "prores_ctrl row has stable declarative id");
    check(row.place == FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE,
          "prores_ctrl row targets the camera's Video file type page");
    check(row.place != FX_Z63_MENU_PLACE_CAT_VIDEO &&
              row.place != FX_Z63_MENU_PLACE_CAT_PHOTO &&
              row.place != FX_Z63_MENU_PLACE_CAT_FOCUS &&
              row.place != FX_Z63_MENU_PLACE_CAT_SYSTEM &&
              row.place != FX_Z63_MENU_PLACE_OWN_PAGE,
          "prores_ctrl no longer declares any Extensions page row");
    check(row.control == FX_Z63_MENU2_CONTROL_CHOICE &&
              row.option_count == PRC_GRADE_COUNT && row.visible == 1u &&
              row.enabled == 1u && row.reserved == 0u,
          "prores_ctrl declares a visible four-option choice");
    check(ascii_eq(row.options[0], FX_Z63_MENU2_OPTION_UTF16,
                   "422 HQ") &&
              ascii_eq(row.options[1], FX_Z63_MENU2_OPTION_UTF16,
                       "422") &&
              ascii_eq(row.options[2], FX_Z63_MENU2_OPTION_UTF16,
                       "422 LT") &&
              ascii_eq(row.options[3], FX_Z63_MENU2_OPTION_UTF16,
                       "422 Proxy"),
          "prores_ctrl options are the four grade names within the Port's 12-unit limit");
    {
        int clean = no_hint_words(row.title_zh, FX_Z63_MENU2_TEXT_UTF16) &&
                    no_hint_words(row.title_en, FX_Z63_MENU2_TEXT_UTF16);
        for (uint32_t o = 0u; o < FX_Z63_MENU2_OPTIONS; ++o)
            clean = clean && no_hint_words(row.options[o],
                                           FX_Z63_MENU2_OPTION_UTF16);
        check(clean, "prores_ctrl wording has no stock/unselected/applied hint");
    }

    check(menu2_registry_add(5u, &row), "prores_ctrl owner row installs");
    check(menu2_registry_add(9u, &row), "peer owner row installs");
    check(menu2_registry_count() == 2u,
          "two installed plugins own two menu rows");
    menu2_registry_release_owner(5u);
    check(menu2_registry_count() == 1u,
          "removing prores_ctrl.wlm removes only its menu row");
    menu2_registry_release_owner(9u);
    check(menu2_registry_count() == 0u,
          "removing the last .wlm leaves no menu rows");

    prc_menu_update_grade(&change, 11u, PRC_GRADE_PROXY, 0u);
    check(change.handle == 11u && change.value == PRC_GRADE_PROXY &&
              change.visible == 1u && change.enabled == 0u &&
              change.reserved == 0u &&
              ascii_eq(change.options[3], FX_Z63_MENU2_OPTION_UTF16,
                       "422 Proxy"),
          "prores_ctrl update carries the current grade and read-only flag");
    printf("PASS prores_ctrl menu v2: %d/%d checks\n",
           checks - failures, checks);
    return failures ? 1 : 0;
}
