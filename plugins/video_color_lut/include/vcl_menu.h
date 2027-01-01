#ifndef M6GA_VCL_MENU_H
#define M6GA_VCL_MENU_H

#include "fenestra_z63_sdk.h"

enum {
    VCL_SUB_FILE = 0u,
    VCL_SUB_AUTO = 1u,
    VCL_SUB_LOOK = 2u,
    VCL_SUB_COUNT = 3u,
    VCL_FILE_LISTS = (1u << VCL_SUB_FILE) | (1u << VCL_SUB_LOOK),
};

#define VCL_GROUPS (FX_Z63_MENU2_LIST_MAX - 1u)
typedef struct {
    char names[VCL_GROUPS][FX_Z63_MENU2_LIST_LABEL_UTF16];
    uint32_t count;
} VclFolders;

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
typedef struct {
    uint8_t index[FX_Z63_MENU2_LIST_MAX];
    uint32_t total, selected;
} VclList;
void vcl_menu_list(VclList *list, uint32_t which, const char (*names)[64],
                   uint32_t files, uint32_t selected);
void vcl_menu_fill_file_chunk(FxZ63Menu2ListChunk *chunk, uint32_t handle,
                              const char (*names)[64], const VclList *list,
                              uint32_t offset, uint32_t which, uint32_t log_type);
#endif
