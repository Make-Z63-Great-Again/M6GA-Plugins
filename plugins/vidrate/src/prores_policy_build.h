#ifndef RWPR_POLICY_BUILD_H
#define RWPR_POLICY_BUILD_H
#include "record.h"
/* Fills the version 3 policy record to send with FX_Z63_PRO_RES_POLICY. `grades`
 * is a mask of 1 << grade; HQ is always included, unknown bits are ignored. */
void rwpr_build_policy(RwprPolicyRecord *out, uint32_t grades);
#endif
