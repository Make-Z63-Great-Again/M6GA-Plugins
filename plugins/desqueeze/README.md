# 变形反挤压监看（desqueeze）

Nikon Z6III C2.01 后屏变形镜头反挤压监看的 portable WLM 插件，默认关闭。策略计算保留在 WLM 内，运行时通过 `z63.menu` 与 `z63.gate` 服务接线。

> [!IMPORTANT]
> 本插件在首次发布前已从主线 Port（`M6GA-Fenestra` v0.4.0-alpha.3 `99d60bb3`）移除，需配合 `thin-all-20261223` 或后续重新合入相应变形监看路由与 `Z63_FEATURE_DESQUEEZE` 门控服务的 Port 使用。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 编译底座：`M6GA-Fenestra` v0.4.0-alpha.3（ABI 3，`99d60bb3`）
- 运行时依赖：`thin-all-20261223` 或后续重新合入相应服务的 Port
- 依赖服务：`service:z63.menu` v1/v2、`service:z63.gate` v1（目录码 `23u`）
- 冲突插件：无
- 闪存 / NVM：不写入；不含固件地址、路由汇编或直接卡 I/O，仅在已就绪后经 `z63.gate PERSIST` 持久化门控。
- 兼容性说明：`M6GA-Fenestra` v0.4.0-alpha.3 的 `z63_ext_abi.h` 特性目录已不含 `Z63_FEATURE_DESQUEEZE`（目录码 `23u`），且主线已移除 `desqueeze_routes.S` 钩子。

## 功能与使用

- 插件放置：`FENESTRA/PLUGINS/desqueeze.wlm`
- 默认状态：关闭（`switch.default=false`，`always_keep=true`）。
- 菜单位置：设定 -> 扩展功能 -> 视频功能 -> **变形镜头监看**（`cat_video`，`order: 30`）。
- 核心策略（`include/desqueeze_policy.h` + `src/desqueeze_policy.c`）：
  - 支持倍率：关闭、`1.25x`、`1.30x`、`1.33x`、`1.50x`、`1.60x`、`1.80x`、`2.00x`（菜单当前暴露 关 / `1.33x` / `1.5x` / `2.0x` 四档选项）。
  - 居中偶数行裁剪（普通 `54..630` 与整窗 `0..682`）、`shown <-> native` 坐标/高度圆整映射与钳位、AF lit 点等比缩放及变化掩码去重。
  - 将普通/整窗偶数行压缩进 32 位选择值（7/9/7/9 位），作用域严格限制在后屏 LCD（output 0、class 1、1024 宽、`54..630` 行）。
- 停用与回滚：退出时关闭门控、在已确认就绪时持久化并注销菜单行；也可保持开关关闭或重命名为 `desqueeze.wlm.disabled`。

## 测试记录

- 清单校验：`python -B scripts/build_plugin.py desqueeze`（通过）
- 编译产物：`python -B scripts/build_plugin.py desqueeze --compile`（通过，`desqueeze.wlm` 9,484 B，portable EL0，`required=0x310000`）
- 宿主机测试：`python -B -m unittest discover -s plugins/desqueeze/tests -v`（通过，2/2）
- 真机验证：未验证（需配合含变形反挤压路由与目录码 `23u` 门控的 Port）。

## 更新日志

### v0.1.0 (2026-12-26)

- 从 `origin/dev-thin-all-20261223` 迁入并适配 `m6ga.plugin/v1` 规范。
- 内联自包含 `include/fenestra_z63_sdk.h`（对齐 `z63_ext_abi.h`），移除外部头依赖。
- 服务依赖统一使用 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机单元测试。
