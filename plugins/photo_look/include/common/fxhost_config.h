/* Sizes of this plugin's own memory (part of its image; a portable module gets no other). See fxhost.c.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#define FXH_STACK_BYTES 32768u
#define FXH_ARENA_BYTES 64u              /* not used: the big tables are static */
#define FXH_LOG_BYTES 6144u
#define FXH_SIMD 1                       /* the module is built with "simd": true */
