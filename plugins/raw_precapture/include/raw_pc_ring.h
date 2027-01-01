#ifndef M6GA_RAW_PC_RING_H
#define M6GA_RAW_PC_RING_H

#include <stddef.h>
#include <stdint.h>

/*
 * Bounded pin ledger for stock HE strips kept alive across the TDEC free.
 *
 * The stock release path has no reference count: it frees immediately.
 * Skipping that free is safe only while every pinned strip is accounted for:
 * a full ledger rejects the pin before the free is skipped, and each strip is
 * unpinned exactly once. Pure C; callers serialize access.
 */
enum { RAW_PC_RING_SLOTS = 8u };

typedef struct {
    uintptr_t strip;    /* Opaque strip handle; zero means free. */
    uint64_t tag;       /* Caller metadata, e.g. frame sequence. */
} raw_pc_pin_t;

typedef struct {
    raw_pc_pin_t pins[RAW_PC_RING_SLOTS];
    uint32_t used;
    uint32_t rejected;      /* Pins refused because the ledger was full. */
    uint32_t admitted;      /* RAW member reserved at stock mark. */
    uint32_t kept;          /* Strips retained past the stock TDEC free. */
    uint32_t published;     /* RAW descriptors published to the stock entry. */
    uint32_t refused;       /* Frames the selection or geometry check rejected. */
    uint32_t last_refused;  /* Why the last selected frame was refused. */
} raw_pc_ring_t;

typedef enum {
    RAW_PC_RING_OK = 0,
    RAW_PC_RING_DUPLICATE,
    RAW_PC_RING_FULL,
    RAW_PC_RING_INVALID,
} raw_pc_ring_result_t;

void raw_pc_ring_init(raw_pc_ring_t *ring);

/*
 * Pin a strip. OK: caller must skip the stock free. DUPLICATE: already
 * pinned, also skip the free (no double pin). FULL: ledger exhausted, caller
 * must let the stock free run so nothing leaks. INVALID is never pinned.
 */
raw_pc_ring_result_t raw_pc_ring_pin(raw_pc_ring_t *ring, uintptr_t strip,
                                     uint64_t tag);

/*
 * Unpin and return the strip handle so the caller can hand it to the stock
 * free path; returns zero when the strip was not pinned.
 */
uintptr_t raw_pc_ring_unpin(raw_pc_ring_t *ring, uintptr_t strip);
int raw_pc_ring_holds(const raw_pc_ring_t *ring, uintptr_t strip);

/* Monotonic diagnostic counters; saturate instead of wrapping. */
void raw_pc_ring_note_admitted(raw_pc_ring_t *ring);
void raw_pc_ring_note_kept(raw_pc_ring_t *ring);
void raw_pc_ring_note_published(raw_pc_ring_t *ring);
void raw_pc_ring_note_refused(raw_pc_ring_t *ring, uint32_t reason);

#endif
