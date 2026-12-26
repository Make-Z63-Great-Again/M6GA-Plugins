#include "raw_pc_ring.h"

void raw_pc_ring_init(raw_pc_ring_t *ring)
{
    uint32_t i;
    if (!ring)
        return;
    ring->used = 0u;
    ring->rejected = 0u;
    ring->admitted = 0u;
    ring->kept = 0u;
    ring->published = 0u;
    ring->refused = 0u;
    ring->last_refused = 0u;
    for (i = 0u; i < RAW_PC_RING_SLOTS; ++i) {
        ring->pins[i].strip = 0u;
        ring->pins[i].tag = 0u;
    }
}

raw_pc_ring_result_t raw_pc_ring_pin(raw_pc_ring_t *ring, uintptr_t strip,
                                     uint64_t tag)
{
    uint32_t i;
    if (!ring || !strip)
        return RAW_PC_RING_INVALID;
    for (i = 0u; i < RAW_PC_RING_SLOTS; ++i) {
        if (ring->pins[i].strip == strip)
            return RAW_PC_RING_DUPLICATE;
    }
    for (i = 0u; i < RAW_PC_RING_SLOTS; ++i) {
        if (ring->pins[i].strip == 0u) {
            ring->pins[i].strip = strip;
            ring->pins[i].tag = tag;
            ++ring->used;
            return RAW_PC_RING_OK;
        }
    }
    if (ring->rejected != UINT32_MAX)
        ++ring->rejected;
    return RAW_PC_RING_FULL;
}

uintptr_t raw_pc_ring_unpin(raw_pc_ring_t *ring, uintptr_t strip)
{
    uint32_t i;
    if (!ring || !strip)
        return 0u;
    for (i = 0u; i < RAW_PC_RING_SLOTS; ++i) {
        if (ring->pins[i].strip == strip) {
            ring->pins[i].strip = 0u;
            ring->pins[i].tag = 0u;
            --ring->used;
            return strip;
        }
    }
    return 0u;
}

int raw_pc_ring_holds(const raw_pc_ring_t *ring, uintptr_t strip)
{
    uint32_t i;
    if (!ring || !strip)
        return 0;
    for (i = 0u; i < RAW_PC_RING_SLOTS; ++i) {
        if (ring->pins[i].strip == strip)
            return 1;
    }
    return 0;
}

void raw_pc_ring_note_admitted(raw_pc_ring_t *ring)
{
    if (ring && ring->admitted != UINT32_MAX)
        ++ring->admitted;
}

void raw_pc_ring_note_kept(raw_pc_ring_t *ring)
{
    if (ring && ring->kept != UINT32_MAX)
        ++ring->kept;
}

void raw_pc_ring_note_published(raw_pc_ring_t *ring)
{
    if (ring && ring->published != UINT32_MAX)
        ++ring->published;
}

void raw_pc_ring_note_refused(raw_pc_ring_t *ring, uint32_t reason)
{
    if (!ring)
        return;
    if (ring->refused != UINT32_MAX)
        ++ring->refused;
    ring->last_refused = reason;
}
