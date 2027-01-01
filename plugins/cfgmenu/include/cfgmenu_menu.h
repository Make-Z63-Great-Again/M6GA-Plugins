#ifndef M6GA_CFGMENU_MENU_H
#define M6GA_CFGMENU_MENU_H

#include "fenestra_z63_sdk.h"

void cfgmenu_menu_row(FxZ63Menu2Row *row, uint32_t value);
void cfgmenu_ext_row(FxZ63Menu2Row *row, uint32_t value);
void cfgmenu_menu_update(FxZ63Menu2Update *change, uint32_t handle,
                         uint32_t value);

#endif
