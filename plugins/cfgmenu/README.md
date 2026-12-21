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
| 中文 | `Z63 配置菜单` |
| English | `Z63 Config Menu` |

运行时先用 `z63.gate LOOKUP "cfgmenu"` 确认旧功能码仍为 `2`，再 `GET` 旧
状态作为行初值；每次切换仍 `SET(2, value)` 并仅在成功 `SET` 后 `PERSIST`。
因此旧 `GATE.CFG`/`FXMC` 状态继续可读，设置编号不变。总开关关闭、录制中或
APP_READY 前的可见/可点门控由 Port 的菜单 v2 服务统一处理；插件卸载时由
Port 自动注销它拥有的行。

## 纯策略保留

`include/cfgmenu_switch_policy.h` + `src/switch_policy.c`、
`include/cfgmenu_fxmc.h` + `src/fxmc_config.c` 与
`include/cfgmenu_gate_record.h` + `src/gate_record.c` 持有迁出的开关策略、
恢复默认规则与配置联动判定：

- 总开关/功能开关状态机、默认关闭与隐藏门控、arm/rollback 失败关闭。
- 恢复默认计划：总开关归零、恢复默认 mask、对全部功能执行 rollback 与
  reset；逐功能 reset 规则按默认开启位给出。
- 配置来源优先级：`GATE.CFG` 存在即以它为准，只有缺失时才回退
  `MODULES.CFG`；存在但无效时失败关闭、不静默回退。
- 旧格式编解码：24 字节 FXGT4、24 字节 FXGT3、20 字节 FXGT2、16 字节
  FXGT1 及 CRC32；Developer Mode 的调试桥/写卡联动位只在 FXGT4 中成对保留，
  所有旧格式和缺失成对位在加载时剥离。`MODULES.CFG` 文本回退解析同时
  迁入插件策略库。
- 总开关关闭联动（回滚全部、隐藏行、清理 LUT/调试运行时）与 3D LUT
  配置恢复就绪判定。

主机单测覆盖策略/格式与新增联动用例。运行时不再使用已删除的 v1
`z63.menu REGISTER/SHOW/DISPATCH` 行接口；Port 侧只保留 boot 顺序、
`APP_READY` 前卡 I/O 拒绝、安全 restore 原语与固定载荷 `z63.gate` 服务边界。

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
