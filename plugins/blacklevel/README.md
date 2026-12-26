# 黑电平序列（blacklevel）

Nikon Z6III C2.01 黑电平快慢稳定序列与静态照片黑电平（Stills black level）显式开关的纯策略 portable WLM 插件，默认关闭。

> [!IMPORTANT]
> 本插件在首次发布前已从主线 Port（`M6GA-Fenestra` v0.4.0-alpha.3 `99d60bb3`）移除，需配合 `thin-all-20261223` 或后续重新合入 `camera.sensor.black_level` 服务（以及对应监看菜单挂载点）的 Port 使用。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 编译底座：`M6GA-Fenestra` v0.4.0-alpha.3（ABI 3，`99d60bb3`）
- 运行时依赖：`thin-all-20261223` 或后续重新合入相应服务的 Port
- 依赖服务：`service:camera.sensor.black_level` v1、`service:z63.menu` v1/v2
- 冲突插件：无（独占 `camera.sensor.black_level` 策略绑定）
- 闪存 / NVM：不写入；不含固件地址、路由汇编或卡 I/O
- 兼容性说明：历史 `FX_Z63_MENU_PLACE_NATIVE_MONITOR_ROW`（槽位 12）在 `M6GA-Fenestra` v0.4.0-alpha.3 的 `z63_ext_abi.h` 中已标记为 `FX_Z63_MENU_PLACE_RETIRED_12`；插件内联头提供兼容别名以保持编译与 `thin-all-20261223` 线协议一致，后续若重回主线需由 Port 确认新的菜单挂载槽位。

## 功能与使用

- 插件放置：`FENESTRA/PLUGINS/blacklevel.wlm`
- 默认状态：关闭（`switch.default=false`），关闭时不向传感器发送快/慢稳定包。
- 菜单位置：监看行子页（`blacklvl.stills` / 静态照片黑电平：`关闭` / `开启`）。
- 策略规则（`include/blacklevel_policy.h` + `src/blacklevel_policy.c`）：
  - 有效模式范围为 `8..16`；`publish`、`pass`、`start` 要求 `inhibit == 0`。
  - `gain`：启用且原厂调用成功时发送 fast 包（`0x81 0x28 0x30 0x08`）。
  - `publish`、`pass`、`start`、`capture`：满足各自条件时发送 slow 包（`0x81 0x28 0x30 0x01`），其中 `capture` 需显式开启静态黑电平选项。
- 仓库内附带的 `hooks.json` 仅为历史 Port 侧路由清单参考，不参与 WLM 编译。
- 停用与回滚：退出时调用 `FX_Z63_BLACKLEVEL_CLEAR` 并关闭绑定；也可保持开关关闭或重命名为 `blacklevel.wlm.disabled`。

## 测试记录

- 清单校验：`python -B scripts/build_plugin.py blacklevel`（通过）
- 编译产物：`python -B scripts/build_plugin.py blacklevel --compile`（通过，`blacklevel.wlm` 8,121 B，portable EL0，`required=0x310000`）
- 宿主机测试：`python -B -m unittest discover -s plugins/blacklevel/tests -v`（通过，2/2）
- 真机验证：未验证（需配合含 `camera.sensor.black_level` 服务的 Port）。

## 更新日志

### v0.1.0 (2026-12-26)

- 从 `origin/dev-thin-all-20261223` 迁入并适配 `m6ga.plugin/v1` 规范。
- 内联自包含 `include/fenestra_z63_sdk.h`（对齐 `z63_ext_abi.h` 与 `origin/thin-all-20261223` 的 `camera.sensor.black_level` v1 ABI），移除外部头依赖。
- 服务依赖统一使用 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机单元测试。
