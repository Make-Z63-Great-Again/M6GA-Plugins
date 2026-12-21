#ifndef M6GA_H265_QUALITY_SERVICE_H
#define M6GA_H265_QUALITY_SERVICE_H

#include "fenestra_z63_sdk.h"

/* Compatibility names used by the existing module tests and UI state
 * machine; the wire layout is owned by the public SDK header. */
#define FX_H265_QUALITY_BINDING FX_Z63_H265_QUALITY_BINDING
#define FX_H265_QUALITY_VERSION FX_Z63_H265_QUALITY_VERSION
enum {
    FX_H265_QUALITY_STATUS = FX_Z63_H265_STATUS,
    FX_H265_QUALITY_SET = FX_Z63_H265_SET,
    FX_H265_QUALITY_CLEAR = FX_Z63_H265_CLEAR,
};
typedef FxZ63H265QualityStatus FxH265QualityStatus;
typedef FxZ63H265QualitySet FxH265QualitySet;

#endif
