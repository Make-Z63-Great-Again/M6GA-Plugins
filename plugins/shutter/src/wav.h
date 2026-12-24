/* 48 kHz, 16 bit, stereo WAV files.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#ifndef WAV_H
#define WAV_H
#include <stdint.h>
#include "host.h"
/* Loads a file into pcm[0..cap), longer sounds are cut. The number of bytes, a multiple of 192 (1 ms), or
   -1 not there, -2 not a WAV file, -3 not PCM 48 kHz 16 bit stereo, -4 no sound in it, -5 read error */
int64_t wav_load(const struct host *a, const char *path, uint8_t *pcm, uint32_t cap);
#endif
