/* The guide's two kinds of files: VRPARn.DAT (the chip's parameters before a change) and GUIDEn.DAT (a record).
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#ifndef GUIDE_RECORD_H
#define GUIDE_RECORD_H
#include "guide_motion.h"

enum { GR_OPEN = -21, GR_WRITE = -22, GR_FULL = -23, GR_READ = -24, GR_READ_ONLY = -25 };
/* both: the number n in the file's name, 0..99, the first not used yet, never over an old file; or GR_... */
int32_t record_parameters(uint64_t service, const SgStatus *s);
int32_t record_save(uint64_t service, const SgStatus *s, const struct motion *m);

#define GR_FRONT 6656u                  /* the note, the state page, the chip looks and the sensor positions */
void record_front(uint8_t out[GR_FRONT], const SgStatus *s, const struct motion *m);
#endif
