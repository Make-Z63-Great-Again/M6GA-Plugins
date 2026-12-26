#ifndef M6GA_FN3_POLICY_H
#define M6GA_FN3_POLICY_H
#include <stddef.h>
#include <stdint.h>

#define FN3_KEY_F2 UINT32_C(0x020015BF)
#define FN3_KEY_F3 UINT32_C(0x0200182D)
#define FN3_KEY_G2 UINT32_C(0x020015CA)

typedef struct {
    uint8_t magic[8];
    uint8_t enabled, valid_mask, reserved[2];
    uint32_t values[3];
    uint32_t crc32;
} Fn3PolicyCfg;
_Static_assert(sizeof(Fn3PolicyCfg) == 28u, "FN3.CFG record layout");
uint32_t fn3_crc32(const void *data, size_t bytes);
int fn3_cfg_parse(Fn3PolicyCfg *out, const uint8_t *raw, uint32_t bytes);
void fn3_cfg_build(Fn3PolicyCfg *out, uint32_t enabled, uint32_t valid_mask,
                   const uint32_t values[3]);
int fn3_key_index(uint32_t key);
#endif
