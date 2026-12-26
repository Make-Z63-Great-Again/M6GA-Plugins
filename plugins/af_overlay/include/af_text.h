#ifndef M6GA_AF_OVERLAY_TEXT_H
#define M6GA_AF_OVERLAY_TEXT_H

#include <stdint.h>

typedef struct {
    uint32_t slot;
    const uint16_t *text;
} AfTextEntry;

const AfTextEntry *af_text_entries(uint32_t language, uint32_t *count);

#endif
