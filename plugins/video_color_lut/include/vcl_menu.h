#ifndef M6GA_VCL_MENU_H
#define M6GA_VCL_MENU_H

#include "fenestra_z63_sdk.h"

void vcl_menu_fill_log(FxZ63Menu2Row *row, uint32_t value);
void vcl_menu_update_log(FxZ63Menu2Update *change, uint32_t handle,
                         uint32_t value);
void vcl_menu_fill_va(FxZ63Menu2Row *row, uint32_t value);
void vcl_menu_update_va(FxZ63Menu2Update *change, uint32_t handle,
                        uint32_t value);

#endif
