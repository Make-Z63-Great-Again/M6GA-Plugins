#ifndef VCL_ALIAS_H
#define VCL_ALIAS_H
#include <stdint.h>

#define VCL_ALIAS_MAX_BYTES 8192u
#define VCL_ALIAS_PATH "LUTS\\names.json"

/* Optional display text only. The original relative path always identifies a LUT. */
int vcl_alias_load(const uint8_t *data, uint32_t bytes);
const char *vcl_alias_get(uint32_t log_type, const char *relative_path);
#endif
