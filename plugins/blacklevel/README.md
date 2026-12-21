# blacklevel

Z6III C2.01 黑电平快慢稳定序列与 Stills 开关插件。

- 插件 ID：`blacklevel`，产物 `blacklevel.wlm` / `blacklevel.manifest.json`。
- 默认状态：**关闭**（`switch.default=false`）。关闭时所有 hook 均不发送稳定包。
- 本插件不含固件地址、`*_routes.S`、硬件探针、卡 I/O 或原厂函数调用；这些均由 Port 服务负责。

## 来源与边界

提取自 M6GA-Fenestra 提交 `9085628` 的
`src/platform/z63_c201/blacklevel.c` 与 `blacklevel.h`。

`include/blacklevel_policy.h` + `src/blacklevel_policy.c` 决定快/慢稳定包动作和全部判定边界。`src/module.c` 通过 `camera.sensor.black_level` 发布 132 字节规则，并通过标准页面提供 Stills 开关；Port 只读取现场值、比较已发布规则、调用原厂函数并机械发送选中的包。

## 依赖的 SDK 服务

- `camera.sensor.black_level` v1：规则 STATUS/SET/CLEAR 与 Stills 状态写入。
- `z63.menu`：注册并显示黑电平扩展功能行。
- 功能门控、master、APP_READY 和租约回滚由 Port 服务强制检查；插件在门控关闭时只重试，不写卡。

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

- 入口：`src/module.c` 导出 `fenestra_module_entry`；使用
  `scripts/build_plugin.py blacklevel --compile`，需 `FENESTRA_SDK_DIR`
  指向导出的 SDK 头目录。
- Host 测试：`python -B tests/run_tests.py`，会在临时目录编译并运行
  `tests/blacklevel_policy_test.c`，不在仓库内留下构建产物。
- 公开导出检查：`python -B tools/check_public_export.py`。

## 验收边界与停用

当前仅完成 host 单元测试、清单校验和公开导出检查；未进行 SDK 编译、QEMU 或真机暗场/菜单验收。停用可保持开关关闭，或按框架约定将 `blacklevel.wlm` 重命名为 `blacklevel.wlm.disabled`。
