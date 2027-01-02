/* Local, opt-in camera.audio.record v1 operations. Standard opcodes and layouts unchanged. */
#ifndef NF018_H
#define NF018_H
#include <stdint.h>
enum { NF_QUERY = 0x4e01u, NF_SWITCH = 0x4e02u, NF_MAGIC = 0x3844464eu };
typedef struct { uint32_t magic, enable; } NfRequest;
enum { NF_MODE, NF_ZERO, NF_OVERSIZE, NF_FP, NF_BUFFER, NF_ALIGN, NF_PARTIAL,
       NF_FORMAT, NF_BUSY, NF_REASONS };
enum { NF_BINS = 11, NF_HISTORY = 8 };
/* Two words per value; keep alignment independent of host pointer size. */
typedef struct { uint32_t lo, hi; } NfWide;
typedef struct {
    NfWide input_peak, raw_peak, output_peak;  /* unsigned Q32.32; 1.0 = full scale */
    NfWide input_rail, output_rail, new_rail, overflow;
} NfChannel;
typedef struct {
    uint32_t magic, active, reason, takes;
    uint32_t blocks, filtered, refused, first_bytes, last_bytes, min_bytes, max_bytes;
    uint32_t bad_bytes, bad_mask, rejects[NF_REASONS], sizes[NF_BINS];
    uint32_t timed, last_us, max_us, sum_lo, sum_hi, over_budget;
    uint32_t pcm, aac, primary, secondary, low24, bare, aligned, bits16;
    uint32_t last_recorder, last_bits, last_low24, last_bare;
    NfWide frames;
    NfChannel channel[2];                     /* L, R; per-recording totals */
    NfWide protected_frames;                 /* linked stereo frames with gain below unity */
    uint32_t protected_blocks, max_reduction_q31, session, idle_ms;
    uint32_t sequence, take_session, first_ms, last_ms;
    NfWide peak_above_q32;
    struct {
        uint32_t blocks, max_us, over_budget;
        NfWide sum_us, frames;
    } cost[2]; /* index 1 if any frame was attenuated, including release */
} NfStatus;
_Static_assert(sizeof(NfStatus)==107u*4u,"NFD8");
#endif
