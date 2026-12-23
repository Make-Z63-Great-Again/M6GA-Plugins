# dehaze

Z6III C2.01 照片去雾的纯业务策略插件（阶段 3 拆出；WLM 入口仍为占位）。

- 插件 ID：`dehaze`，产物 `dehaze.wlm` / `dehaze.manifest.json`。
- 默认状态：**关闭**（`switch.default=false`）。
- 不含任何固件地址、前像地址、`*_routes.S`、cave 写入、卡 I/O 或全局状态。

## 来源与边界

提取自 M6GA-Fenestra 提交 `9085628` 的 `src/platform/z63_c201/dehaze.c`、
`dehaze.h`，以及 `src/platform/z63_c201/menu.c` 中去雾开关的点击规则，
依据 `M6GA-SPLIT-DESIGN-20261221` §1.2、§2、§4。

只迁移业务决策：强度档位、arm/select/rollback 状态机、写入回读错误映射、
失败回滚、菜单点击与显示规则、诊断字段。五个原厂窗口、Picture Control
setter 前像、真实设置读写原语和 `z63.dehaze` 服务封装全部留在 Port 侧。
许可证见仓库根目录的 `LICENSE`（PolyForm Noncommercial 1.0.0）和 `EXCEPTIONS.md`。

## 目标与依赖

- 机型/固件：Nikon Z6III C2.01；策略来源固定为 M6GA-Fenestra `9085628`
  （SDK ABI 1）。
- 容器：沿用阶段 1 脚手架，`kind=portable`、`required=0x310000`
  （QUERY | FILES | MENU | BINDING）；最低 BOOT/Port 组合在服务冻结后确定。
- 服务：`z63.dehaze`（受控前像检查与 Picture Control 设置回读）、
  `z63.gate`（开关/允许状态）、`z63.menu`（注册与派发）。
- 菜单：`设置 > Fenestra > 照片功能 > 去雾`；显示关/低/中/高。
- 配置：本切片不读写卡或持久化；后续 `z63.gate` 持久化必须在
  APP_READY 之后。
- 冲突：未声明静态冲突；重复服务占用、前像不符或未准入由 Port 拒绝。
- 停用：保持开关关闭，或不安装 WLM / 按框架约定使用 `.wlm.disabled`。

## 策略模块

`include/dehaze_policy.h` + `src/dehaze_policy.c`，纯 C11，无 SDK 头、无 I/O、
无隐式全局状态，状态由调用方持有并串行访问：

- 档位：关=0、低=1、中=2、高=3；Route B 直接把 1/2/3 映射为原厂选择器值；
  仅低/中/高可选中，原值只接受 0..3。
- Arm：依次检查前像钩子是否存在、前像结果、setter 前像、当前设置值；
  保存原值后写低档并回读。钩子缺失返回 `CAPABILITY`，前像不符传播其错误，
  setter 前像不符返回 `INTEGRITY`，原值越界返回 `STATE`。
- 回读：setter 返回值必须恰为 1，否则 `IO`；回读不等于目标值返回
  `INTEGRITY`；两者都通过才是 `OK`。
- Select：空端口、未激活或档位越界返回 `STATE` 且不改 `last_error`；
  setter 前像失效返回 `INTEGRITY`；写入失败保留原 applied/strength 并记录
  错误，由调用方尽力恢复上一选择器值。
- Rollback：空端口返回 `ARGUMENT`；未激活直接 `OK` 且保留 `last_error`；
  激活时先查 setter 前像，成功写入原值后清激活并把强度归关；失败保持激活
  以便重试，不伪造成功。
- 诊断：前像未知/通过/失败对应 `0/+1/-1`，provider 为激活 0/1，
  `last_error` 初始为 `CAPABILITY`，关闭时强度恒为 0，路由恒为
  `picture_control`。
- 菜单：关闭时点击请求开启；已开启且强度低于高档时升一档；已是高档时请求
  关闭；显示值在开关关闭或越界时归关。
- 已知上游歧义：同一提交的 `photo_color.h` 注明 `0x05000590` 是
  Active D-Lighting（后来查明也不对，见下条），而 Picture Control 是
  `0x07000f12`；本策略保留
  `dehaze.c/.h` 的 `0x05000590` 作为 Port 白名单内的不透明设置键，不自行
  改写真实键语义。真机接入前必须由 Port 确认真实键与输出效果。
- **2026-12-23 对照 C2.01 原厂程序核实：不能按现有映射接线。**
  `0x05000590` 是照片的“美肤效果”（Skin softening），此前写成动态
  D-Lighting 是误判。原厂把它显示为 0=HIGH、1=NORM、
  2=LOW、3=OFF。本策略写入的低=1、中=2、高=3 实际是标准、低、关：选
  “高”反而会关掉美肤效果，效果与名称相反。它也不是去雾算法，原厂
  菜单里已有同样的设置。在有真正的去雾处理之前，入口保持占位，不加菜单行。

## 测试与验收边界

- 主机测试：`python3 -B tests/run_tests.py` 编译并运行
  `tests/dehaze_policy_test.c`；`python3 -B tools/check_public_export.py`
  单独校验公开导出脱敏。
- 已通过：纯策略主机单测 82/82；清单/默认关闭/无裸地址/无路由汇编检查；
  公开导出 0 违规。
- 未做：SDK 编译 WLM 与真实模块接线（`src/module.c` 为占位）、QEMU、
  真机开关/回读/回滚/输出对比；本仓不写卡、不写 Flash/NVM。
