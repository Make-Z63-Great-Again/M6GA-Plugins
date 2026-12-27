/* Sizes of this plugin's own memory (part of its image; a portable module gets no other). See fxhost.c.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#define FXH_STACK_BYTES 16384u
#define FXH_ARENA_BYTES 64u
#define FXH_LOG_BYTES 256u /* Five labels, five decimal uint64 values and CRLF fit in 143 bytes. */

