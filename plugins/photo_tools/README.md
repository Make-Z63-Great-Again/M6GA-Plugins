# 照片画幅与格式（photo_tools）

Nikon Z6III C2.01 照片画幅与格式 portable WLM 插件（默认关闭），提供原厂四项画幅选择、SDR JPEG/HEIF 偏好、RAW 不裁切切换、Route B `2.39:1` / `65:24` 私有宽幅，以及裁剪几何、RAW 帧决策、NEF 裁剪记录与 XMP 元数据核心。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 配套底座注册了照片工具 v2 服务。HEIF 实际编码与输出待真机确认。
- 依赖服务：`service:camera.photo.tools` v2、`service:z63.menu` v2、`service:z63.gate` v1
- 冲突插件：无
- 闪存 / NVM：不直接写入；插件自身选择通过 `REPORT` 发布给 Port hook，原厂画幅/色调由 Port 写原语负责并带回读与失败恢复。

## 功能与使用

- `make pack` 使用 FAT32 短文件名 `FENESTRA/PLUGINS/phottool.wlm`。独立构建仍生成 `photo_tools.wlm`。
- 菜单位置：总开关与只读状态位于设定 › 扩展功能 › 照片功能（`cat_photo`）；所有选项行挂载在原厂影像区域 / 图像品质 / 色调页：
  - **RAW 保留完整画幅**（开关）：仅通过 `REPORT` 发布，NEF 保留全 FX 帧、压缩图按选区裁剪。
  - **SDR**（`JPEG / HEIF`）：仅在 Port 报告编码链核对通过（`SDR_WIRED` + `SDR_PREIMAGE` + `PREIMAGE`）时显示；当选了 HEIF 但当前无法保存时，选项文案会显示原因（`HEIF停:RAW完整`、`HEIF停:录像中`、`HEIF停:高速帧`），照片仍按原厂保存 JPEG。
  - **2.39:1 宽幅 / 65:24 超宽幅**（互斥开关）：仅在 stock 画幅为 FX 时生效；经 `ROUTEB_CONFIG` 发布 ROI、LiveView 比例与 AF 框，不向原厂 ImageFrame 键写入退役宽幅值。
- 已知问题：
  - **HEIF 真机失败**：在真机测试中，SDR HEIF 路线存在已知真机失败问题，目前尚未完成真机闭环验收；如遇编码/落盘异常，请切回 JPEG 或关闭插件总开关。
  - 只存 RAW 时没有压缩图，HEIF 选项不起作用；拨杆在视频位置拍照时色调跟随视频设置（N-Log 下保持原厂行为）。
- 停用与回滚：外部关闭 gate 或收到 `FX_EVENT_STOP` 时，若已修改过状态则调用 `RESTORE` 恢复原厂；未达到 `APP_READY` 时卸载不写 gate 或卡。
- XMP 与裁剪：通过 `XMP_CHUNK` / `XMP_COMMIT` 提交宽幅裁剪信息。开启 RAW 保留完整画幅时复用同一裁切的 XMP，其余情况下在 `REPORT` 清除旧包后重新提交。

## 测试记录

- 构建校验：`python -B scripts/build_plugin.py photo_tools` / `--compile`（见本次适配验证结果）
- 宿主机测试：`python -B -m unittest discover -s plugins/photo_tools/tests -v`（覆盖清单/README 校验、`photo_tools_policy_test.c`、`xmp_meta_core_test.c`、`photo_tools_module_contract_test.c`）
- 真机状态：已知 HEIF 真机失败问题尚未修复闭环；待配合含 `camera.photo.tools` v2 服务的扩展 Port 在 Nikon Z6III C2.01 上继续真机定位与验收。

## 更新日志

### 未发布

- [fixed] 全幅 RAW 需要 Port 明确报告 RAW_WIRED（状态位 0x200）。配套 Port 尚无全幅采集路由，不发布该能力，宽幅也仍关闭。能力丢失会撤回相应选择，元数据处理不代表已有全幅像素。
- [fixed] 配套 Port 在恢复或释放服务时回读色调，仅归还仍由该次选择占用的设置。HEIF 编码和落盘仍待真机验证。

### v0.1.2 (2026-12-26)
- 修正宽幅 XMP 中多余的 XML 声明与中间空字节。切回原厂画幅时撤回独立裁切，已应用的选择发布失败时请求恢复。
- 未获准时隐藏拍摄页选项并等待服务恢复。HEIF 操作和就绪标志均要求编码链核对通过，菜单繁忙时重试更新，真机编码与落盘仍待验证。

- 从 `origin/dev-all-features-20261224` 迁入并适配 `m6ga.plugin/v1` 规范与自包含目录结构。
- 内联 `include/fenestra_z63_sdk.h`（对齐 `M6GA-Fenestra` v0.4.0-alpha.3 `z63_ext_abi.h` 与 `camera.photo.tools` v2）和 `include/m6ga_menu2_toggle.h`，移除外部 `../../include` 路径。
- `plugin.json` 补齐维护者 `@Ran-ying`，所有 `requires` 统一增加 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机单元测试。
- 在文档中如实标注依赖扩展 Port 与已知 HEIF 真机失败问题。
