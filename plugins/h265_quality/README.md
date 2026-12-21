# h265_quality

Z6III C2.01 H.265 五档目标码率插件的纯策略切片。插件默认关闭
（`switch.default=false`），当前只迁移可在主机独立验证的业务决策，不启用运行时写入。

## 纯策略

`include/h265_quality_policy.h` 与 `src/h265_quality_policy.c` 提供：

- 五档比例 100/60/45/30/20%，仅缩放质量行第 7 个 32 位目标码率字，整数截断；100% 保持整行不变。
- 仅接受索引 13..60 中非 8K 的合法行，校验行标志、分辨率、位深与非零码率。
- 菜单编码到行索引的映射：类型 2/3 分别对应 8/10 位，尺寸 7/2/1 对应 5.4K/UHD/FHD。
- 200/240p 速率阈值判定、五档标签，以及 active/tier 原子状态字的纯打包与解包。

Port 继续独占固定地址、`*_routes.S`、快照回滚、锁、录制窗口与 `z63.h265.quality`
服务绑定。本插件目录不包含任何路由汇编或固件地址。

## 清单与入口

- 插件 ID：`h265_quality`；发布版本：`0.1.0`；所需服务：`z63.h265.quality`。
- 入口：`src/module.c`，当前为无写入骨架；策略源码已列入 `sources`，待阶段 3 接入服务与菜单。
- 目标范围：Nikon Z6III C2.01，策略来源固定在 M6GA-Fenestra `9085628`。
- 最低 BOOT/Port：本切片未定义或验证；运行时接入必须由支持 `z63.h265.quality` 的 Port 提供。
- 预期菜单位置（后续接线）：`视频录制 > H.265 画质`；本切片不读取或写入配置、卡、Flash 或 NVM。
- 冲突：自行声明唯一绑定拥有者，不与 Port 或其他插件重复接管该绑定。停用方式：保持开关关闭或不安装 WLM。

## 迁移来源

策略来自 M6GA-Fenestra `9085628` 的
`src/platform/z63_c201/h265_quality.c`、`h265_quality.h` 与
`wlm-src/h265_quality.c` 中的纯决策部分，依据拆分设计 §1.2 与 §2。
原始实现随 M6GA-Fenestra 按 CC BY-NC-SA 4.0 提供，摄影例外见上游
`EXCEPTIONS.md`。

## 验证

`python -B tests/run_tests.py` 编译并执行 `tests/h265_quality_policy_test.c`，
同时检查清单、默认关闭、无裸地址、无路由汇编及 0 违规公开发布检查。
本切片只完成主机策略验证；未接入 SDK 编译、未生成 WLM、未跑 QEMU，也未上真机。
