#ifndef NP3_CARD_H
#define NP3_CARD_H

#include "fenestra_sdk.h"
#include "np3_parse.h"

#define NP3_CARD_LIMIT 1024u
#define NP3_NAME_BYTES 60u

/* Keep one zero-initialized instance in module storage, off the EL0 stack.
 * Start a new operation only after the previous step returned a terminal result.
 * Use names after a successful scan, data/recipe only after a successful load. */
typedef struct {
    uint32_t count, truncated;
    char names[NP3_CARD_LIMIT][NP3_NAME_BYTES];
    uint8_t data[NP3_MAX_BYTES];
    uint32_t bytes;
    Np3Recipe recipe;

    /* Private. Directory sizes stay paired with names until the next scan. */
    uint16_t sizes[NP3_CARD_LIMIT];
    uint64_t handle;
    uint32_t op, pending, index, filled;
    FxResult result;
} Np3Card;

void np3_card_scan(Np3Card *card);
void np3_card_load(Np3Card *card, uint32_t index);

/* Caller holds z63.file v1 and the same client throughout. While FX_BUSY,
 * service other work only when client->pending is zero. Drain that work before
 * resuming. Cancellation is sticky; keep stepping until the close completes. */
FxResult np3_card_step(Np3Card *card, FxSdkClient *client, const FxServiceModule *api,
                       uint64_t binding, int cancel);

#endif
