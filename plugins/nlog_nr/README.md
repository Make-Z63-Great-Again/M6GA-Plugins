# nlog_nr

N-Log 高 ISO 降噪档位、Log 互锁、帧写入判定与退出恢复的纯业务策略模块
（阶段 3 拆出）。

- 插件 ID：`nlog_nr`，产物 `nlog_nr.wlm` / `nlog_nr.manifest.json`。
- 默认状态：**关闭**（`switch.default=false`），关闭时保持原厂路径。
- 不含任何固件地址、帧偏移写入、`*_routes.S`、cave、TDNR 表数据或卡 I/O；
  全部原生设置读写经下述服务，函数体不持有地址。

## 依赖的 SDK 服务

- `z63.tone`：`READ(level, file_type)` / `WRITE(level)`。应用、回读、失败
  回滚与恢复直接由插件发起；Port 只做白名单和 APP_READY 校验。
- `z63.log_curve`：查询当前选中的 Log 类型，用于 N-Log 互锁。
- `z63.menu`：注册降噪档位行（高 / 标准 / 低 / 关）并分发选择事件。
- `z63.gate`：master 开关、功能准入与持久化；默认关闭，APP_READY 前不持久化。
- `z63.nlog_nr` v2：插件发布 `CONFIGURE(plan)` 标量计划并轮询
  `TAKE_REQUEST` 菜单请求；Port 只保留同步钩子（reason-115、帧构建）、
  原厂查询与失活回滚，不再持有 apply/restore 状态机。

## 目录

- `include/nlog_nr_policy.h` / `src/nlog_nr_policy.c`：纯 C11 策略，仅依赖
  `<stdint.h>`，无 SDK 头、无 I/O、无全局状态，可直接在主机编译测试。
- `src/module.c`：WLM 入口，执行策略、调用 tone 事务并向 Port 发布钩子计划。
- `plugin.json`：`m6ga.plugin/v1` 清单，`switch.default=false`。

## 从 Fenestra 9085628 提取的规则

来源：`src/platform/z63_c201/nlog_nr_runtime.c` / `.h`（迁出前）与 `item51.c` 中的
N-Log NR 状态读取，配套 `docs/z63-item51.md` 的行为说明。

- 档位：关=0 / 低=1 / 标准=2 / 高=3，共 4 档；越界档位一律拒绝。
- 激活条件：master 打开且 `allow_nlog_nr` 准入；若 Log 类型可读且已选，
  只有 N-Log 激活，S-Log3 / Log3G10 保持原厂路径；Log 类型未选或值非法时
  按默认 N-Log 处理（与原厂 getter 返回失败一致）。
- 启用播种：开启功能时，若原生档位可读且在 0..3 内，用它初始化菜单选中值
  并标记已选；即使原生值为关也标记已选。非法或不可读时不改选中状态。
- reason-115 重定向：原厂结果原样透传，仅当原厂结果等于 2、tone 槽为
  H.265 N-Log 或 ProRes N-Log、且功能激活时改写为 0；其余键（含 N-RAW /
  R3D）不受影响。档位选为“关”但功能仍激活时同样重定向。
- 帧判定：帧与快照有效、快照 tone 等于 2、功能激活、文件类型可读且为
  H.265(3) 或 ProRes(4) 时才允许改写；否则保持原样。原厂档位越界时回落为
  关/0，输出 `nr_enabled = (level != 0)`。
- 应用事务：先按“档位合法 → 功能激活 → 非录制忙”顺序校验；读取当前档位，
  写入目标档位并回读校验，再选中菜单档位。写入失败、回读失败/不一致或选中
  失败必须回滚到读取到的当前档位，且不修改选中状态、不记录备份。
- 备份与恢复：应用成功时仅在尚未备份的情况下记录首次改动前的原厂档位，
  后续多次改档保留最初值；恢复时无备份为空操作，有备份则写回并校验回读，
  只有成功才清除备份；失败保留备份以便重试。
- 菜单当前值：master 或功能准入关闭、未选中、值超出 0..3 时一律回落显示
  “关”（与原厂 item51 getter 一致，不额外叠加 Log 互锁）。

## 构建与测试

- 入口：`src/module.c` 导出 `fenestra_module_entry`；构建需
  `FENESTRA_SDK_DIR` 指向导出的 SDK 头目录（含 `fenestra_sdk.h`）。
- Host 测试：`python -B tests/run_tests.py`，自动查找 `gcc`/`clang`
  编译并运行 `tests/nlog_nr_policy_test.c` + `src/nlog_nr_policy.c`，
  同时校验清单、默认关闭、无裸地址、无路由汇编、v2 模块编译及公开发布
  0 违规。

## 来源与许可

原实现随 M6GA-Fenestra 按 CC BY-NC-SA 4.0 提供，摄影例外见上游
`EXCEPTIONS.md`。

## 验收边界

当前已通过 host 单元测试、v2 模块编译、清单校验与脱敏检查；本分支未跑
QEMU、未上真机，未验证真实帧 NR 写入、菜单接线与卡持久化；本仓库不写卡、
不写 Flash/NVM。现有 `z63.menu` 仅注册功能行，原生档位页仍是 Port 兼容
入口并把点击转为 `TAKE_REQUEST`，完整自声明待 `z63.menu v2`。
