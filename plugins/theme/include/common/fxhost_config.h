/* Sizes of this plugin's own memory (part of its image; a portable module gets no other). See fxhost.c.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#define FXH_STACK_BYTES 24576u
#define FXH_ARENA_BYTES 64u              /* nothing is allocated: a theme goes through one 16 KiB buffer in pieces */
#define FXH_LOG_BYTES 4096u
