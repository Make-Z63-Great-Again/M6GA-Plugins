# desqueeze

Z6III C2.01 后屏变形反挤压监看的 portable ABI-1 WLM。插件默认关闭
（`switch.default=false`）；策略计算留在 WLM 内，运行时经
`FxModuleServices` 打开 `z63.menu`、`z63.gate` 与 `camera.video.desqueeze`。

## 纯策略

`include/desqueeze_policy.h` 与 `src/desqueeze_policy.c` 提供：

- 倍率档位：关闭 + 1.25/1.30/1.33/1.50/1.60/1.80/2.00（分子
  100/125/130/133/150/160/180/200），非法档位按关闭处理。
- 竖向适配 `fx_z63_desq_fit_height`：只改变行区间，按倍率居中裁剪到
  偶数行，半数舍入到偶数；结果不足 2 行时拒绝并保持原值。
- 整窗适配 `fx_z63_desq_fit_open_rows`：同一算法处理 H.265 整窗
  0..682 行；关闭档不产出覆盖行，由 Port 保持原厂整窗直通。
- 派发编码 `fx_z63_desq_pack_selection`：把普通 54..630 与整窗 0..682
  两组偶数行压缩进一个 32 位值（各取一半后依次占
  7/9/7/9 位），因此 Port 不再保留倍率分子推导或整窗裁剪公式。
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

Port 只留 `desqueeze_routes.S`、原厂窗口/AF/触摸/lit 调用、inset 表读取
（地址在 `.S`）、薄坐标钩子与 feature/APP_READY 门控；策略、倍率表、菜单
文字和两组裁剪后的行区间都在本插件。`camera.video.desqueeze` 收到的值就是 Port
钩子实际采用的普通/整窗 shown 行区间，不再只计数。本插件目录不包含任何路由汇编、
固件地址、直接卡接口或 Flash/NVM 写入；持久化只经已确认 ready 的
`z63.gate PERSIST`。

## 运行时接线

- 依次打开 `z63.menu`、`z63.gate`、`camera.video.desqueeze` v2，再读功能开关。
- 菜单是一行 v2 选项：关 / 1.33x / 1.5x / 2.0x。开关关闭，或 Port 没有
  `camera.video.desqueeze` 时，这一行显示“关”并锁定。开关打开后默认 1.33x。
- 选项变化后，`desqueeze_policy.c` 算出普通与整窗两组显示行，经
  `camera.video.desqueeze` SET 交给 Port；选“关”时发 CLEAR。请求被拒绝时会
  重试，菜单照常响应。
- 功能开关关闭时 Port 自己显示原厂行；插件卸下后 Port 会清掉显示行。

## 清单与入口

- 插件 ID：`desqueeze`；版本：`0.1.0`；入口：`src/module.c`。
- 所需服务：`z63.menu`、`z63.gate`、`camera.video.desqueeze` v2；服务契约使用 catalog
  feature id 23。
- 目标：Nikon Z6III C2.01；策略来源固定在 M6GA-Fenestra `9085628`。
- 最低 BOOT/Port：需提供 `z63.menu`/`z63.gate` 的 Port 且 `cfgmenu`
  服务门控允许模块；真机版本组合未验证。
- 预期菜单位置：`视频录制 > 变形反挤压`。
- 冲突：`org.m6ga.desqueeze` 与菜单行由本插件唯一声明，不与 Port 或其他插件重复接管。
- 停用方式：保持开关关闭，或不安装/将 `desqueeze.wlm` 重命名为 `.wlm.disabled`。

## 迁移来源

提取自 M6GA-Fenestra `9085628` 的 `src/platform/z63_c201/desqueeze.c`、
`desqueeze.h` 的完整策略与菜单，依据 `M6GA-SPLIT-DESIGN-20261221.md` §1.2、§2。
原始实现随 M6GA-Fenestra 按 CC BY-NC-SA 4.0 提供，摄影例外见上游 `EXCEPTIONS.md`。

## 验证

`python -B tests/run_tests.py` 编译并运行 `tests/desqueeze_policy_test.c`，
同时校验清单、默认关闭、无裸地址、无 `*_routes.S` 以及公开发布 0 违规。
设置 `FENESTRA_SDK_DIR` 时还会编译运行
`tests/desqueeze_module_contract_test.c`，用真实 SDK 头验证异步服务
请求/回复、菜单选择对应的显示行、开关关闭与重开、请求被拒绝后的重试，以及
Port 没有该服务时菜单锁定。

portable WLM 由 SDK `build_module.py` 配合 LLVM clang/ld.lld 和
`-Werror` 构建；`.wlm` 为 v2 容器、entry ABI 1、portable identity。
主机服务契约、缓冲区检查不等于 QEMU、真机画面、录制文件或热卸载验收。
