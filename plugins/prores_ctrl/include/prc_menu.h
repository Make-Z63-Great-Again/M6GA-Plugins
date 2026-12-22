#ifndef M6GA_PRC_MENU_H
#define M6GA_PRC_MENU_H

#include "fenestra_z63_sdk.h"

/*
 * The plugin's only menu row: a mirror of the ProRes grade on the camera's
 * own Video file type page. Pure descriptor builders, no service calls.
 */
void prc_menu_fill_grade(FxZ63Menu2Row *row, uint32_t value);
void prc_menu_update_grade(FxZ63Menu2Update *change, uint32_t handle,
                           uint32_t value, uint32_t enabled);

#endif
