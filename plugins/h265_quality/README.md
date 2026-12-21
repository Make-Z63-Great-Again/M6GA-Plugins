# h265_quality

Nikon Z6III C2.01 的 H.265 五档目标码率 WLM 插件。插件默认关闭
（`switch.default=false`），运行时通过 Port 的 `camera.video.quality/v2` 服务读取和应用策略；
插件不包含固件地址、路由汇编，也不读取或写入卡、Flash、NOR、NVM。

## 运行时接线

- `src/module.c` 先通过 `z63.menu/v1` 注册 feature id 6 与显示该行，再打开
  `camera.video.quality/v2`；停用时按 CLEAR、隐藏、注销、关闭绑定顺序清理。
- `FX_INTERRUPTED`（APP_READY 前）和 `FX_CAPABILITY`（功能开关关闭）视为等待态：返回 0、
  限频重试，不报故障；模块没有卡 I/O 路径，因此不会在 APP_READY 前触卡。
- 打开后轮询 STATUS（40 B），用 `h265_quality_policy.c` 校验档位标签、目标码率、
  `last_index` 行范围/8K 排除和 `applied` 结果；无效或未生效的策略状态通过 CLEAR 回到 stock。
- 模块提供标准 `FxUiControl` 页面和五档 CHOICE（标签由 `fx_z63_h265_label` 生成）。
  仅在 STATUS 报告 `writable=1` 时发送 SET（40 B，含比例、eligible_rows 和速率区间）或 CLEAR；
  `FX_STALE`/`FX_BUSY` 有界刷新重试。Port 不保存档位百分比或行选择策略，只在钩子里机械缩放。
- 停用（STATUS 返回 `FX_CAPABILITY`）时清空本地状态并记录待恢复标志。开关关闭后 Port 拒绝 CALL，
  插件无法在关闭窗口主动 CLEAR；重新获准后的首个 STATUS 若仍显示 active，则发送 CLEAR 回到 stock，
  以补足 Port rollback 只清 `h265.state`、未清原生菜单选择的缺口。
- 收到 `FX_EVENT_STOP` 的运行时：CLEAR、隐藏/注销菜单、关闭菜单与质量绑定，恢复 stock；
  未收到 stop 事件时由 worker 关闭绑定触发 Port DETACH。

## 所有权

插件拥有策略决策、五档选择/校验、eligible_rows、缩放比例、速率区间、菜单文字和回滚意图；
Port 只留服务表钩子、按名绑定、feature/APP_READY/录制窗口门控、状态读取和机械执行 primitive。

插件通过 `external_owner` 护栏避免抢写：若 STATUS 已显示插件未设置的非 stock 活动档
（例如当前 Port 内置菜单/策略已接管），插件 UI 只读，不发送 SET/CLEAR。

Port 已删除 `h265_quality.c/.h` 与 `h265_quality_service.c` 的业务实现；`h265_routes.S`
只通过 Port 服务表调用薄钩子。移走 `.wlm` 后 Port 没有可应用的 H.265 策略，选项页与效果都消失。

### 已知未闭合的 SDK/Port 钩子

- 导出 SDK 的 `fenestra_z63_sdk.h` 已导出 `camera.video.quality/v2` 指针无关线格式；
  `include/h265_quality_service.h` 只做兼容别名，不复制地址。
- `external_owner` 继续保护已存在的非本插件活动档，避免抢写。
- 当前 C2.01 worker 没有 SL-18 `FX_EVENT_STOP` 投递；插件已实现 stop 清理路径，但该路径需要
  Port 提供 stop 事件才会在真机触发。
- Port 停用回滚调用 `fx_z63_h265_hook_reset` 原子撤回策略；重新启用前必须由插件再次 SET。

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
