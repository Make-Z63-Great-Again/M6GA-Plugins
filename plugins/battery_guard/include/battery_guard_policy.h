/* battery_guard: what it decides and shows. No service calls, no camera. */
#ifndef BATTERY_GUARD_POLICY_H
#define BATTERY_GUARD_POLICY_H
#include <stdint.h>

enum { BG_CHOICES = 4, BG_RECORD_BYTES = 248, BG_TEXT = 16 };

/* the percentage below which writing stops, for menu choice 0..3; 0: never */
uint32_t bg_floor(uint32_t choice);

/* the saved record; a record that is not ours reads as choice 0 (off) */
void bg_pack(uint32_t choice, uint8_t out[BG_RECORD_BYTES]);
uint32_t bg_unpack(const uint8_t in[BG_RECORD_BYTES]);

typedef enum { BG_SUPPLY_UNKNOWN, BG_SUPPLY_BATTERY, BG_SUPPLY_EXTERNAL } BgSupply;
/* the text of the status row; percent is used for a battery only */
void bg_status(BgSupply supply, uint32_t percent, int held, int unsaved, uint16_t out[BG_TEXT]);
#endif
