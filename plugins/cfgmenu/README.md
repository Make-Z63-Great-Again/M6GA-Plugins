# 配置菜单（cfgmenu）

Fenestra 扩展配置开关与旧格式策略的便携式 WLM 插件，默认关闭。不持有固件地址、`*_routes.S`、Hook 或 cave，不直接读写卡。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 依赖服务：`service:z63.gate`（v1）、`service:z63.menu`（v2）
- 冲突插件：无
- 闪存 / NVM：不写入，仅通过 `z63.gate` 读写功能码 `2`（`Z63_FEATURE_CFGMENU`，bit `1`，默认关闭）
- **服务端支持现状**：`M6GA-Fenestra` v0.4.0-alpha.4 已登记 `{Z63_FEATURE_CFGMENU, 1u, "cfgmenu"}`，支持 `NATIVE_SETUP` 注册并在 Setup 页追加 menu2 槽位。

## 功能与使用

> **菜单职责边界（`AGENTS.md` §0）**：扩展功能菜单仅放 ON/OFF 总开关。**原厂无直接对应控件说明（§0.3 例外）**：配置导入/导出为 Fenestra 插件框架自有功能，Z6III 原厂固件无对应控件，挂于 Setup 菜单下。

- 插件放置：`FENESTRA/PLUGINS/cfgmenu.wlm`
- 菜单 v2 自声明行（`src/menu.c`）：
  - 行 ID：`cfgmenu.gate`
  - 位置：`FX_Z63_MENU_PLACE_NATIVE_SETUP`，`order: 120`
  - 控件：开关（默认 0=关闭）
  - 标题 / 说明：`Z63 配置菜单`（`Z63 Config Menu`）/ `开关扩展配置菜单，并记住此项选择。`（`Remember config menu setting.`）
- 运行时契约：
  - 启动先调用 `z63.gate LOOKUP "cfgmenu"` 确认功能码仍为 `2`，再 `GET` 旧状态作为行初值；每次切换仅在 `SET(2, value)` 成功后执行 `UPDATE` 与 `PERSIST`。
  - 保留纯 C 开关策略（`include/cfgmenu_switch_policy.h` + `src/switch_policy.c`）与 24 字节 `FXMC` 编解码（`include/cfgmenu_fxmc.h` + `src/fxmc_config.c`）。
  - 运行时不再使用已移除的 v1 `z63.menu REGISTER/SHOW/DISPATCH` 接口。
- 停用与回滚：卸载或移除 `cfgmenu.wlm` 后，Port 自动注销该插件拥有的 menu2 行。

## 测试记录

- 宿主机测试：`python -B -m unittest discover -s plugins/cfgmenu/tests -v`（通过：清单/README 校验、与最新版 `z63_ext_abi.h` / `z63_ext_gate.c` ABI 对齐校验、`switch_policy.c` + `fxmc_config.c` 策略与格式用例、`menu.c` menu2 描述符与卸载模拟测试、`module.c` 运行时契约测试）
- 构建校验：`python -B scripts/build_plugin.py cfgmenu` 与 `--compile`（portable EL0，`required=0x310000`）
- 修复：当更新行返回 `FX_STALE` / `FX_CAPABILITY` 时丢弃旧句柄并先重注册当前值，不再对失效句柄无限重试，也不会假报持久化成功。相关契约测试已覆盖。
- 验收边界：未跑 QEMU、未上真机；真机需检查 `DIAG.TXT` 中的 menu2 槽位/owner 以及 `GATE.CFG` 是否按功能码 `2` 读写。

## 更新日志

### v0.1.0 (2026-12-26)

- 失效菜单行重新注册后再完成保存，帮助文字与实际保存行为一致。
- 从 `origin/dev-all-features-20261224` 迁入并适配 `m6ga.plugin/v1` 规范与自包含结构。
- 内联对齐 `M6GA-Fenestra` v0.4.0-alpha.3 的 `include/fenestra_z63_sdk.h`。
- `plugin.json` 补齐 `maintainers` 并为 `requires` 统一添加 `service:` 前缀。
- 补充 `Makefile`、标准五节 `README.md` 与完整宿主机单元测试，记录当时 `NATIVE_SETUP` 尚未在最新版 `z63_menu_ui.c` 渲染的现状。
