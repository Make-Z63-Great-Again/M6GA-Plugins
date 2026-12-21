# cfgmenu

Fenestra 扩展配置开关与旧格式策略的便携式 WLM 插件。

- 插件 ID：`cfgmenu`，产物 `cfgmenu.wlm` / `cfgmenu.manifest.json`。
- 默认状态：**关闭**（`switch.default=false`）。
- 所需能力：`0x310000`（QUERY | MENU | BINDING），服务为
  `z63.gate` 与 `z63.menu`。
- 不持有固件地址、`*_routes.S`、Hook 或 cave，不直接读写卡。

## 菜单 v2

`src/menu.c` 生成 `FxZ63Menu2Row`，由插件经 `z63.menu v2` 自己声明：

| 项目 | 值 |
|---|---|
| 行 ID | `cfgmenu.gate` |
| 位置 | 相机 Setup 菜单（`FX_Z63_MENU_PLACE_NATIVE_SETUP`），order 120 |
| 控件 | 开关（默认 0=关闭） |
| 中文标题 | `Z63 配置菜单` |
| 中文说明 | `查看与管理卡内扩展配置参数` |
| English title | `Z63 Config Menu` |
| English help | `Manage card extension settings` |

运行时先用 `z63.gate LOOKUP "cfgmenu"` 确认旧功能码仍为 `2`，再 `GET` 旧
状态作为行初值；每次切换仍 `SET(2, value)` 并仅在成功 `SET` 后 `PERSIST`。
因此旧 `GATE.CFG`/`FXMC` 状态继续可读，设置编号不变。总开关关闭、录制中或
APP_READY 前的可见/可点门控由 Port 的菜单 v2 服务统一处理；插件卸载时由
Port 自动注销它拥有的行。

## 纯策略保留

`include/cfgmenu_switch_policy.h` + `src/switch_policy.c` 与
`include/cfgmenu_fxmc.h` + `src/fxmc_config.c` 保留原有纯 C 开关策略和
24 字节 FXMC 编解码实现，主机单测仍覆盖 90 个策略/格式用例。运行时不再
使用已删除的 v1 `z63.menu REGISTER/SHOW/DISPATCH` 行接口。

## 构建与测试

- `python3 -B tests/run_tests.py` 自动运行策略单测，以及
  `tests/cfgmenu_menu_v2_test.c`：校验自声明描述符和中英文字，并模拟卸载
  `.wlm` 后注册表只移除该插件的行。
- 设置 `FENESTRA_SDK_DIR` 后，
  `python3 -B scripts/build_plugin.py cfgmenu --compile` 产出
  `cfgmenu.wlm` / `cfgmenu.manifest.json`。
- `python3 -B tools/check_public_export.py` 必须 0 违规。

## 验收边界

已做主机策略/菜单声明测试、模拟卸载、portable WLM 编译和公开导出检查；
未跑 QEMU、未上真机。真机需看 `DIAG.TXT` 的 menu2 槽位/owner 与
`GATE.CFG` 是否仍按功能码 2 读取。
