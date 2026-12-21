# prores_ctrl

ProRes 档位读写、writer 描述符改写与退出恢复的纯业务策略模块（阶段 3 拆出）。

- 插件 ID：`prores_ctrl`，产物 `prores_ctrl.wlm` / `prores_ctrl.manifest.json`。
- 默认状态：**关闭**（`switch.default=false`），关闭时保持原厂 HQ 路径。
- 不含任何固件地址、`*_routes.S`、cave 写入或卡 I/O；全部读写经下述服务。

## 依赖的 SDK 服务

- `z63.prores`：`APPLY(grade)` / `RESTORE` / `ROW_BPS`。Port 侧负责原厂
  setter 回读、NCTG 槽位切换与快照回滚；插件只给出档位与改写决策。
- `z63.menu`：`REGISTER(row)` / `UNREGISTER` / `DISPATCH`。插件注册 ProRes
  档位行并处理选择事件。
- `z63.gate`：`SET(feature,on)` / `GET` / `PERSIST` / `RESTORE_FACTORY`。
  开关与配置持久化统一走该服务；APP_READY 前不触发持久化。

## 目录

- `include/prc_policy.h` / `src/prc_policy.c`：纯 C11 策略，仅依赖
  `<stdint.h>` / `<string.h>`，可直接在 host 编译测试。
- `src/module.c`：WLM 入口占位，声明三项服务绑定，不持有地址。
- `plugin.json`：`m6ga.plugin/v1` 清单。

## 从 Fenestra 9085628 提取的规则

来源：`src/platform/z63_c201/prores.c` / `prores.h`、
`prores_writer.c` / `prores_writer.h`、`prores_writer_routes.c` 的策略子集，
以及 `wlm-src/prores_ctrl.c` 的菜单选择规则。

- 档位：HQ=0 / 422=1 / LT=2 / Proxy=3；共享原厂文件类型 4；非法档位拒绝。
- Tone：ProRes Tone 仅 SDR(0) 与 N-Log(2) 合法；合法 Tone 在切档时保留，
  非法 Tone 归零；最终回读不是类型 4 或 Tone>2 返回完整性错误。
- 可写门控：master 关闭、录像中、未准入或非 HQ 且 writer 不可用时不可写；
  HQ 始终可读，选 HQ 即切回原厂类型。
- 停止恢复：空闲时恢复首次捕获的文件类型与 Tone（类型上限 15、Tone 上限
  2），并复位档位为 HQ；录像中延迟恢复，保留捕获供后续 drain 重试。
- 半应用失败：已捕获时置 pending，回滚失败继续保留 captured，不伪造成功。
- writer 编辑：起始块 type 仅把 stock 0 改为 1..3；86 B MOV 模板改为
  `apch/apcn/apcs/apco` 与 19/16/19/22 字节名称（其余补 0）；NCTG 仅在
  HQ + 文件类型 4 + class 0 时置 1；FourCC 将 `apcn/apcs/apco` 归一为 `apch`。
- 路由门：type/template 仅在 master+ready+active 且档位 1..3 时改写；
  NCTG 仅在该租约已激活且本档为 HQ 时补写 class；其余保持原厂结果。
- 码率行：仅非 HQ 且命中前 12 条 stock 行时按 220/147/102/45、分母 220
  圆整到 `0x100000` 单位；未命中、关闭或前像漂移一律返回 stock 值。
- 租约退役：4 槽队列，只有捕获的所有者一致且 token 不冲突时才置
  pending；队列满返回失败，由持有锁的一侧逐条消费。
- 菜单：选项越界或重复选择触发刷新；不可写或录制中返回只读提示；保存的
  合法档位与当前不一致且可写空闲时触发恢复。

## 构建与测试

- 入口：`src/module.c` 导出 `fenestra_module_entry`；构建使用
  `scripts/build_plugin.py prores_ctrl --compile`，需 `FENESTRA_SDK_DIR`
  指向导出的 SDK 头目录。
- Host 测试：`python tests/run_tests.py`（自动编译
  `tests/prc_policy_test.c` + `src/prc_policy.c`，不生成仓库内构建产物）。

## 验收边界

当前仅通过 host 单元测试、清单校验与脱敏检查；未使用 SDK 编译 WLM、未跑
QEMU、未上真机、未验证真实录像 FourCC/NCTG 与卡持久化。
