# dehaze

Z6III C2.01 照片去雾插件。策略、档位循环、菜单动作与诊断由 `dehaze.wlm` 持有；默认关闭（`switch.default=false`）。

## 来源与边界

业务决策从 M6GA-Fenestra `9085628` 的 Port 实现提取，并在拆分基线 `0e7d8876` 上完成整功能迁移：

- `include/dehaze_policy.h` 与 `src/dehaze_policy.c`：无 SDK、无 I/O 的纯 C11 状态机，负责 arm/select/rollback、写后读回判定、失败恢复、档位循环与诊断映射。
- `src/module.c`：通过便携 SDK 打开 `z63.dehaze`、`z63.gate`、`z63.menu`，用现有 `z63.menu` 注册 ID 33；一次只保留一个在途请求。
- `plugin.json`：默认关闭，依赖上述三个服务，要求 `0x310000`（QUERY、MENU、BINDING）。

Port 只保留 `dehaze_preimage.c`、前像表，以及 `z63.dehaze` v1 原语：五窗口前像检查、setter 前像检查、单键 stock getter、写入并读回原值。插件不包含固件地址、前像摘要、写卡、Flash/NOR/NAND/NVM 写或 `*_routes.S`。

菜单注册当前使用 `z63.menu` v1；后续 menu v2 自声明接线只需替换 `module.c` 中 `OP_MENU_REGISTER` / `OP_MENU_SHOW` 的提交函数与文案来源，策略和服务操作不变。旧版 v1 的菜单文字池仍在 Port，迁移由 menu v2 分支收口。

## 行为

- 首次点击：检查前像与 setter 前像，读取原值，写入低档并读回；全部成功后才打开 gate。
- 已开启时点击：低 → 中 → 高档循环；高档再点击恢复原值并关闭 gate。
- 写入返回不是恰好 `1`：`IO`；读回不等于目标：`INTEGRITY`。Arm 或 Select 失败时尽力恢复原值；回滚失败保持 active 以便重试。
- 外部关闭 gate 或停止事件：若 active 则恢复原值，否则不做 stock 写入。
- 不新增持久化；配置仍由 `z63.gate` / 既有 GATE.CFG 负责。

已知上游语义风险不变：`0x05000590` 在 Port 中作为既有白名单内键保留，不在本单重新研究真实键语义或输出效果。真机接入前仍需确认实际键值与去雾效果；QEMU 和宿主测试不代表真机成像验收。

## 测试

在 M6GA-Plugins 根目录执行：

```powershell
$env:FENESTRA_SDK_DIR = '<M6GA-Fenestra worktree>'
python -B tests\run_tests.py
python -B tools\check_public_export.py
```

`run_tests.py` 运行 82 条纯策略用例；设置 `FENESTRA_SDK_DIR` 后还会编译运行 `tests/dehaze_module_contract_test.c`，覆盖默认关闭、三档循环、前像失败、读回失败恢复、外部关闭与停止回滚。未设置 SDK 路径时该运行时契约会明确标记 skipped。
