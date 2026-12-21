# desqueeze

Z6III C2.01 后屏变形反挤压监看的纯业务策略切片。插件默认关闭
（`switch.default=false`），当前只迁移可在主机独立验证的倍率、取景框、
坐标映射与 AF 点策略，不含运行时写入。

## 纯策略

`include/desqueeze_policy.h` 与 `src/desqueeze_policy.c` 提供：

- 倍率档位：关闭 + 1.25/1.30/1.33/1.50/1.60/1.80/2.00（分子
  100/125/130/133/150/160/180/200），非法档位按关闭处理。
- 竖向适配 `fx_z63_desq_fit_height`：只改变行区间，按倍率居中裁剪到
  偶数行，半数舍入到偶数；结果不足 2 行时拒绝并保持原值。
- 坐标换算 `fx_z63_desq_map_y` / `fx_z63_desq_scale_height`：shown 与
  native 窗口之间圆整映射并钳位；AF 高度最小为 2，零输入保持原值。
- 作用域 `fx_z63_desq_window_in_scope` / `fx_z63_desq_window_policy`：
  仅后屏 output 0、class 1、完整宽度 1024 且原厂行 54..630 的电影窗口
  （整窗 1024×682）返回 `APPLY`；非 LCD output 返回 `IGNORE`，不触碰
  已有 LCD 映射；LCD 输出但不匹配 scope 或无法保存时返回 `CLEAR`。
- 有效映射校验 `fx_z63_desq_active_mapping`：倍率关闭、映射为空、行区间
  反向或 shown 高度不小于 native 高度时拒绝。
- 对焦点 `fx_z63_desq_adjust_lit_points`：Port 传入 inset 后按 shown 窗口
  等比缩放 AF 点矩形，最多 299 点；与 16:9 基准高度差不超过 9 行时保持原厂。
- 蒙版变化 `fx_z63_desq_mask_delta`：仅当有效倍率变化时更新已见倍率并返回
  变化位，避免重复刷新。

Port 继续独占固定地址、`desqueeze_routes.S`、原厂回调、inset 表读取、
item51 特性门控与原子状态槽、录制忙检查和快照回滚。本插件目录不包含任何
路由汇编或固件地址，不写卡、Flash 或 NVM。

## 清单与入口

- 插件 ID：`desqueeze`；版本：`0.1.0`；入口：`src/module.c`（占位，当前返回 0）。
- 所需服务：`z63.menu`、`z63.gate`；后续接线用于注册菜单行与读取特性开关。
- 目标：Nikon Z6III C2.01；策略来源固定在 M6GA-Fenestra `9085628`。
- 最低 BOOT/Port：本切片未验证；运行时接入需 Port 提供服务绑定并托管视图状态。
- 预期菜单位置：`视频录制 > 变形反挤压`；本切片不进行菜单或配置写入。
- 冲突：`org.m6ga.desqueeze` 与菜单行由本插件唯一声明，不与 Port 或其他插件重复接管。
- 停用方式：保持开关关闭，或不安装/将 `desqueeze.wlm` 重命名为 `.wlm.disabled`。

## 迁移来源

提取自 M6GA-Fenestra `9085628` 的 `src/platform/z63_c201/desqueeze.c`、
`desqueeze.h` 中的纯策略部分，依据 `M6GA-SPLIT-DESIGN-20261221.md` §1.2、§2。
原始实现随 M6GA-Fenestra 按 CC BY-NC-SA 4.0 提供，摄影例外见上游 `EXCEPTIONS.md`。

## 验证

`python -B tests/run_tests.py` 编译并运行 `tests/desqueeze_policy_test.c`，
同时校验清单、默认关闭、无裸地址、无 `*_routes.S` 以及公开发布 0 违规。
本切片只完成主机策略验证；未编译 WLM、未跑 QEMU、未上真机。
