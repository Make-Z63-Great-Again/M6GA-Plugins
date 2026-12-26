# 配置菜单（cfgmenu）

Fenestra 扩展配置开关与旧格式策略的便携式 WLM 插件，默认关闭。不持有固件地址、`*_routes.S`、Hook 或 cave，不直接读写卡。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 底座：`M6GA-Fenestra` v0.4.0-alpha.3（ABI 3，`99d60bb3`）
- 依赖服务：`service:z63.gate`（v1）、`service:z63.menu`（v2）
- 冲突插件：无
- 闪存 / NVM：不写入，仅通过 `z63.gate` 读写功能码 `2`（`Z63_FEATURE_CFGMENU`，bit `1`，默认关闭）
- **服务端支持现状（重要）**：
  - 最新版 `M6GA-Fenestra` v0.4.0-alpha.3 的 `z63_ext_abi.h` / `z63_ext_gate.c` 已登记 `{Z63_FEATURE_CFGMENU, 1u, "cfgmenu"}`。
  - `z63_menu_svc.c` 的 `Z63_MENU2_SUPPORTED_PLACES` 接受 `FX_Z63_MENU_PLACE_NATIVE_SETUP` 注册并返回 `FX_OK`。
  - **但 `z63_menu_ui.c` 当前仅渲染 6 个扩展分类页（照片/视频/对焦/系统/辅助/调试）与 `OWN_PAGE`/`LIST_PAGE`，尚未在原厂 Setup 菜单中渲染 `NATIVE_SETUP` 槽位**，`menu2_update()` 也不刷新该位置。因此该行在最新版 Port 上可注册、可维护状态，但尚不会直接显示在原厂 Setup 列表中。

## 功能与使用

- 插件放置：`FENESTRA/PLUGINS/cfgmenu.wlm`
- 菜单 v2 自声明行（`src/menu.c`）：
  - 行 ID：`cfgmenu.gate`
  - 位置：`FX_Z63_MENU_PLACE_NATIVE_SETUP`，`order: 120`
  - 控件：开关（默认 0=关闭）
  - 标题 / 说明：`Z63 配置菜单`（`Z63 Config Menu`）/ `查看与管理卡内扩展配置参数`（`Manage card extension settings`）
- 运行时契约：
  - 启动先调用 `z63.gate LOOKUP "cfgmenu"` 确认功能码仍为 `2`，再 `GET` 旧状态作为行初值；每次切换仅在 `SET(2, value)` 成功后执行 `UPDATE` 与 `PERSIST`。
  - 保留纯 C 开关策略（`include/cfgmenu_switch_policy.h` + `src/switch_policy.c`）与 24 字节 `FXMC` 编解码（`include/cfgmenu_fxmc.h` + `src/fxmc_config.c`）。
  - 运行时不再使用已移除的 v1 `z63.menu REGISTER/SHOW/DISPATCH` 接口。
- 停用与回滚：卸载或移除 `cfgmenu.wlm` 后，Port 自动注销该插件拥有的 menu2 行。

## 测试记录

- 宿主机测试：`python -B -m unittest discover -s plugins/cfgmenu/tests -v`（通过：清单/README 校验、与最新版 `z63_ext_abi.h` / `z63_ext_gate.c` ABI 对齐校验、`switch_policy.c` + `fxmc_config.c` 策略与格式用例、`menu.c` menu2 描述符与卸载模拟测试、`module.c` 运行时契约测试）
- 构建校验：`python -B scripts/build_plugin.py cfgmenu` 与 `--compile`（portable EL0，`required=0x310000`）
- 验收边界：未跑 QEMU、未上真机；真机需检查 `DIAG.TXT` 中的 menu2 槽位/owner 以及 `GATE.CFG` 是否按功能码 `2` 读写。

## 更新日志

### v0.1.0 (2026-12-26)

- 从 `origin/dev-all-features-20261224` 迁入并适配 `m6ga.plugin/v1` 规范与自包含结构。
- 内联对齐 `M6GA-Fenestra` v0.4.0-alpha.3 的 `include/fenestra_z63_sdk.h`。
- `plugin.json` 补齐 `maintainers` 并为 `requires` 统一添加 `service:` 前缀。
- 补充 `Makefile`、标准五节 `README.md` 与完整宿主机单元测试，如实记录 `NATIVE_SETUP` 尚未在最新版 `z63_menu_ui.c` 渲染的现状。
