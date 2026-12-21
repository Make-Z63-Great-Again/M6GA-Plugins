#ifndef M6GA_CFGMENU_FXMC_H
#define M6GA_CFGMENU_FXMC_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CFGMENU_FXMC_BYTES 24u
#define CFGMENU_FXMC_VERSION 1u

typedef struct {
    uint32_t master_on;
    uint64_t enabled_mask;
} cfgmenu_fxmc_config_t;

uint32_t cfgmenu_crc32(const uint8_t *data, size_t bytes);

/*
 * Little-endian record, 24 bytes total:
 *   0..3   magic "FXMC"
 *   4..7   version (1)
 *   8..11  master_on (0 or 1)
 *   12..19 enabled_mask (64-bit, keyed by gate registration slot)
 *   20..23 IEEE CRC32 over bytes 0..19
 */
int cfgmenu_fxmc_encode(const cfgmenu_fxmc_config_t *config,
                        uint8_t out[CFGMENU_FXMC_BYTES]);
int cfgmenu_fxmc_decode(const uint8_t in[CFGMENU_FXMC_BYTES],
                        cfgmenu_fxmc_config_t *out);

#ifdef __cplusplus
}
#endif

#endif /* M6GA_CFGMENU_FXMC_H */
