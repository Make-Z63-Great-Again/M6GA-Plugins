#include "wav_text.h"

#include <stddef.h>

static const WavTextEntry hans[] = {
    {0u, u"卡内 WAV 快门声"},
    {1u, u"卡内 WAV: 关闭"}, {2u, u"卡内 WAV: 1"},
    {3u, u"卡内 WAV: 2"}, {4u, u"卡内 WAV: 3"}, {5u, u"卡内 WAV: 4"},
    {6u, u"✓ 关闭"}, {7u, u"关闭"},
    {8u, u"✓ WAV 1"}, {9u, u"WAV 1"},
    {10u, u"✓ WAV 2"}, {11u, u"WAV 2"},
    {12u, u"✓ WAV 3"}, {13u, u"WAV 3"},
    {14u, u"✓ WAV 4"}, {15u, u"WAV 4"},
    {16u, u"自定义快门声"},
    {17u, u"卡内WAV1-4做快门声，音量可选"},
};

static const WavTextEntry hant[] = {
    {0u, u"卡內 WAV 快門聲"},
    {1u, u"卡內 WAV: 關閉"}, {2u, u"卡內 WAV: 1"},
    {3u, u"卡內 WAV: 2"}, {4u, u"卡內 WAV: 3"}, {5u, u"卡內 WAV: 4"},
    {6u, u"✓ 關閉"}, {7u, u"關閉"},
    {8u, u"✓ WAV 1"}, {9u, u"WAV 1"},
    {10u, u"✓ WAV 2"}, {11u, u"WAV 2"},
    {12u, u"✓ WAV 3"}, {13u, u"WAV 3"},
    {14u, u"✓ WAV 4"}, {15u, u"WAV 4"},
    {16u, u"自定快門聲"},
    {17u, u"卡上WAV1-4做快門聲，音量可選"},
};

const WavTextEntry *wav_text_entries(uint32_t language, uint32_t *count)
{
    if (count)
        *count = (uint32_t)(sizeof(hans) / sizeof(hans[0]));
    return language == 1u ? hant : hans;
}
