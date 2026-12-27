# 黑电平序列（blacklevel）

Nikon Z6III C2.01 黑电平快慢稳定序列与静态照片黑电平（Stills black level）显式开关的纯策略 portable WLM 插件，默认关闭。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 依赖服务：`service:camera.sensor.black_level` v1、`service:z63.menu` v1/v2
- 冲突插件：无（独占 `camera.sensor.black_level` 策略绑定）
- 闪存 / NVM：不写入；不含固件地址、路由汇编或卡 I/O
- 菜单兼容性：插件仍使用槽位 12（`FX_Z63_MENU_PLACE_NATIVE_MONITOR_ROW`）；Port `0f138134` 已将该槽位标记为 `FX_Z63_MENU_PLACE_RETIRED_12`，并在 `z63_menu_svc.c` 与 `native_menus/menu2_projection.c` 中保留对原厂监看页 `2/0x193` 的兼容投影，待真机验收或后续迁出。

## 功能与使用

> **菜单职责边界（`AGENTS.md` §0）**：扩展功能菜单（`cat_photo`）仅放 ON/OFF 总开关。**原厂无直接对应控件说明（§0.3 例外）**：Z6III 原厂固件不向用户暴露静态照片黑电平稳定包选项，挂于照片拍摄菜单相关原厂槽位（若 Port 提供）或仅通过总开关控制。

- `make pack` 使用 FAT32 短文件名 `FENESTRA/PLUGINS/blklvl.wlm`。独立构建仍生成 `blacklevel.wlm`。
- 默认状态：关闭（`switch.default=false`），关闭时不向传感器发送快/慢稳定包。
- 菜单位置：槽位 12（`FX_Z63_MENU_PLACE_NATIVE_MONITOR_ROW`，Port `0f138134` 中标为 `FX_Z63_MENU_PLACE_RETIRED_12` 并在原厂监看菜单 `2/0x193` 兼容投影 `静态照片黑电平`）；遵守 `AGENTS.md` §0，不再挂入扩展功能「视频」分类页。
- 策略规则（`include/blacklevel_policy.h` + `src/blacklevel_policy.c`）：
  - 有效模式范围为 `8..16`；`publish`、`pass`、`start` 要求 `inhibit == 0`。
  - `gain`：启用且原厂调用成功时发送 fast 包（`0x81 0x28 0x30 0x08`）。
  - `publish`、`pass`、`start`、`capture`：满足各自条件时发送 slow 包（`0x81 0x28 0x30 0x01`），其中 `capture` 需显式开启静态黑电平选项。
- 仓库内附带的 `hooks.json` 仅为历史 Port 侧路由清单参考，不参与 WLM 编译。
- 停用与回滚：退出时调用 `FX_Z63_BLACKLEVEL_CLEAR` 并关闭绑定；也可保持开关关闭或重命名为 `blklvl.wlm.disabled`。

## 测试记录

- 清单校验：`python -B scripts/build_plugin.py blacklevel`（通过）
- 编译产物：`python -B scripts/build_plugin.py blacklevel --compile`（通过，portable EL0，`required=0x310000`）
- 宿主机测试：`python -B -m unittest discover -s plugins/blacklevel/tests -v`（通过，3/3）
- 真机验证：未验证（需配合含 `camera.sensor.black_level` 服务的 Port）。

- QEMU 冷启动已观察到菜单入口及两个子项注册。未验证真机校正效果。

## 更新日志

### v0.1.1 (2026-12-26)

- 状态查询间隔与空闲周期均为 100 毫秒时，在收到传感器回复后给菜单一次处理机会，避免注册和事件轮询被持续推迟。
- 按 `AGENTS.md` §0 恢复 `decd8f5` 误改回 `FX_Z63_MENU_PLACE_CAT_VIDEO` 的监看菜单入口，重新声明 `FX_Z63_MENU_PLACE_NATIVE_MONITOR_ROW`（`native_monitor_row`）。

### v0.1.0 (2026-12-26)

- 按行句柄识别单选事件。状态不可写、值异常或回复不完整时不应用。
- 从 `origin/dev-thin-all-20261223` 迁入并适配 `m6ga.plugin/v1` 规范。
- 内联自包含 `include/fenestra_z63_sdk.h`（对齐 `z63_ext_abi.h` 与 `origin/thin-all-20261223` 的 `camera.sensor.black_level` v1 ABI），移除外部头依赖。
- 服务依赖统一使用 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机单元测试。
