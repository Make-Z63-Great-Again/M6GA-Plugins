# C40 连拍（burst_c40）

C40 连拍的菜单开关插件（portable WLM），默认关闭。仅通过 `z63.menu` 与 `z63.gate` 声明和持久化门控状态，不含固件地址，不直接读写卡。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 底座：`M6GA-Fenestra` v0.4.0-alpha.3（ABI 3，`99d60bb3`）
- 依赖服务：`service:z63.menu`（v2）、`service:z63.gate`（v1）
- 冲突插件：无
- 闪存 / NVM：不写入，仅通过 `z63.gate` 持久化 `GATE.CFG` 中的 `Z63_FEATURE_BURST_C40`（功能码 `35`，bit `34`，默认关闭）
- **服务端支持现状（重要）**：
  - 最新版 `M6GA-Fenestra` v0.4.0-alpha.3 的 `z63_ext_abi.h` 与 `z63_ext_gate.c` 已登记 `{Z63_FEATURE_BURST_C40, 34u, "burst_c40"}`，菜单分类页 `FX_Z63_MENU_PLACE_CAT_PHOTO` 亦受支持。
  - **但该版本 Port 尚未包含 C40 抽帧 / 预拍张数路由逻辑**（无 `burst_c40.c` / `burst_c40_port.c`，也没有读取 `Z63_FEATURE_BURST_C40` 的 Hook）。因此当前打开此开关仅更新 `GATE.CFG` 的 bit 34，**不会实际改变 C60 连拍帧率**，需待扩展 Port 合入 `burst_c40` 路由后才会生效。

## 功能与使用

- 插件放置：`FENESTRA/PLUGINS/burst_c40.wlm`
- 菜单位置：设定 -> 扩展功能 -> 照片 -> **C40 连拍**（`cat_photo`，`order: 6`，行 ID `burstc40.gate`）
- 目标行为（需支持 `burst_c40` 路由的扩展 Port）：
  - 打开后，将快门释放模式设为 C60 时按每秒约 40 张拍摄；C15、C30、C120 不变。
  - 开关在相机空闲约 0.2 秒后生效，连拍途中不会改变。
  - 切换后需重新选择一次 C60 或预拍时间，以便相机重新计算预拍张数。
- 停用与回滚：在菜单中关闭开关，或移除 / 改名 `burst_c40.wlm`。

## 测试记录

- 宿主机测试：`python -B -m unittest discover -s plugins/burst_c40/tests -v`（通过，3/3：清单/README 校验、与最新版 `z63_ext_abi.h` / `z63_ext_gate.c` ABI 对齐校验、`module.c` + `m6ga_menu2_toggle.h` 完整交换契约测试）
- 构建校验：`python -B scripts/build_plugin.py burst_c40` 与 `--compile`（编译结果见本次迁入汇报，portable EL0，`required=0x310000`）
- 真机测试：尚未上过真机。

## 更新日志

### v0.1.1 (2026-12-26)

- 从 `origin/dev-all-features-20261224` 迁入并适配 `m6ga.plugin/v1` 规范与自包含结构。
- 内联 `include/m6ga_menu2_toggle.h` 与对齐 `M6GA-Fenestra` v0.4.0-alpha.3 的 `include/fenestra_z63_sdk.h`，移除 `..` 路径依赖。
- `plugin.json` 补齐 `maintainers` 并为 `requires` 统一添加 `service:` 前缀。
- 补充 `Makefile`、标准五节 `README.md` 与宿主机契约单元测试，如实记录当前 Port 缺少 `burst_c40` 路由的现状。
