# 高速连拍 RAW（raw_precapture）

Nikon Z6III C2.01 C15/C30/C60/C120 HE/HE* 高速连拍 RAW 预拍摄策略与 8 槽保活账本 portable WLM 插件，默认关闭。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座：M6GA-Fenestra Port `v0.5.2-beta.3`（Core ABI 3）。
- 依赖服务：`service:z63.raw.precapture` v1、`service:z63.gate` v1、`service:z63.menu` v1/v2
- 冲突插件：无
- 闪存 / NVM：不写入；不含固件地址、汇编、卡 I/O 或对象指针。

## 功能与使用

- `make pack` 使用 FAT32 短文件名 `FENESTRA/PLUGINS/rawprec.wlm`。独立构建仍生成 `raw_precapture.wlm`。
- 默认状态：关闭（`switch.default=false`）。
- 启用路径为 **设定 › 扩展功能 › 照片 › RAW 预拍摄**。打开后进入 **照片拍摄菜单 › 图像品质 › RAW 预拍摄**（原厂页 `2/0x02E`）。两处共用功能码 39。分级加载时关闭插件会卸载原厂页入口，可从扩展功能重新开启。
- 照片 **i › 图像品质** 使用原厂画质选择器，扩展开关仍在上述两处。原版 beta.3 仅支持本插件的主菜单修复。配套本地测试 Port `v0.5.2-beta.4` 后，C15、C30、C60 的 HE / HE★ 档可在 i 菜单选择 RAW 或 RAW+JPEG。本地测试版 R12.10（Port `v0.5.2-beta.25`）在 C120 可选 RAW，进入 C120 或重开插件后应先等取景显示与所选画质一致。仅在当前 C120 计划已确认且缓冲通过校验时加入 RAW，实际 NEF 文件仍待机身验收。
- 使用分级启动包时需更新整个 `BOOTPKG.BIN`。保留原版启动文件，回退时将对应版本的两个文件一起还原。
- 核心策略：
  - `include/raw_pc_ring.h` + `src/raw_pc_ring.c`：8 槽有界 HE strip 保活账本（`pin` / `duplicate` / `full` / `unpin` 及饱和诊断计数）。
  - `include/raw_pc_policy.h` + `src/raw_pc_policy.c`：C15/C30/C60/C120 释放档与 HE/HE* 压缩校验、HSFC 谓词与组合门、退出高速连拍恢复判定、有效画质 `0x2403` 镜像、HE strip 几何/长度/对齐校验、准入与回填描述符及 JPEG 预览校验。
  - `src/module.c` 按 `raw_precapture` 查询开关。启用后读取快照、发布计划并核验状态，关闭时发送空计划。
- 停用与回滚：关机/退出不会擅自改写用户已保存的 `GATE.CFG` 开关；可从扩展功能关闭。更改散装插件文件名不会影响分级启动包。

## 测试记录

- 清单校验：`python -B scripts/build_plugin.py raw_precapture --channel beta`（通过）
- 编译产物：`python -B scripts/build_plugin.py raw_precapture --channel beta --compile`（通过，portable EL0，`required=0x310000`）
- 宿主机测试：`python -B -m unittest discover -s plugins/raw_precapture/tests -v`（通过，3/3）
- QEMU AArch64 `virt` 离线回归通过。对照 beta.3 的包内 WLM，新增图像品质页注册，照片页关与扩展页开共用开关 39。配套 Port 的选择器夹具核对了两种布局、13 项标签、逐项选择、拨轮、图标与关闭回退。设置服务和显示输出采用模拟数据。
- 真机交互、冷启动及 NEF 实拍配对阻塞待验收。

## 更新日志

### v0.1.3 (2026-12-30)

- [fixed] 配套支持 C120 预备计划的 Port 时，在 JPEG 档校验当前 C120 与 HE / HE★ 设置。选择 RAW 后首帧可直接使用已确认档位。JPEG 本身仍仅规划 JPEG，未确认档位和无效缓冲保留原厂路径。
- [compat] 旧 Port 拒绝预备请求时回退到原有 RAW 配置。实际快门时序与 NEF 落盘待机身验证。

### v0.1.2 (2026-12-29)

- [fixed] 恢复原厂图像品质页注册，保留扩展总开关。两个入口共用一次写入与持久化，失败后回读状态。
- [compat] 原厂页注册不受支持时保留扩展开关。停止时排空菜单请求、释放预拍绑定并通知生命周期服务。
- [compat] 仅接受 `raw_precapture` 对应的功能码 39。旧编号、超出范围或格式错误的回复不触发开关读写和业务操作，稍后重新查询。
- [fixed] 仅为有效的高速 RAW 或 RAW+JPEG 快照启用计划。状态回读不一致时撤销，关闭开关或退出时释放业务绑定。宿主覆盖模拟撤销和恢复，半按取消、缓存寿命及实际 NEF 配对仍待真机验收。

### v0.1.1 (2026-12-28)

- [compat] 仅接受 `raw_precapture` 对应的功能码 39，否决旧编号或格式错误的回复。
- [fixed] 不再劫持全局原厂 HSFC 谓词和有效画质 `0x2403`，恢复原厂参数表选择，避免扰动 C120 配置与 rXXX 缓存估计。
- [fixed] 对齐 Port 四挂点修复：计划撤销后仍将保留的 strip 归还原厂释放，并补齐 NEF 宽高字段，避免池耗尽死机和 0×0 黑图。
- [changed] 非 6064x4040 条带（含尺寸未证实的 C120 裁切）在准入阶段 fail-closed 拒绝并回退原厂；半按取消、缓存寿命与实际 NEF 配对仍待真机验收。

### v0.1.0 (2026-12-26)

- 默认关闭也能注册菜单。按名称查询开关，关闭时清除预拍计划，统一 RAW 与 RAW+JPEG 的状态核验。
- 从 `origin/dev-thin-all-20261223` 迁入并适配 `m6ga.plugin/v1` 规范。
- 内联自包含 `include/fenestra_z63_sdk.h` 与 `include/m6ga_menu2_toggle.h`（对齐 `z63_ext_abi.h` 与 `origin/thin-all-20261223` ABI），移除 `../../include` 外部依赖。
- 服务依赖统一使用 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机单元测试。
