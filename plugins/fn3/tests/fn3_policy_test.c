#include "fn3_policy.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    Fn3PolicyCfg cfg;
    uint32_t values[3] = {0x1234u, 0x5678u, 0x9abcu};
    uint8_t raw[sizeof(cfg)];
    fn3_cfg_build(&cfg, 1u, 7u, values);
    memcpy(raw, &cfg, sizeof(raw));
    Fn3PolicyCfg parsed;
    assert(fn3_cfg_parse(&parsed, raw, sizeof(raw)));
    assert(parsed.enabled == 1u && parsed.valid_mask == 7u);
    assert(parsed.values[0] == 0x1234u && parsed.values[1] == 0x5678u &&
           parsed.values[2] == 0x9abcu);
    raw[sizeof(raw) - 1u] ^= 1u;
    assert(!fn3_cfg_parse(&parsed, raw, sizeof(raw)));
    cfg.enabled = 2u;
    cfg.crc32 = fn3_crc32(&cfg, offsetof(Fn3PolicyCfg, crc32));
    assert(!fn3_cfg_parse(&parsed, (const uint8_t *)&cfg, sizeof(cfg)) && !parsed.enabled);
    uint8_t one = (uint8_t)'1';
    assert(fn3_cfg_parse(&parsed, &one, 1u) && parsed.enabled == 1u);
    assert(fn3_key_index(0x020015BFu) == 0 && fn3_key_index(0x0200182Du) == 1 &&
           fn3_key_index(0x020015CAu) == 2 && fn3_key_index(1u) < 0);
    puts("PASS fn3 config roundtrip and key routing");
    return 0;
}
