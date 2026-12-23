# r3d_ne

R3D NE 便携 WLM 插件：策略代码与真实 `FxModuleServices` 适配层同编。

## 来源与边界

- 提取自 M6GA-Fenestra 提交 `9085628` 的 `src/platform/z63_c201/r3d_ne.c`、`r3d_ne.h` 与 `wlm-src/r3d_ne.c`，依据 `M6GA-SPLIT-DESIGN-20261221` §1.2、§2。
- 只迁移业务决策：格式/命名条件、26 站点状态分类与切换计划、服务请求校验、菜单与配置恢复规则、20 字节配置编解码。
- 站点指令与原周期 cave 布局、写入/快照/回滚原语、`*_routes.S` 全部留在 Port 服务侧；本插件不含任何固件地址或汇编。

## 目标与依赖

- 机型/固件：Nikon Z6III C2.01。SDK 提交对应 M6GA-Fenestra `9085628`（ABI 1）。
- 容器：`kind=portable`、`required=0x350000`（QUERY | FILES | MENU | BINDING）；Entry ABI 1。
- 默认状态：**关闭**（`switch.default=false`）。
- 服务：`camera.video.r3d_ne` v1（STATUS/SET/CLEAR；SET 16 字节、STATUS 24 字节），`camera.card.config`（配置读写）。
- APP_READY 门禁：先通过无副作用的 `z63.file` attach 探测确认 APP_READY，再打开 `camera.card.config`；目标缺少该探针时，延迟到首个原生 UI 事件后才触卡。
- 配置：插件自己的记录文件（文件名由 Port 决定），开头 20 字节有效，magic `0x52334431`、version 1，`value0` 仅接受 0/1。
- 冲突：未声明服务冲突；实际站点占用与 cave 冲突由 Port 服务拒绝。

## 策略模块

`include/r3d_ne_policy.h` + `src/r3d_ne_policy.c`，纯 C11，无 SDK 头、无 I/O、无全局状态：

- Hook 决策：TENC fmt 7 → 返回 2、fmt 6 → NRAW 续行；NEV fmt 7 → 命名/DCF 选择器 13、标志 1；DCF 类型 13 → `R3D`、>12 → 沿用原 join、否则空；selector 3/0 → 两条 SVC 分支；container selector 5 → `0x17`；mode 3 → NR3D 模板；FourCC 识别 `NRAW`/`NR3D`；模板魔数 `NRAW` → `NR3D`。
- 状态机：按站点（26 个 stock/target）与 cave（zero/expected）分类为 FOREIGN/STOCK/CAVE/ARMED；enable 仅允许 stock+zero；disable 对 stock+zero 为 no-op、对未知 cave 拒绝、其余允许恢复。
- 服务/菜单：SET 校验顺序（参数 → STALE → BUSY → CAPABILITY）、CLEAR 错误映射、模式可用性、配置恢复判定、16 次 busy 重试上限、状态记录填充与配置编解码。
- 修正：原 `wlm-src/r3d_ne.c` 的 `submit_enabled()` 每次重提交都会清零 `retries`，`FX_BUSY` 上限实际失效；本策略由调用方保存计数，`r3d_ne_retry_busy()` 真正限制 16 次。

## 验收与停用

- 主机测试：`python3 -B tests/run_tests.py`（编译并运行 `tests/r3d_ne_policy_test.c`）与 `python3 -B tools/check_public_export.py`。
- 已通过：纯策略主机单测 80/80、便携 ABI-1 真实 `.wlm` 的 `-Werror` 编译、公开导出 0 违规。
- 告警与恢复：`FX_BUSY` 由调用方计数并限制 16 次；禁用和 `FX_EVENT_STOP` 均向 `camera.video.r3d_ne` 发 CLEAR 恢复原厂状态。
- 未做：QEMU、真机菜单/录制链路验收；本仓库不写卡、不写 Flash/NVM。
- 停用：保持开关关闭，或将 `r3d_ne.wlm` 按框架约定重命名为 `.wlm.disabled`。
