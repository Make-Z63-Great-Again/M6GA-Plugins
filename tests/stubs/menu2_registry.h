#ifndef M6GA_TEST_MENU2_REGISTRY_H
#define M6GA_TEST_MENU2_REGISTRY_H

#include "fenestra_z63_sdk.h"

int menu2_registry_validate(const FxZ63Menu2Row *row);
int menu2_registry_add(uint32_t owner, const FxZ63Menu2Row *row);
uint32_t menu2_registry_count(void);
void menu2_registry_release_owner(uint32_t owner);

#endif
