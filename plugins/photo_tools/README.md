# 照片画幅与格式（photo_tools）

Nikon Z6III C2.01 照片画幅与格式 portable WLM 插件（默认关闭），提供原厂四项画幅选择、SDR JPEG/HEIF 偏好、RAW 不裁切切换、Route B `2.39:1` / `65:24` 私有宽幅，以及裁剪几何、RAW 帧决策、NEF 裁剪记录与 XMP 元数据核心。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 底座需求：需配合包含 `camera.photo.tools` v2、`z63.gate` v1 与 `z63.menu` v2 服务的扩展 Port（如 `dev-all-features-20261224` 分支或后续合入 `main` 的版本；标准 `M6GA-Fenestra` v0.4.0-alpha.3 核心 `main` 尚未内置 `camera.photo.tools` 业务服务，编译时使用本插件内联的自包含 ABI 头文件）。
- 依赖服务：`service:camera.photo.tools` v2、`service:z63.menu` v2、`service:z63.gate` v1
- 冲突插件：无
- 闪存 / NVM：不直接写入；插件自身选择通过 `REPORT` 发布给 Port hook，原厂画幅/色调由 Port 写原语负责并带回读与失败恢复。

## 功能与使用

- 插件放置：`FENESTRA/PLUGINS/photo_tools.wlm`
- 菜单位置：设定 -> 扩展功能 -> 照片功能 -> **照片画幅工具**（`cat_photo`，`order: 10`）；开启后在原厂照片画幅/影像区域/色调页挂载原生行：
  - **RAW 保留完整画幅**（开关）：仅通过 `REPORT` 发布，NEF 保留全 FX 帧、压缩图按选区裁剪。
  - **SDR**（`JPEG / HEIF`）：仅在 Port 报告编码链核对通过（`SDR_WIRED` + `SDR_PREIMAGE` + `PREIMAGE`）时显示；当选了 HEIF 但当前无法保存时，选项文案会显示原因（`HEIF停:RAW完整`、`HEIF停:录像中`、`HEIF停:高速帧`），照片仍按原厂保存 JPEG。
  - **2.39:1 宽幅 / 65:24 超宽幅**（互斥开关）：仅在 stock 画幅为 FX 时生效；经 `ROUTEB_CONFIG` 发布 ROI、LiveView 比例与 AF 框，不向原厂 ImageFrame 键写入退役宽幅值。
- 已知问题：
  - **HEIF 真机失败**：在真机测试中，SDR HEIF 路线存在已知真机失败问题，目前尚未完成真机闭环验收；如遇编码/落盘异常，请切回 JPEG 或关闭插件总开关。
  - 只存 RAW 时没有压缩图，HEIF 选项不起作用；拨杆在视频位置拍照时色调跟随视频设置（N-Log 下保持原厂行为）。
- 停用与回滚：外部关闭 gate 或收到 `FX_EVENT_STOP` 时，若已修改过状态则调用 `RESTORE` 恢复原厂；未达到 `APP_READY` 时卸载不写 gate 或卡。
- XMP 与裁剪：`xmp_meta_core.c` 生成 packet 后经 `XMP_CHUNK` / `XMP_COMMIT` 分块提交给 Port；相同裁切与 RAW 选项下保留 Port 已有 XMP。

## 测试记录

- 构建校验：`python -B scripts/build_plugin.py photo_tools` / `--compile`（见本次适配验证结果）
- 宿主机测试：`python -B -m unittest discover -s plugins/photo_tools/tests -v`（覆盖清单/README 校验、`photo_tools_policy_test.c`、`xmp_meta_core_test.c`、`photo_tools_module_contract_test.c`）
- 真机状态：已知 HEIF 真机失败问题尚未修复闭环；待配合含 `camera.photo.tools` v2 服务的扩展 Port 在 Nikon Z6III C2.01 上继续真机定位与验收。

## 更新日志

### v0.1.2 (2026-12-26)

- 从 `origin/dev-all-features-20261224` 迁入并适配 `m6ga.plugin/v1` 规范与自包含目录结构。
- 内联 `include/fenestra_z63_sdk.h`（对齐 `M6GA-Fenestra` v0.4.0-alpha.3 `z63_ext_abi.h` 与 `camera.photo.tools` v2）和 `include/m6ga_menu2_toggle.h`，移除外部 `../../include` 路径。
- `plugin.json` 补齐维护者 `@Ran-ying`，所有 `requires` 统一增加 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机单元测试。
- 在文档中如实标注依赖扩展 Port 与已知 HEIF 真机失败问题。
