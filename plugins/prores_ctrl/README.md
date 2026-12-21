# prores_ctrl

ProRes 档位读写、writer 描述符改写与退出恢复的 portable ABI-1 WLM。
纯业务决策仍在 `src/prc_policy.c`，实际命名服务调用在 `src/module.c`。

- 插件 ID：`prores_ctrl`，产物 `prores_ctrl.wlm` / `prores_ctrl.manifest.json`。
- 默认状态：**关闭**（`switch.default=false`），关闭时保持原厂 HQ 路径。
- 不含固件地址、`*_routes.S`、cave 写入或直接卡 I/O；模块不会调用
  `z63.gate SET` 强制开启，只响应服务返回的启用状态。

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
- `src/module.c`：`FxModuleServices` / `FxServiceModule` 异步状态机。依次绑定
  `z63.gate`、`z63.menu`、`z63.prores`；默认关闭时不打开 ProRes、不注册菜单、
  不持久化。启用后注册并显示菜单，用 `prc_menu_select` 处理
  `FX_EVENT_ACTION` 的 `event_value`（0..3），再由 `prc_plan_apply` 驱动
  `z63.prores APPLY`。`z63.gate PERSIST` 只在 gate/prores 均打开、菜单已注册且
  `z63.gate GET` 返回启用后发出；服务端仍保留 APP_READY / booted 硬门，早于
  APP_READY 的打开只返回 `FX_INTERRUPTED` 并重试，不触发卡 I/O。
- 关闭特性或收到 `FX_EVENT_STOP` 时，模块通过 `prc_plan_master_off` /
  `prc_plan_restore` 调用 `z63.prores RESTORE`，忙时保留 pending 重试并注销菜单；
  平台停止时的服务 `DETACH` 仍兜底恢复首次捕获的原厂文件类型与 Tone。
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

- 入口：`src/module.c` 导出 `fenestra_module_entry`。使用 SDK 的
  `build_module.py`、`clang` 与 `ld.lld` 编译 portable ABI-1 `.wlm`；默认启用
  `-Werror`，并保留被入口真正调用的策略段：

  ```powershell
  python -B "$env:FENESTRA_SDK_DIR/build_module.py" plugins/prores_ctrl/src/module.c `
    --id prores_ctrl --version 0.1.0 --portable --required 0x310000 --optional 0x0 `
    --feature-id org.m6ga.prores_ctrl `
    --include-dir plugins/prores_ctrl/include `
    --source plugins/prores_ctrl/src/prc_policy.c `
    --requires service:z63.prores --requires service:z63.menu --requires service:z63.gate `
    --emit-manifest --output-dir build/prores_ctrl
  ```

- Host 测试：`python tests/run_tests.py` 编译并运行 `tests/prc_policy_test.c`
  与 `src/prc_policy.c`。设置 `FENESTRA_SDK_DIR` 时还编译并运行
  `tests/prores_ctrl_module_test.c`，验证默认关闭、APP_READY 前无请求、服务调用
  顺序、忙重试、关闭/STOP 恢复与菜单注销。

## 验收边界

当前已验证 host 策略测试与异步服务契约 fixture、公开导出 0 违规，以及指定 SDK
下的 portable ABI-1 `.wlm` 编译与 `.map` / 符号 / 字节检查。尚未跑 QEMU、未上真机，
未验证真实录像 FourCC/NCTG、真实卡持久化或真实 UI 事件源；这些边界不能由 host
测试代替。
