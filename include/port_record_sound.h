/* "camera.audio.record" version 1: changes the sound of movies before the camera encodes it.
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * The camera hands its sound processor a new portion about every 21 ms. A portable module may run later than that, so
 * the work on the samples is the Port's: it owns the places where the recorder copies a portion into the sound
 * processor's input, and changes the copy before the processor starts. The plugin only says what it wants.
 *
 * Order of the steps: channels, low cut, gain. The gain has a limiter just under full scale. Sound of movies being
 * played, the camera's level display and the headphones are not touched. With everything at zero, and when the plugin
 * stops, faults or closes the binding, the Port puts the camera's own instructions back and recordings are unchanged.
 * A format the Port does not know is left as it is and reported in `refused`.
 *
 * All messages are little endian, without pointers; reserved fields are zero. */
#ifndef PORT_RECORD_SOUND_H
#define PORT_RECORD_SOUND_H
#include <stdint.h>
#define RECORD_NAME "camera.audio.record"
#define RECORD_VERSION 1u
enum {
    RECORD_STATUS = 1u,          /* no data. Reply: RecordStatus */
    RECORD_SET,                  /* RecordSet, used from the next portion on. Reply: RecordStatus.
                                    FX_ARGUMENT: a value this Port does not offer (nothing changes);
                                    FX_STATE: not installed, see `reason` */
    RECORD_TAKE                  /* uint32_t number[2] = {recording number from 1, 0}. Reply: RecordTake; FX_EMPTY when
                                    it is not kept any more (the Port keeps at least the last 8) or not there yet */
};
enum { RECORD_AS_IS = 0u, RECORD_LEFT, RECORD_RIGHT, RECORD_MIXED, RECORD_SWAPPED };   /* LEFT: left on both sides */
enum { RECORD_READY = 0u, RECORD_TAKEN, RECORD_FAILED };
typedef struct {
    uint32_t channels;           /* RECORD_AS_IS... */
    uint32_t low_cut_hz;         /* 0 off, 80, 120, 200: 24 dB per octave */
    uint32_t gain_db;            /* 0 off, 6, 12, 18 */
    uint32_t reserved;
} RecordSet;
typedef struct {
    RecordSet set;               /* in use */
    uint32_t reason;             /* RECORD_READY... */
    uint32_t takes;              /* recordings changed since the camera started */
    uint32_t recording;          /* 1: a portion was changed in the last two seconds */
    uint32_t refused;            /* 1: the last recording had a format this Port does not change */
} RecordStatus;
/* one recording, to check on a camera what its sound looks like; no more of the sound than 8 samples */
typedef struct {
    uint32_t number, encoder;    /* encoder: 1 AAC, 2 linear PCM */
    uint32_t recorder;           /* 1 the movie recorder, 2 the camera's second recorder */
    uint32_t portion_bytes, portions;
    uint32_t sample_bits;        /* 16; or 32 with ... */
    uint32_t low24, bare;        /* ... 24 bits in the low part, their top byte always 0 */
    uint32_t slowest_us;
    int32_t head[8];             /* the first samples of the first portion with sound */
    uint32_t mean[4];            /* mean size of every 1st..4th sample: shows the channel layout */
    RecordSet set;               /* used for its last portion */
    uint32_t reserved[3];
} RecordTake;
_Static_assert(sizeof(RecordSet) == 16u && sizeof(RecordStatus) == 32u && sizeof(RecordTake) == 112u, "camera.audio.record v1");
#endif
