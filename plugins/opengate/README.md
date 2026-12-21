# opengate

N-RAW 4K/6K、ProRes 与 H.265 3:2 Open Gate 的插件侧策略与运行时发布器。
插件默认关闭（`switch.default=false`）。格式/档位策略表、几何/改写规则、
plan 与 AF 状态机在本插件；Port 只保留固定固件地址、hook、单写者锁、
缓冲区占用/释放、还原原语与快照/回滚，不把任何地址或指针传入插件。

## 插件内容

- `include/opengate_policy.h` 与 `src/opengate_policy.c`：纯策略状态机
  （plan 选择、10 个几何表字同步/回退、plan 记录与 N-RAW 头改写、dims/
  传感器拷贝、leaf 规则、分类器、replan/逐帧 plan、帧适配与 AF map）。
- `include/opengate_config.h` 与 `src/opengate_config.c`：C2.01 表格配置，
  镜像 `z63.opengate/v2` 的 `FxZ63OpenGatePolicySet` 与
  `FxZ63OpenGateAfPolicySet`（不含 `expected_revision`），提供
  `og_policy_config()` / `og_af_policy_config()`。
- `src/module.c`：运行时发布状态机。打开 `z63.opengate` v2，读取 STATUS
  的 revision，依次发布 POLICY 与 AF_POLICY，每次从 reply.value[0] 更新
  revision；遇到 `FX_STALE`/`FX_BUSY` 回到 STATUS 重读后重试。收到
  `FX_EVENT_STOP` 时关闭绑定（`FX_BIND_CLOSE`），由 Port 的 DETACH 路径
  还原 stock 几何并丢弃策略；空闲时立即还原，录制进行中则延迟到空闲。
  模块不读卡、不写 Flash/NOR/NVM，不写任何裸地址。

`FX_STALE` 表示 revision 不匹配或绑定属于其他 owner；Port 对无效表、
非零 reserved、越界值返回 `FX_ARGUMENT`（fail closed，无有效策略时所有
hook 回落 stock）。

## 清单与入口

- 插件 ID：`opengate`；版本 `0.2.0`；入口 `src/module.c`。
- `sources`：`src/opengate_policy.c`、`src/opengate_config.c`。
- 所需服务：`z63.opengate`、`z63.menu`、`z63.gate`；开关默认关闭。
- 目标范围：Nikon Z6III C2.01，策略来源固定在 M6GA-Fenestra `d75d925`（PR #31）。
- 运行时接入要求 Port 提供 `z63.opengate` v2（POLICY/AF_POLICY 与
  STATUS.revision）。菜单行与功能开关仍由 `z63.menu` / `z63.gate` 决定。
- 资源与配置：无资源文件；不读写卡、Flash 或 NVM。
- 冲突：唯一绑定拥有者；停用方式为保持开关关闭或不安装 WLM。

## 迁移来源

策略来自 M6GA-Fenestra `origin/main`（`d75d925`）的
`src/platform/z63_c201/opengate.c`、`opengate.h` 与 `opengate_af.c`
（PR #31），依据 `M6GA-SPLIT-DESIGN-20261221.md` §1.2 与 §2。原始实现随
M6GA-Fenestra 按 CC BY-NC-SA 4.0 提供，摄影例外见上游 `EXCEPTIONS.md`。

## 验证

`python -B tests/run_tests.py` 编译并执行：

- `tests/opengate_policy_test.c`（策略状态机单元测试）；
- `tests/opengate_config_test.c`（表格配置与 wire ABI 检查）；
- `tests/opengate_module_test.c`（需要 `FENESTRA_SDK_DIR`；模拟
  OPEN/STATUS/POLICY/AF_POLICY/CLOSE，验证 revision 传递、BUSY/STALE
  重试、STOP 关闭绑定）。

同时检查清单、默认关闭、服务名引用、无裸地址、无路由汇编，并运行
`tools/check_public_export.py`。本切片只做主机编译与单测：未生成 WLM、
未跑 QEMU，也未上真机。
