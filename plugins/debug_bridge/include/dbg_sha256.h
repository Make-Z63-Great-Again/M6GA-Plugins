#ifndef DBG_SHA256_H
#define DBG_SHA256_H
#include <stdint.h>

typedef struct {
    uint32_t state[8];
    uint64_t bytes;
    uint32_t used;
    uint8_t tail[64];
} DbgSha256;

void dbg_sha256_init(DbgSha256 *s);
void dbg_sha256_update(DbgSha256 *s, const uint8_t *data, uint32_t len);
void dbg_sha256_final(const DbgSha256 *s, uint8_t out[32]);

#endif
