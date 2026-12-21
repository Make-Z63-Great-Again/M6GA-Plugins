# blacklevel

Z6III C2.01 黑电平快慢稳定序列的纯 C 业务策略与 WLM 运行期接线。

- 插件 ID：`blacklevel`，产物 `blacklevel.wlm` / `blacklevel.manifest.json`。
- 默认状态：**关闭**（`switch.default=false`）。关闭时所有 hook 均不发送稳定包。
- 本插件不含固件地址、`*_routes.S`、硬件探针、卡 I/O 或原厂函数调用；这些均由 Port 服务负责。

## 来源与边界

提取自 M6GA-Fenestra 提交 `9085628` 的
`src/platform/z63_c201/blacklevel.c` 与 `blacklevel.h`。

`include/blacklevel_policy.h` + `src/blacklevel_policy.c` 只接收已读取的状态值，返回是否发送快包或慢包；不持有设备指针、不直接访问传感器上下文。`src/module.c` 通过 `FxModuleServices` 打开并管理 `z63.gate`、`z63.menu`、`camera.sensor.black_level`：默认关闭时不附加传感器绑定；启用后查询成功门控才附加传感器绑定、注册 feature 28 菜单并由策略决定 Stills 状态派发；禁用或卸载时派发 stock Off、关闭传感器绑定、隐藏并注销菜单。卸载清门控后仅在成功 `GET` 已建立 APP_READY 的前提下调用 `PERSIST`。

## 依赖的 SDK 服务

- `camera.sensor.black_level`：只在门控启用且打开成功时持有 v1 设备绑定租约，禁用或卸载时关闭；真实传感器 hook、原厂调用和快/慢稳定包发送仍由 Port 负责。
- `z63.gate`：Fenestra master 与 `black_level` 独立 feature 门控。
- `z63.menu`：注册 feature 28，并由 `blacklevel_capture_action` 等策略结果派发 `FX_INPUT_CHANGE` 的 Stills Off/On 状态。
- `FX_EVENT_ACTION`：`0/1` 设置 Stills opt-in，`8..16` 同时设置策略模式并开启 Stills；初始 opt-in 为关闭。

最低 BOOT/Port 组合与真实服务版本待 Port 服务冻结。

## 策略规则

- 有效模式为 `8..16`；publish、pass、start 同时要求 inhibit 字段为 0。
- gain：启用且原厂调用成功时发送 fast 包。
- publish：启用、原厂成功、selector=1、flags 的第 2 位为 0、step≠2、skip 最低位为 0、辅助字段≠1 且模式有效时发送 slow 包。
- pass：启用、原厂成功、step 从 2 变为 0 且模式有效时发送 slow 包。
- start：启用、原厂成功且模式有效时发送 slow 包。
- capture：启用、原厂成功、上下文非空、Stills 开关已显式开启且模式为 `8..16` 时发送 slow 包；按原实现，此路径不检查 inhibit 字段。
- 所有 hook 始终由 Port 原样返回原厂调用结果；策略只决定是否追加稳定包。
- fast 包字节为 `81 28 30 08`，slow 包字节为 `81 28 30 01`；长度表字为 `4`，对应 `u16 {4, 0}`。

## 构建与测试

- 入口：`src/module.c` 导出 `fenestra_module_entry`；使用导出 SDK 的
  `build_module.py`（或提供 `fenestra.py` 的完整 SDK）编译为 portable ABI-1
  `blacklevel.wlm`。
- Host 测试：`python -B tests/run_tests.py`，会在临时目录编译并运行
  `tests/blacklevel_policy_test.c`，不在仓库内留下构建产物。
- 公开导出检查：`python -B tools/check_public_export.py`。

## 验收边界与停用

已检查 host 策略测试、模块服务契约测试、清单校验、公开导出检查及 SDK portable ABI-1 链接；未进行 QEMU 或真机暗场/菜单验收。停用可保持开关关闭，或按框架约定将 `blacklevel.wlm` 重命名为 `blacklevel.wlm.disabled`。
