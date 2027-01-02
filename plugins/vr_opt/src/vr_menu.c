/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
#include "vr_menu.h"

const VrRow vr_row = {
    .size = sizeof(VrRow), .version = 2u, .id = "vr_opt.status",
    .place = VR_ASSIST, .control = VR_STATUS, .order = 111,
    .title_zh = u"防抖状态", .title_en = u"VR status",
    .help_zh = u"最近为上次取景结果。恢复异常请停止拍摄并关机。",
    .help_en = u"Last = previous photo view.",
    .options = {u"等待照片取景"}, .option_count = 1u, .visible = 1u, .enabled = 1u
};

static const uint16_t labels[MSG_COUNT][16] = {
    [MSG_WAIT] = u"等待照片取景", [MSG_OFF] = u"请选择 Normal",
    [MSG_SPORT] = u"运动模式暂停", [MSG_VIDEO] = u"视频暂停",
    [MSG_PREPARE] = u"准备中", [MSG_STILL] = u"慢门保持",
    [MSG_HOLD] = u"保持", [MSG_FREE] = u"原厂参数",
    [MSG_LAST_STILL] = u"最近 慢门保持", [MSG_LAST_HOLD] = u"最近 保持",
    [MSG_LAST_FREE] = u"最近 原厂参数", [MSG_RESTORE] = u"正在恢复",
    [MSG_OCCUPIED] = u"防抖服务占用", [MSG_PAUSE] = u"已暂停",
    [MSG_CHECK] = u"检查中", [MSG_UNSUPPORTED] = u"参数不匹配",
    [MSG_ERROR] = u"异常 请重新开启", [MSG_UNCERTAIN] = u"恢复未确认 请关机",
    [MSG_SHIFT] = u"像素位移暂停"
};

void vr_update(VrUpdate *u, uint32_t handle, VrMessage message)
{
    *u = (VrUpdate){.handle=handle, .visible=1u, .enabled=1u};
    for (unsigned i=0; i<16u; ++i) u->options[0][i] = labels[message][i];
}
