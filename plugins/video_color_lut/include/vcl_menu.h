#ifndef M6GA_VCL_MENU_H
#define M6GA_VCL_MENU_H

#include "fenestra_z63_sdk.h"

enum {
    VCL_SUB_FILE = 0u,
    VCL_SUB_STRENGTH = 1u,
    VCL_SUB_KIND = 2u,
    VCL_SUB_ROUTE = 3u,
    VCL_SUB_PHOTO = 4u,
    VCL_SUB_COUNT = 5u,
};

void vcl_menu_fill_gate(FxZ63Menu2Row *row, uint32_t on);
void vcl_menu_update_gate(FxZ63Menu2Update *change, uint32_t handle,
                          uint32_t on);
void vcl_menu_fill_log(FxZ63Menu2Row *row, uint32_t value);
void vcl_menu_update_log(FxZ63Menu2Update *change, uint32_t handle,
                         uint32_t value);
void vcl_menu_fill_va(FxZ63Menu2Row *row, uint32_t value);
void vcl_menu_update_va(FxZ63Menu2Update *change, uint32_t handle,
                        uint32_t value);
void vcl_menu_fill_lut_page(FxZ63Menu2Row *row);
void vcl_menu_fill_sub(FxZ63Menu2Row *row, uint32_t which, uint32_t value);
void vcl_menu_update_sub(FxZ63Menu2Update *change, uint32_t which,
                         uint32_t handle, uint32_t value);
void vcl_menu_fill_file_chunk(FxZ63Menu2ListChunk *chunk, uint32_t handle,
                              const char (*names)[64], uint32_t file_count,
                              uint32_t selected_file_idx, uint32_t offset);
uint32_t vcl_menu_strength_to_idx(uint32_t strength);
uint32_t vcl_menu_idx_to_strength(uint32_t idx);

#endif
