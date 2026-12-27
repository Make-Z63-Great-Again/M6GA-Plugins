/* "camera.assets.font" version 1 wire ABI (matching M6GA-Fenestra z63_ext_abi.h).
 * Self-contained copy for portable plugins: no firmware addresses, no parent-dir includes.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#ifndef PORT_ASSETS_FONT_H
#define PORT_ASSETS_FONT_H
#include <stdint.h>

#define PORT_FONT_SERVICE "camera.assets.font"
#define PORT_FONT_VERSION 1u
#define PORT_FONT_CHUNK_MAX 512u
#define PORT_FONT_SLOT_ZH_CN 2u

enum {
    PORT_FONT_STATUS = 0u,
    PORT_FONT_ALLOC = 1u,
    PORT_FONT_WRITE = 2u,
    PORT_FONT_PREPARE = 3u,
    PORT_FONT_CLEAN = 4u,
    PORT_FONT_PUBLISH = 5u,
    PORT_FONT_FREE = 6u,
    PORT_FONT_RESTORE = 7u,
    PORT_FONT_FILE_OPEN = 8u,
    PORT_FONT_FILE_SIZE = 9u,
    PORT_FONT_FILE_READ = 10u,
    PORT_FONT_FILE_CLOSE = 11u,
    PORT_FONT_MATCH = 12u
};

/* Optional read-only comparison. Reply bit i matches retained handle i + 1. */
typedef struct { uint32_t file_size, offset; } PortFontMatch;
typedef struct { uint32_t handle, reserved; } PortFontHandle;
typedef struct { uint32_t bytes, reserved; } PortFontAlloc;
typedef struct { uint32_t handle, offset, size, reserved; } PortFontChunk;
typedef struct { uint32_t handle, hif_size, reserved, reserved2; } PortFontPrepare;
typedef struct { uint32_t file, offset, size, reserved; } PortFontRead;
typedef struct { uint32_t active, cache_count, handle, active_size; } PortFontStatus;

_Static_assert(sizeof(PortFontHandle) == 8u, "camera.assets.font handle ABI");
_Static_assert(sizeof(PortFontAlloc) == 8u, "camera.assets.font alloc ABI");
_Static_assert(sizeof(PortFontChunk) == 16u, "camera.assets.font chunk ABI");
_Static_assert(sizeof(PortFontPrepare) == 16u, "camera.assets.font prepare ABI");
_Static_assert(sizeof(PortFontRead) == 16u, "camera.assets.font read ABI");
_Static_assert(sizeof(PortFontStatus) == 16u, "camera.assets.font status ABI");

#endif
