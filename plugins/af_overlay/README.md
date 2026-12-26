# 单点 AF 主体叠加（af_overlay）

Nikon Z6III（C2.01）单点 AF 主体叠加插件，默认关闭。插件负责 `af_codec_gate_core` 门控策略、选择/回滚状态机、菜单规划、中英文文案，以及基于可选 `camera.af.subjects` + `camera.display.scene` 的实时主体叠加框绘制。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 必需依赖：`service:z63.menu`、`service:camera.af.subject_overlay` v1
- 可选依赖：`service:camera.af.subjects` v1、`service:camera.display.scene` v1（缺失或能力不足时自动降级回仅门控/状态模式，不破坏旧 Port 兼容）
- 冲突插件：无
- 闪存 / NVM：不写入

## 功能与使用

- `make pack` 使用 FAT32 短文件名 `FENESTRA/PLUGINS/afoverly.wlm`。独立构建仍生成 `af_overlay.wlm`。
- 功能说明：
  - 在单点 AF 模式下按条件叠加主体识别框；缺少新鲜 telemetry、非单点 AF、过热、带宽不足或原厂接口异常时自动保持关闭并回退原厂行为。
  - 当主门控与叠加开关开启（`allowed && selected`）且检测到可选服务 `camera.af.subjects` v1 与 `camera.display.scene` v1 时，实时读取主体列表（约 100 ms 周期）与画面区域（`FX_SCENE_VIEW`，200 ms 周期），绘制最多 **4 个主体**的轻量叠加框：
    - 当前 AF 跟踪主体（`id == af_id`）：绿色 4 角 L 型角标（8 个无重叠矩形）。
    - 其他检测主体：青色（人脸）或黄色（头部/其他）细矩形框（4 个无重叠矩形）。
    - 严格遵守渲染预算：`DS_COMMANDS=32`（含 1 条 `FX_SCENE_CLEAR`，最多 31 个矩形）、`DS_PIXELS=32768`，超预算时自动降细线宽或跳过次要主体。
  - 菜单挂接在原厂 AF 主体页（`0x92`），提供开启/关闭切换与中英文（简体/繁体）文案。
- 回滚：关闭开关、退出实时显示或退出插件时自动隐藏叠加场景（`FX_SCENE_HIDE`）并向 `camera.af.subject_overlay` 发送 `FX_Z63_AF_OP_ROLLBACK`。

## 测试记录

- 宿主机测试：`python -B -m unittest discover -s plugins/af_overlay/tests -v`（覆盖清单/README/无越界校验、`port_subjects.h`/`port_scene_view.h` ABI 一致性、`af_codec_gate_core`/`af_overlay_policy`/`af_overlay_menu`/`af_overlay_scene`/`af_text` C 单元测试）
- 构建校验：本阶段仅完成移植实现，待统一验证阶段执行 `python -B scripts/build_plugin.py af_overlay --compile`。
- 待扩展 Port / 真机验证：Nikon Z6III C2.01 上配合提供 `camera.af.subject_overlay`、`camera.af.subjects`、`camera.display.scene` 的 Port 验证菜单显示、叠加框对齐、预算限制、无可选服务降级与开关回退。

## 更新日志

### 未发布

- [fixed] 未通过当前模式、叠加能力、温度与三路带宽校验时禁止绘制。状态丢失或退出实时显示时清除场景并请求回滚，停止时处理未完成的请求。
- [compat] 当前 Port 能读取对焦模式、区域和主体类别，尚缺完整的实时性能数据。生产叠框仍阻塞待验收，宿主测试使用合成数据。

### v0.2.0 (2026-12-26)

- 只在单点对焦且状态有效时绘制主体框，状态丢失或停用时清除残留。
- 接入可选服务 `camera.af.subjects` v1 与 `camera.display.scene` v1（缺失时自动降级回仅门控/状态模式，不加入必需 `requires`）。
- 新增 `af_overlay_scene.{h,c}`：最多绘制 4 个主体框，活跃 AF 目标使用绿色四角角标，其余使用细矩形框，严格限制在 `DS_COMMANDS=32` 与 `DS_PIXELS=32768` 内。
- 内联同步最新版 `include/port_subjects.h` 与 `include/port_scene_view.h`。
- 补充 `af_overlay_scene` 宿主机单元测试与 ABI 一致性检查。

### v0.1.0 (2026-12-26)

- 迁入并适配 `m6ga.plugin/v1` 规范与自包含结构。
- 内联 `include/fenestra_z63_sdk.h`（`z63.menu` v1 对齐 `M6GA-Fenestra` v0.4.0-alpha.3，`camera.af.subject_overlay` v1 对齐 `dev-all-features-20261224`）。
- 服务依赖统一使用 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机测试。
