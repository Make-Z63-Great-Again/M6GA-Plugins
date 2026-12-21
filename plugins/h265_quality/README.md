# h265_quality

Nikon Z6III C2.01 的 H.265 五档目标码率 WLM 插件。插件默认关闭
（`switch.default=false`），运行时通过 Port 的 `z63.h265.quality/v1` 服务读取和应用策略；
插件不包含固件地址、路由汇编，也不读取或写入卡、Flash、NOR、NVM。

## 运行时接线

- `src/module.c` 通过 `FxModuleServices`（`FxServiceModule` 前缀）打开 `z63.h265.quality` v1，
  不经过 `z63.menu` 或 `z63.gate`。
- `FX_INTERRUPTED`（APP_READY 前）和 `FX_CAPABILITY`（功能开关关闭）视为等待态：返回 0、
  限频重试，不报故障；模块没有卡 I/O 路径，因此不会在 APP_READY 前触卡。
- 打开后轮询 STATUS（40 B），用 `h265_quality_policy.c` 校验档位标签、目标码率、
  `last_index` 行范围/8K 排除和 `applied` 结果；无效或未生效的策略状态通过 CLEAR 回到 stock。
- 模块提供标准 `FxUiControl` 页面和五档 CHOICE（标签由 `fx_z63_h265_label` 生成）。
  仅在 STATUS 报告 `writable=1` 时发送 SET（12 B）或 CLEAR；`FX_STALE`/`FX_BUSY` 有界刷新重试。
- 停用（STATUS 返回 `FX_CAPABILITY`）时清空本地状态并记录待恢复标志。开关关闭后 Port 拒绝 CALL，
  插件无法在关闭窗口主动 CLEAR；重新获准后的首个 STATUS 若仍显示 active，则发送 CLEAR 回到 stock，
  以补足 Port rollback 只清 `h265.state`、未清原生菜单选择的缺口。
- 收到 `FX_EVENT_STOP` 的运行时：先 CLEAR 再 CLOSE，保证卸载前恢复 stock；未收到 stop 事件时
  由 worker 关闭绑定触发 Port DETACH。

## 所有权

插件拥有策略决策、五档选择/校验和回滚意图；Port 只应提供 primitive：按名绑定、feature/APP_READY/
录制窗口门控、状态读取，以及“应用某一档/清除回 stock”的原子操作。

插件通过 `external_owner` 护栏避免抢写：若 STATUS 已显示插件未设置的非 stock 活动档
（例如当前 Port 内置菜单/策略已接管），插件 UI 只读，不发送 SET/CLEAR。

当前 `9085628` 线的 Port 仍包含内置 `h265_quality.c` 缩放和 selector 策略；这是尚未完成的
Port 侧瘦身，不是本插件可独立移除的部分。并行启用内置策略与插件时，两者可能读同一状态；
在 Port 去掉内置策略或增加独占 owner 钩子前，上述只读护栏避免相互覆盖。插件不调用
`z63.menu`/`z63.gate`：当前 Port 的复用菜单注册会对同一 feature id 返回重复、受 `cfgmenu`
门控且没有插件回调，不适合作为本插件入口。

### 已知未闭合的 SDK/Port 钩子

- 导出 SDK 的 `fenestra_z63_sdk.h` 尚未导出 `z63.h265.quality` 包装；
  `include/h265_quality_service.h` 仅按 Port 的 40 B/12 B pointer-free 线格式声明，未复制地址。
- 没有查询或声明“策略独占 owner”的服务操作；本地 `external_owner` 保护不能替代 Port 侧移除内置策略。
- 当前 C2.01 worker 没有 SL-18 `FX_EVENT_STOP` 投递；插件已实现 stop 清理路径，但该路径需要
  Port 提供 stop 事件才会在真机触发。
- Port 停用回滚目前只清 `h265.state`，不清原生菜单选择 `item51.h265_selected`；关闭期间服务拒绝
  CLEAR，重新启用可能恢复旧菜单档位。该缺口需 Port 处理。

## 构建与验证

需要导出的 SDK（含 `build_module.py`、`include` 与 `src/memory.c`）以及 LLVM `clang`/`ld.lld`：

```powershell
$env:PYTHONUTF8 = '1'
$env:FENESTRA_SDK_DIR = '<exported-sdk>'
$env:FENESTRA_LLVM_BIN = '<llvm-bin>'
python -B "$env:FENESTRA_SDK_DIR/build_module.py" plugins/h265_quality/src/module.c `
  --id h265_quality --version 0.1.0 --portable --required 0x310000 --optional 0x0 `
  --feature-id org.m6ga.h265_quality --requires service:z63.h265.quality `
  --include-dir plugins/h265_quality/include `
  --source plugins/h265_quality/src/h265_quality_policy.c `
  --clang "$env:FENESTRA_LLVM_BIN/clang.exe" --lld "$env:FENESTRA_LLVM_BIN/ld.lld.exe" `
  --emit-manifest --output-dir build/h265_quality
```

`python -B tests/run_tests.py` 在设置 `FENESTRA_SDK_DIR` 时编译并执行
`tests/h265_quality_policy_test.c` 和 `tests/h265_quality_module_test.c`；未设置时跳过 SDK
依赖的模块主机测试。`python -B tools/check_public_export.py` 必须保持 0 违规。

## 迁移来源

策略来自 M6GA-Fenestra `9085628` 的 `src/platform/z63_c201/h265_quality.c`、
`h265_quality.h` 与 `wlm-src/h265_quality.c` 中的纯决策部分，依据拆分设计 §1.2 与 §2。
原始实现随 M6GA-Fenestra 按 CC BY-NC-SA 4.0 提供，摄影例外见上游 `EXCEPTIONS.md`。
