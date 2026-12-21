# photo_enhance

Z6III C2.01 照片增强及照片几何/元数据决策的纯业务策略模块（阶段 3 拆出，
WLM 入口仍为占位）。

- 插件 ID：`photo_enhance`，产物 `photo_enhance.wlm` /
  `photo_enhance.manifest.json`。
- 默认状态：**关闭**（`switch.default=false`），关闭时保持原厂路径。
- 目标：Nikon Z6III C2.01；来源固定为 M6GA-Fenestra 提交 `9085628`，
  最低 BOOT/Port 服务组合尚未实测。
- 预期菜单（后续接线）：照片拍摄 > 照片增强；延时曝光平滑 关闭/柔和/强，
  长曝暗电流门限 标准/扩展。配置记录仍是 16 字节 `PHOTOENH.CFG` 格式，
  实际路径与读写由 Port/`card.files` 负责。
- 冲突：不声明服务冲突；停用时保持开关关闭，或将 WLM 重命名为
  `.wlm.disabled`。

## 依赖的 SDK 服务

- `camera.photo.color` / `camera.photo.enhance`：色彩回读与照片增强运行时。
- `z63.menu` / `z63.gate`：菜单注册、开关和运行期门控。
- `card.files`：配置记录持久化；策略模块自身不执行卡 I/O。

## 纯策略

`include/photo_enhance_policy.h` 与 `src/photo_enhance_policy.c` 仅依赖
`<stddef.h>`、`<stdint.h>`、`<string.h>`：

- 色彩：回读值清洗；Picture Control 8 档、WB 10 档、自动 WB 变体 3 档
  的合法轮转；NP3 无安全写入点返回不可用；写入要求非录像且
  photo context 为 0。
- 裁切：FX/DX/4:3/2.39:1/16:9/65:24/1:1 的 8 像素对齐尺寸与居中矩形；
  2.39:1 与 65:24 的 Q16.16 视图适配及显示/传感器坐标映射。
- RAW：普通照片、未裁切 RAW、录制空闲三项联合准入；未裁切 RAW 开启时
  NEF 保持全幅而压缩图使用所选裁切；侧车 XMP 仅对 4:3/2.39:1/65:24
  且 RAW 准入时产生。
- ROI：范围、偶数/对齐与比例容差校验；居中适配；平面跨度与防重叠拷贝；
  源/视图坐标互转；AF 交集内缩与半径方框。
- 增强：三档平滑梯度、暗电流门限扩展曲线、菜单/选择门控、配置记录
  CRC32 编解码、曝光写入门控序列与 LENR 触发条件。
- NEF writer：CRC-16/CCITT-FALSE；0x0045 的 8 字节矩形和 0x000B 的
  16 字节矩形/CRC 原地编码；仅全幅 NEF 时允许补写；XMP packet 包围长度。

## Port 保留边界

Port 继续独占所有设置键和固件地址、前像校验、加锁、原子状态、写入回读、
快照/回滚、配置实际存取、NEF hook 与 XMP Core 生成，以及任何
`*_routes.S` 或 cave 原语。本目录不含裸地址、路由汇编、卡/Flash/NVM 写。

## 构建与测试

- 入口：`src/module.c` 导出 `fenestra_module_entry`；需要
  `FENESTRA_SDK_DIR` 指向匹配的 SDK 头目录才能编译 WLM。
- Host 测试：`python -B tests/run_tests.py`，编译并运行
  `tests/photo_enhance_policy_test.c`，同时检查清单、默认关闭、无裸地址、
  无 `*_routes.S` 和公开导出 0 违规。

## 验收边界

当前仅完成 host 纯策略单测、清单校验与脱敏检查；未用 SDK 编译 WLM、
未跑 QEMU、未上真机，也未验证卡片持久化、真实 RAW/XMP/NEF 或曝光链路。
