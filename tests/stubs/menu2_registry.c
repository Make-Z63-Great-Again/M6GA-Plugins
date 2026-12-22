#include "menu2_registry.h"

#define REGISTRY_ROWS 16u

typedef struct {
    uint32_t owner;
    FxZ63Menu2Row row;
} RegistryRow;

static RegistryRow rows[REGISTRY_ROWS];
static uint32_t row_count;

static uint32_t text_length(const uint16_t *text, uint32_t cap)
{
    uint32_t n = 0u;
    while (n < cap && text[n])
        ++n;
    return n;
}

static int text_valid(const uint16_t *text, uint32_t cap, uint32_t max,
                      int allow_empty)
{
    uint32_t n = text_length(text, cap);
    if (n >= cap || (!allow_empty && n == 0u) || n > max)
        return 0;
    for (uint32_t i = n + 1u; i < cap; ++i)
        if (text[i])
            return 0;
    for (uint32_t i = 0u; i < n; ++i) {
        uint16_t unit = text[i];
        if (unit < 0x20u || (unit >= 0xd800u && unit <= 0xdfffu) ||
            unit == 0xfffeu || unit == 0xffffu)
            return 0;
    }
    return 1;
}

static int id_valid(const char *id)
{
    uint32_t n = 0u;
    while (n < FX_Z63_MENU2_ID_BYTES && id[n]) {
        char c = id[n];
        int ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                 c == '_' || c == '-' || c == '.';
        if (!ok)
            return 0;
        ++n;
    }
    return n > 0u && n < FX_Z63_MENU2_ID_BYTES;
}

int menu2_registry_validate(const FxZ63Menu2Row *row)
{
    if (!row || row->size != (uint32_t)sizeof(*row) ||
        row->version != FX_Z63_MENU2_VERSION || row->reserved ||
        row->visible > 1u || row->enabled > 1u)
        return 0;
    if (!id_valid(row->id))
        return 0;
    if (row->place < FX_Z63_MENU_PLACE_CAT_PHOTO ||
        row->place >= FX_Z63_MENU_PLACE_COUNT ||
        row->control < FX_Z63_MENU2_CONTROL_TOGGLE ||
        row->control > FX_Z63_MENU2_CONTROL_LIST)
        return 0;
    if (!text_valid(row->title_zh, FX_Z63_MENU2_TEXT_UTF16, 16u, 0) ||
        !text_valid(row->title_en, FX_Z63_MENU2_TEXT_UTF16, 16u, 0) ||
        !text_valid(row->help_zh, FX_Z63_MENU2_HELP_UTF16, 30u, 1) ||
        !text_valid(row->help_en, FX_Z63_MENU2_HELP_UTF16, 30u, 1))
        return 0;
    if (row->control == FX_Z63_MENU2_CONTROL_CHOICE) {
        if (row->option_count == 0u ||
            row->option_count > FX_Z63_MENU2_OPTIONS ||
            row->value >= row->option_count)
            return 0;
    } else if (row->control == FX_Z63_MENU2_CONTROL_STATUS) {
        if (row->option_count != 1u || row->value)
            return 0;
    } else if (row->control == FX_Z63_MENU2_CONTROL_LIST) {
        if (row->option_count ||
            (row->value != FX_Z63_MENU2_LIST_NO_SELECTION &&
             row->value >= FX_Z63_MENU2_LIST_MAX))
            return 0;
    } else if (row->option_count || row->value > 1u) {
        return 0;
    }
    for (uint32_t i = 0u; i < row->option_count; ++i)
        if (!text_valid(row->options[i], FX_Z63_MENU2_OPTION_UTF16, 12u, 0))
            return 0;
    return 1;
}

int menu2_registry_add(uint32_t owner, const FxZ63Menu2Row *row)
{
    if (!menu2_registry_validate(row) || row_count >= REGISTRY_ROWS)
        return 0;
    rows[row_count].owner = owner;
    rows[row_count].row = *row;
    ++row_count;
    return 1;
}

uint32_t menu2_registry_count(void)
{
    return row_count;
}

void menu2_registry_release_owner(uint32_t owner)
{
    uint32_t out = 0u;
    for (uint32_t i = 0u; i < row_count; ++i)
        if (rows[i].owner != owner)
            rows[out++] = rows[i];
    row_count = out;
}
