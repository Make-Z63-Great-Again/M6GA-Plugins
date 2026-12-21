# photo_tools

Z6III C2.01 照片工具的纯业务逻辑：画幅与 SDR HEIF 门控、宽幅裁切几何、
2.39:1 / 65:24 Route B 私有选区、编码源描述符校验、LiveView 和 AF 映射。

- 插件 ID：`photo_tools`，产物 `photo_tools.wlm` /
  `photo_tools.manifest.json`。
- 默认状态：**关闭**（`switch.default=false`）；关闭时保持原厂画幅、
  格式和取景路径。
- 不含裸固件地址、`*_routes.S`、固件写入原语、原子锁、分配器或卡 I/O。

## 依赖的 SDK 服务

- `z63.photo.tools`：画幅、SDR/HEIF 偏好、RAW 不裁切状态及 Route B 独立
  缓冲租约；Port 负责原厂设置读写、请求对象校验、指针临时替换和恢复。
- `z63.menu`：照片画幅 / Tone mode 页面与行的注册和回调派发。
- `z63.gate`：总开关、`photo_tools` 分项、原厂前像、普通照片模式和录制
  忙状态。

## 目录

- `include/photo_tools_policy.h` / `src/photo_tools_policy.c`：纯 C11 策略，
  只依赖标准整数和内存操作，可直接在 host 编译测试。
- `src/module.c`：WLM 入口占位，声明三项服务，不持有地址。
- `plugin.json`：`m6ga.plugin/v1` 清单。

## 从 Fenestra 9085628 提取的规则

来源：`src/platform/z63_c201/photo_tools.c`、`photo_tools.h` 及它依赖的
`photo_roi.c`、`photo_roi.h` 纯几何子集。

- 原厂可写画幅只有 FX(0)、DX(1)、16:9(4)、1:1(8)。已退役的
  4:3(2)、2.39:1(3)、65:24(6) 永不写给原厂 ImageFrame；非法值返回参数
  错误，退役值返回能力错误。
- SDR/HEIF 偏好只有在功能开启、SDR 路线 wired、前像通过、普通照片模式、
  未录制、Tone 回读为 SDR、画幅为原厂档且 RAW 不裁切关闭时生效。
  仅把原厂 JPEG 模式 0 映射为 HEIF 模式 1，combo 仅接受 0/3；编码链还
  要求 DCF type=1 且 container job=3，否则原样回退。
- RAW 不裁切和宽幅私有选区不写原厂画幅设置。Route B 只接受私有的
  2.39:1 / 65:24，不要求 evidence 位；关闭、前像失败、录制中、锁冲突或
  已有未回收缓冲时 fail-closed。
- 全帧基线是 6048×4032，传感器基线原点 (8,4)。2.39:1 ROI 为
  6048×2528、y=752；65:24 ROI 为 6048×2232、y=900；宽高按 8 像素边界
  居中取整。
- 平面裁剪检查子采样、行跨、偏移、容量、地址溢出和源/目标重叠；
  4:2:2 紧排裁切返回输出高度，失败返回 0 并保留原厂路径。
- Route B JPEG/HEIF 源描述符必须匹配 6048×4032 两对宽高、原点 (8,4)、
  行跨相等、32 字节对齐的 JPEG 或 1.5 字节/像素 HEIF 行跨，以及非零且
  足以容纳整帧的基址/末端。独立缓冲逐行复制 ROI，描述符副本只改输出
  宽高、原点 (0,0) 与缓冲边界，其余 40 字节保持。
- LiveView 在偶数化后的显示窗口内按 ROI 比例适配，stride 保持原窗口
  宽度；AF 四角按全帧 8.8 定点域校验、平移并夹到 ROI 内，越域时保持
  stock 输出；AF 框只保留 ROI 内的有效半径与中心。

## 构建与测试

- 入口：`src/module.c` 导出 `fenestra_module_entry`；构建使用
  `scripts/build_plugin.py photo_tools --compile`，需要 `FENESTRA_SDK_DIR`
  指向导出的 SDK 头目录。
- Host 测试：`python tests/run_tests.py`，自动编译并运行
  `tests/photo_tools_policy_test.c`，不生成仓库内构建产物。

## 验收边界

当前仅通过 host 单元测试、清单校验与脱敏检查；未用 SDK 编译 WLM、未跑
QEMU、未上真机。请求/作业内存布局、固件前像钩子、独立缓冲分配与回收、
菜单接线、真实 JPEG/HEIF 裁切、LiveView、AF 和写入回读仍需 Port/SDK
及真机验收。
