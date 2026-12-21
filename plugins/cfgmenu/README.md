# cfgmenu

Fenestra 扩展总开关、功能开关策略与 FXMC 配置格式的纯业务模块（阶段 3 拆出）。

- 插件 ID：`cfgmenu`，产物 `cfgmenu.wlm` / `cfgmenu.manifest.json`。
- 默认状态：**关闭**（`switch.default=false`）。
- 所需能力：`0x310000`（QUERY | MENU | BINDING），服务声明为
  `z63.gate` 与 `z63.menu`。
- 本插件不持有固件地址、`*_routes.S`、Hook 或 cave，不直接读写卡。

## 来源与边界

只读核对 M6GA-Fenestra 提交 `9085628` 的
`src/platform/z63_c201/fenestra_gate.c/.h` 与 `wlm-src/cfgmenu/`，
并参考同一提交的 `core/extension_gate/z63_extension_gate.c/.h`。

- 迁移：总开关/单功能开关语义、隐藏项与菜单分派门控、默认关闭、
  失败关闭及恢复出厂规则；Gate 持久化状态改由 24 字节 FXMC 记录表达。
- 留下：`GATE.CFG`/`MODULES.CFG` 的卡读写与 APP_READY 门控、启动恢复、
  Hook 原始写/回滚及旧格式现场迁移留在 Port/card 服务侧；原有
  `z63p.cfg`/`z63live.cfg` 只读展示与 GCSV 示例不在本切片内，后续归属另行处理。
- `z63.gate` 负责实际 `SET/GET/PERSIST/RESTORE_FACTORY` 与 APP_READY 前
  拒绝持久化；`z63.menu` 负责注册、显示、隐藏及事件分派。

## 开关策略

`include/cfgmenu_switch_policy.h` + `src/switch_policy.c` 是纯 C11，无 SDK
头、无 I/O、无全局状态。最多登记 33 个功能，持久化掩码按**登记槽位**
（0..32）置位，与 Fenestra 门控槽位语义一致；`id_code` 用于查找槽位。

- 默认关闭：只有显式带 `CFGMENU_FEATURE_DEFAULT_ON` 且非隐藏、非
  `DEFAULT_OFF` 的条目在缺省配置/恢复出厂时启用；无标志项一律关闭。
- 总开关：`set_master(1)` 只打开总开关并清空 `armed_mask`，必须逐项经
  `record_arm()` 确认后才允许功能；`set_master(0)` 清空 `armed_mask`，
  但保留 `enabled_mask` 供下次总开关启用时恢复。
- 单功能：`feature_action()` 先判定 INVALID/GATED/NOT_FOUND/NONE/ARM/
  DISABLE；`set_feature(..., side_effect_ok)` 将 Port 的 arm 或 rollback
  结果提交到状态。arm 失败会同时清除 enabled/armed 并记入
  `failed_arm_mask`；rollback 失败记入 `failed_rollback_mask` 且不会把
  功能重新置为 enabled。
- 隐藏项：永不出现在默认掩码/eligible 掩码，不能启用、允许或分派。
- 分派：仅总开关开、槽位有效、非隐藏、enabled 且 armed、且 Port 报告
  `row_bound` 与 `row_visible` 时才允许菜单事件。
- 启动状态：加载失败返回 `CFGMENU_GATE_ERR_STATE`，总开关强制关闭并
  回退默认掩码；缺省配置使用调用方传入的 `default_master_on`；成功加载
  时只保留已登记且非隐藏功能的位。
- 失败关闭：`cfgmenu_gate_feature_allowed(id)` 必须同时满足总开关、
  已启用、已确认 arm 且非隐藏；`cfgmenu_gate_feature_enabled(id_code)`
  只表示持久化开启意图，不代替 arm 确认。

## FXMC 配置格式

`include/cfgmenu_fxmc.h` + `src/fxmc_config.c` 定义并编解码 24 字节
little-endian 记录：

| 偏移 | 长度 | 字段 |
|---|---:|---|
| 0 | 4 | ASCII magic `FXMC` |
| 4 | 4 | version，当前必须为 `1` |
| 8 | 4 | `master_on`，仅接受 `0` 或 `1` |
| 12 | 8 | `enabled_mask`，按开关登记槽位置位 |
| 20 | 4 | IEEE CRC32，覆盖字节 `0..19` |

解码严格拒绝空指针、错误 magic/version、非 0/1 的 `master_on` 和 CRC
不匹配；失败时不改写输出结构。编码拒绝空指针、`master_on > 1`。
`cfgmenu_gate_persist_mask()` 返回已登记、非隐藏、已启用的可持久化
掩码；Port 负责文件读写、APP_READY 时序与写后回读校验。

## 运行时接线

`src/module.c` 的 `fenestra_module_entry` 通过 `FxModuleServices` 先打开
`z63.menu` v1，再打开 `z63.gate` v1，随后 `gate GET(2)` 才视为 APP_READY：

- 默认关闭：`gate GET(2)==0` 或能力门控未开放时，策略通过 FXMC 编解码
  初始化/回退到 stock（`master_on=0`、`enabled_mask=0`），不注册菜单、
  不写门控、不触发 `PERSIST`。
- 启用：`gate GET(2)==1` 时从 24 字节 FXMC 快照 `boot` 策略、置总开关，
  注册并显示 catalog id `2` 的行；`z63.menu SHOW` 成功后才
  `record_arm()` 确认 arm，策略 `dispatch_allowed()` 通过后才向行派发
  当前状态，并通过 `gate SET(2, on)` 确认 arm/rollback 结果。
- 停用/卸载：先经策略 `restore_factory()` 回退 stock 并刷新 FXMC 快照，
  卸载时清除 `gate SET(2,0)`；只有在已成功 `GET` 确认 APP_READY 后才
  调用 `gate PERSIST`；随后向菜单行派发 stock 状态、隐藏并注销该行。
- 持久化只经 `z63.gate PERSIST` 触发，卡 I/O、APP_READY 时序与写后回读
  校验留在 Port/card 服务侧；本插件不包含文件服务调用或裸固件地址。

## 构建与测试

- 入口：`src/module.c` 的 `fenestra_module_entry`；端口构建使用 SDK
  `build_module.py --portable`（ABI-1、能力 `0x310000`、`-Werror`）。
- 主机测试：`python3 -B tests/run_tests.py` 自动编译并运行
  `tests/cfgmenu_policy_test.c`、`switch_policy.c`、`fxmc_config.c`；
  设置 `FENESTRA_SDK_DIR` 时还会编译运行
  `tests/cfgmenu_module_contract_test.c`，校验真实服务请求/回复、默认
  关闭、arm 后派发、停用/卸载恢复 stock 及 APP_READY 前不持久化。
- 脱敏检查：`python3 -B tools/check_public_export.py` 必须 0 违规。

## 验收边界

当前通过主机单测、模块服务契约、portable ABI-1 `.wlm` 编译、清单/服务
校验与公开导出检查；未跑 QEMU，未上真机，未验证真实卡上的 FXMC 持久化、
菜单事件或恢复路径。本仓库不写卡、不写 Flash/NVM。
