# 高速连拍 RAW（raw_precapture）

Nikon Z6III C2.01 C15/C30/C60/C120 HE/HE* 高速连拍 RAW 预拍摄策略与 8 槽保活账本 portable WLM 插件，默认关闭。

> [!IMPORTANT]
> 本插件在首次发布前已从主线 Port（`M6GA-Fenestra` v0.4.0-alpha.3 `99d60bb3`）移除，需配合 `thin-all-20261223` 或后续重新合入 `z63.raw.precapture` v1 服务的 Port 使用。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 编译底座：`M6GA-Fenestra` v0.4.0-alpha.3（ABI 3，`99d60bb3`）
- 运行时依赖：`thin-all-20261223` 或后续重新合入 `z63.raw.precapture` v1 服务的 Port
- 依赖服务：`service:z63.raw.precapture` v1、`service:z63.gate` v1、`service:z63.menu` v1/v2
- 冲突插件：无
- 闪存 / NVM：不写入；不含固件地址、汇编、卡 I/O 或对象指针。

## 功能与使用

- 插件放置：`FENESTRA/PLUGINS/raw_precapture.wlm`
- 默认状态：关闭（`switch.default=false`）。
- 菜单位置：设定 -> 扩展功能 -> 照片功能 -> **RAW 预拍摄**（`cat_photo`，`order: 5`，在完成一次预拍配置后注册/轮询）。
- 核心策略：
  - `include/raw_pc_ring.h` + `src/raw_pc_ring.c`：8 槽有界 HE strip 保活账本（`pin` / `duplicate` / `full` / `unpin` 及饱和诊断计数）。
  - `include/raw_pc_policy.h` + `src/raw_pc_policy.c`：C15/C30/C60/C120 释放档与 HE/HE* 压缩校验、HSFC 谓词与组合门、退出高速连拍恢复判定、有效画质 `0x2403` 镜像、HE strip 几何/长度/对齐校验、准入与回填描述符及 JPEG 预览校验。
  - `src/module.c`：运行时读取 `z63.gate`（目录码 `16u`），开启后拉取 `SNAPSHOT`、计算并发布 `CONFIGURE` 计划、通过 `STATUS` 核验 Port 标量状态与账本计数。
- 停用与回滚：关机/退出不会擅自改写用户已保存的 `GATE.CFG` 开关；也可保持开关关闭或重命名为 `raw_precapture.wlm.disabled`。

## 测试记录

- 清单校验：`python -B scripts/build_plugin.py raw_precapture`（通过）
- 编译产物：`python -B scripts/build_plugin.py raw_precapture --compile`（通过，`raw_precapture.wlm` 13,706 B，portable EL0，`required=0x310000`）
- 宿主机测试：`python -B -m unittest discover -s plugins/raw_precapture/tests -v`（通过，2/2）
- 真机验证：未验证（需配合含 `z63.raw.precapture` v1 服务的 Port）。

## 更新日志

### v0.1.0 (2026-12-26)

- 从 `origin/dev-thin-all-20261223` 迁入并适配 `m6ga.plugin/v1` 规范。
- 内联自包含 `include/fenestra_z63_sdk.h` 与 `include/m6ga_menu2_toggle.h`（对齐 `z63_ext_abi.h` 与 `origin/thin-all-20261223` ABI），移除 `../../include` 外部依赖。
- 服务依赖统一使用 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机单元测试。
