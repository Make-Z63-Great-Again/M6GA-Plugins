#ifndef M6GA_PHOTO_TOOLS_PROTOCOL_H
#define M6GA_PHOTO_TOOLS_PROTOCOL_H

#include <stdint.h>

/* Stable catalog identity and FX_EVENT_ACTION commands used on z63 C2.01. */
#define PT_CATALOG_FEATURE_ID UINT32_C(21)

#define PT_MENU_VALUE_AREA_MASK UINT32_C(0xff)
#define PT_MENU_VALUE_SDR_HEIF (UINT32_C(1) << 8)
#define PT_MENU_VALUE_RAW_UNCROPPED (UINT32_C(1) << 9)
#define PT_MENU_VALUE_ROUTEB_ACTIVE (UINT32_C(1) << 10)

enum {
    PT_ACTION_SDR_JPEG = 1,
    PT_ACTION_SDR_HEIF = 2,
    PT_ACTION_AREA_FX = 3,
    PT_ACTION_AREA_DX = 4,
    PT_ACTION_AREA_16_9 = 5,
    PT_ACTION_AREA_1_1 = 6,
    PT_ACTION_RAW_TOGGLE = 7,
    PT_ACTION_RESTORE = 8,
    PT_ACTION_WIDE_239 = 9,
    PT_ACTION_WIDE_6524 = 10,
    PT_ACTION_AREA_ENTER = 11,
    PT_ACTION_WIDE_OFF = 12     /* back to the stock FX frame */
};

static inline uint32_t pt_protocol_menu_value(uint32_t area, int sdr_heif,
                                               int raw_uncropped,
                                               int routeb_active) {
    uint32_t value = area & PT_MENU_VALUE_AREA_MASK;
    if (sdr_heif) value |= PT_MENU_VALUE_SDR_HEIF;
    if (raw_uncropped) value |= PT_MENU_VALUE_RAW_UNCROPPED;
    if (routeb_active) value |= PT_MENU_VALUE_ROUTEB_ACTIVE;
    return value;
}

#endif
