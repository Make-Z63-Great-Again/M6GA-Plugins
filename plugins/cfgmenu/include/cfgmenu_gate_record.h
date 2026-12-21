#ifndef M6GA_CFGMENU_GATE_RECORD_H
#define M6GA_CFGMENU_GATE_RECORD_H

#include "cfgmenu_fxmc.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CFGMENU_GATE_RECORD_BYTES 24u
#define CFGMENU_GATE_RECORD_V2_BYTES 20u
#define CFGMENU_GATE_RECORD_V1_BYTES 16u
/* Legacy FXGT1 migration mask: low 25 bits with bit 21 cleared. */
#define CFGMENU_GATE_LEGACY_DEFAULT_MASK \
    (((UINT64_C(1) << 25) - UINT64_C(1)) & ~(UINT64_C(1) << 21))

/*
 * Legacy GATE.CFG (FXGT1/2/3/4) codec migrated from the Port.
 * FXGT4 is 24 bytes: magic[8], master(u32), mask_lo(u32), mask_hi(u32),
 * CRC32(first 20 bytes). FXGT3 keeps the same layout without the developer
 * mode pair; FXGT2 is 20 bytes (32-bit mask); FXGT1 is 16 bytes (master only,
 * fixed migration mask). Little-endian throughout.
 */
int cfgmenu_gate_record_encode(uint8_t out[CFGMENU_GATE_RECORD_BYTES],
                               int master_on, uint64_t enabled_mask);
int cfgmenu_gate_record_decode(const uint8_t *raw, size_t bytes,
                               cfgmenu_fxmc_config_t *out);

typedef struct {
    const char *id;
    uint32_t slot;
} cfgmenu_catalog_slot_t;

/*
 * Package-era MODULES.CFG fallback parser: "master=0|1" plus
 * "<catalog id>=1" lines, keyed by registration slot. Missing keys keep
 * master=1 and mask=0. Unknown keys are ignored.
 */
int cfgmenu_modules_cfg_parse(const char *text, size_t bytes,
                              const cfgmenu_catalog_slot_t *slots,
                              size_t slot_count,
                              cfgmenu_fxmc_config_t *out);

#ifdef __cplusplus
}
#endif

#endif /* M6GA_CFGMENU_GATE_RECORD_H */
