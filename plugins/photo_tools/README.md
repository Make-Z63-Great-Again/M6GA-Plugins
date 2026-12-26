# 照片画幅与格式（photo_tools）

Nikon Z6III C2.01 照片画幅与格式 portable WLM 插件（默认关闭），提供原厂四项画幅选择、SDR JPEG/HEIF 偏好和 FX 宽幅直出，可在 RAW 与压缩图同时记录时保留原厂 FX 原片。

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
  - **RAW 保留完整画幅**（开关）：拍摄 RAW 与压缩图时打开此项，选择宽幅后仅裁切压缩图。NEF 沿用原厂 FX 读出。只存 RAW、实际画幅变为 DX 或未打开此项的双格式拍摄均沿用原厂画幅。
  - **SDR**（`JPEG / HEIF`）：仅在 Port 报告编码链核对通过（`SDR_WIRED` + `SDR_PREIMAGE` + `PREIMAGE`）时显示；当选了 HEIF 但当前无法保存时，选项文案会显示原因（`HEIF停:RAW完整`、`HEIF停:录像中`、`HEIF停:高速帧`），照片仍按原厂保存 JPEG。
  - **2.39:1 宽幅 / 65:24 超宽幅**（互斥开关）：要求配套 Port 的四条宽幅路由均通过核验、设置和实际画幅都是 FX。仅对已核对的 6048×4032 双平面输入生效。输出区域为 6048×2528 或 6048×2232，取景和对焦框按相同比例调整。录像、高速释放、路由失配或输入不符时保留原厂处理。
- 已知问题：
  - **HEIF 真机失败**：在真机测试中，SDR HEIF 路线存在已知真机失败问题，目前尚未完成真机闭环验收；如遇编码/落盘异常，请切回 JPEG 或关闭插件总开关。
  - 只存 RAW 时没有压缩图，HEIF 选项不起作用；拨杆在视频位置拍照时色调跟随视频设置（N-Log 下保持原厂行为）。
- 停用与回滚：外部关闭 gate 或收到 `FX_EVENT_STOP` 时，若已修改过状态则调用 `RESTORE` 恢复原厂；未达到 `APP_READY` 时卸载不写 gate 或卡。
- XMP 与裁剪：`XMP_CHUNK` / `XMP_COMMIT` 只在 Port 内暂存裁剪信息。本轮不改写 NEF 像素或原厂标签，没有启用 XMP 写入。

## 测试记录

- 构建校验：`python -B scripts/build_plugin.py photo_tools` / `--compile`（见本次适配验证结果）
- 宿主机测试：`python -B -m unittest discover -s plugins/photo_tools/tests -v`（覆盖清单/README 校验、`photo_tools_policy_test.c`、`xmp_meta_core_test.c`、`photo_tools_module_contract_test.c`）
- 真机状态：已知 HEIF 真机失败问题尚未修复闭环；待配合含 `camera.photo.tools` v2 服务的扩展 Port 在 Nikon Z6III C2.01 上继续真机定位与验收。

## 更新日志

### 未发布

- [fixed] 切换宽幅后同步撤销先前选择。宽幅后再开启 RAW 保留时复用同一份裁切信息，关闭 RAW 保留时依照底座要求重新提交。
- [changed] 两种固定 FX 裁切信息直接写入 512 字节服务请求，移除 4 KiB 常驻副本。拒绝超长或未获确认的数据，仍不改写 NEF。
- [fixed] 在配套 Alpha 5 Port 上，原厂 FX 和实际 FX 同时成立时可为压缩图选择宽幅。RAW 配对和宽幅可按任意顺序选择，切到自动 DX 或丢失能力时撤回。旧 Port 未报告能力时保持关闭。
- [changed] 编码队列沿用原厂两块图像缓冲区，仅调整临时描述符。已在离线回放中核对入队尺寸和原始缓冲区指针，实拍文件、预览和对焦框待验收。
- [fixed] 配套 Port 在恢复或释放服务时回读色调，仅归还仍由该次选择占用的设置。HEIF 编码和落盘仍待真机验证。

### v0.1.2 (2026-12-26)
- 修正宽幅 XMP 中多余的 XML 声明与中间空字节。切回原厂画幅时撤回独立裁切，已应用的选择发布失败时请求恢复。
- 未获准时隐藏拍摄页选项并等待服务恢复。HEIF 操作和就绪标志均要求编码链核对通过，菜单繁忙时重试更新，真机编码与落盘仍待验证。

- 从 `origin/dev-all-features-20261224` 迁入并适配 `m6ga.plugin/v1` 规范与自包含目录结构。
- 内联 `include/fenestra_z63_sdk.h`（对齐 `M6GA-Fenestra` v0.4.0-alpha.3 `z63_ext_abi.h` 与 `camera.photo.tools` v2）和 `include/m6ga_menu2_toggle.h`，移除外部 `../../include` 路径。
- `plugin.json` 补齐维护者 `@Ran-ying`，所有 `requires` 统一增加 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机单元测试。
- 在文档中如实标注依赖扩展 Port 与已知 HEIF 真机失败问题。
