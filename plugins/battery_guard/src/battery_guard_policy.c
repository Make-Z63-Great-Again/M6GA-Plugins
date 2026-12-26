#include "battery_guard_policy.h"

uint32_t bg_floor(uint32_t choice)
{
    return choice < (uint32_t)BG_CHOICES ? choice * 10u : 0u;
}

static uint8_t sum(const uint8_t *p)
{
    uint32_t s = 0x5au;
    for (uint32_t i = 0u; i < 6u; ++i) s = s * 31u + p[i];
    return (uint8_t)(s ^ (s >> 8));
}

/* "BATG", version 1, choice, checksum, zeros */
void bg_pack(uint32_t choice, uint8_t out[BG_RECORD_BYTES])
{
    for (uint32_t i = 0u; i < (uint32_t)BG_RECORD_BYTES; ++i) out[i] = 0u;
    out[0] = 'B'; out[1] = 'A'; out[2] = 'T'; out[3] = 'G'; out[4] = 1u;
    out[5] = (uint8_t)(choice < (uint32_t)BG_CHOICES ? choice : 0u);
    out[6] = sum(out);
}

uint32_t bg_unpack(const uint8_t in[BG_RECORD_BYTES])
{
    if (in[0] != 'B' || in[1] != 'A' || in[2] != 'T' || in[3] != 'G' || in[4] != 1u ||
        in[5] >= BG_CHOICES || in[6] != sum(in))
        return 0u;
    return in[5];
}

void bg_status(BgSupply supply, uint32_t percent, int held, int unsaved, uint16_t out[BG_TEXT])
{
    static const uint16_t external[] = u"外接供电", unknown[] = u"未知", stopped[] = u" 已停写", kept[] = u" 未保存";
    uint32_t n = 0u;
    if (supply == BG_SUPPLY_BATTERY && percent <= 100u) {
        if (percent == 100u) out[n++] = u'1';
        if (percent >= 10u) out[n++] = (uint16_t)(u'0' + percent / 10u % 10u);
        out[n++] = (uint16_t)(u'0' + percent % 10u);
        out[n++] = u'%';
    } else {
        const uint16_t *s = supply == BG_SUPPLY_EXTERNAL ? external : unknown;
        while (*s) out[n++] = *s++;
    }
    const uint16_t *s = unsaved ? kept : held ? stopped : 0;
    while (s && *s) out[n++] = *s++;
    while (n < (uint32_t)BG_TEXT) out[n++] = 0u;
}
