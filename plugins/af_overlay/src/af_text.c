#include "af_text.h"

#include <stddef.h>

static const AfTextEntry hans[] = {
    {0u, u"单点 AF 主体叠加: 关闭"}, {1u, u"单点 AF 主体叠加: 开启"},
    {2u, u"单点 AF 主体叠加"},
    {3u, u"✓ 关闭"}, {4u, u"关闭"}, {5u, u"✓ 开启"}, {6u, u"开启"},
    {7u, u"返回"}, {8u, u"单点 AF 主体叠加"},
    {9u, u"单点AF时在屏幕叠加主体识别框"},
};

static const AfTextEntry hant[] = {
    {0u, u"單點 AF 主體疊加: 關閉"}, {1u, u"單點 AF 主體疊加: 開啟"},
    {2u, u"單點 AF 主體疊加"},
    {3u, u"✓ 關閉"}, {4u, u"關閉"}, {5u, u"✓ 開啟"}, {6u, u"開啟"},
    {7u, u"返回"}, {8u, u"單點 AF 主體疊加"},
    {9u, u"單點AF時疊加主體識別框"},
};

const AfTextEntry *af_text_entries(uint32_t language, uint32_t *count)
{
    if (count)
        *count = (uint32_t)(sizeof(hans) / sizeof(hans[0]));
    return language == 1u ? hant : hans;
}
