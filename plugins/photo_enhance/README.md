# 照片增强（photo_enhance）

Nikon Z6III C2.01 照片增强 portable WLM 插件（默认关闭），提供延时曝光平滑、长曝暗电流门限、色彩/裁切/ROI/NEF 纯策略及 `PHOTOENH.CFG` 16 字节编解码。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 底座需求：需配合包含 `camera.photo.enhance` v2、`z63.gate` v1 与 `z63.menu` v2 服务的扩展 Port（如 `dev-all-features-20261224` 分支或后续合入 `main` 的版本；标准 `M6GA-Fenestra` v0.4.0-alpha.3 核心 `main` 尚未内置 `camera.photo.enhance` 业务服务，编译时使用本插件内联的自包含 ABI 头文件）。
- 依赖服务：`service:camera.photo.enhance` v2、`service:z63.gate` v1、`service:z63.menu` v2
- 冲突插件：无
- 闪存 / NVM：不直接写入；由 Port 原语在 `APP_READY` 后读写卡上 `PHOTOENH.CFG`（16 字节）

## 功能与使用

- 插件放置：`FENESTRA/PLUGINS/photo_enhance.wlm`
- 菜单位置：设定 -> 扩展功能 -> 照片功能 -> **照片增强**（`cat_photo`，`order: 30`；开启总开关后显示以下两行档位）
  - **延时曝光平滑**（`关 / 低 / 高`）：低、高会打开相机“延时视频”里的曝光平滑，并限制快门、光圈、ISO 每次写入的变化量（高比低更平缓）；不影响间隔拍摄自身的曝光平滑。
  - **长曝结束时间**（`默认 / 延长`）：调整间隔拍摄页“预计结束时间”的计算，曝光够长时计入长曝降噪时间；不改变照片内容，也不会多拍暗场。
- 注意事项：
  - 未选择过档位时不写入任何相机设置；选过之后保存于 `PHOTOENH.CFG`，下次开机沿用。
  - 选「关」、关闭总开关或正常关机时，自动归还相机原本的设置并 `CLEAR` hook。
  - 录像中或非普通照片模式下，两行档位变灰；保存失败时自动回滚至原档位。
  - 选择「低」或「高」后，经过同一写入口的光圈、快门、ISO 也会被分步写入，手动调整可能一次不到位，平时拍照建议保持「关」。
- 归属说明：WLM 拥有曝光平滑、长曝暗电流、选择队列、失败回滚、菜单状态与配置编解码；Port 仅保留原厂设置观察/写入、hook 上报、`PHOTOENH.CFG` 原始读写及两处路由 hook。

## 测试记录

- 构建校验：`python -B scripts/build_plugin.py photo_enhance` / `--compile`（见本次适配验证结果）
- 宿主机测试：`python -B -m unittest discover -s plugins/photo_enhance/tests -v`（覆盖清单/README 校验、`photo_enhance_policy_test.c`、`photo_enhance_module_test.c`）
- 真机状态：待配合含 `camera.photo.enhance` v2 服务的扩展 Port 在 Nikon Z6III C2.01 上完成真机验收。

## 更新日志

### v0.1.0 (2026-12-26)

- 从 `origin/dev-all-features-20261224` 迁入并适配 `m6ga.plugin/v1` 规范与自包含目录结构。
- 内联 `include/fenestra_z63_sdk.h`（对齐 `M6GA-Fenestra` v0.4.0-alpha.3 `z63_ext_abi.h` 与 `camera.photo.enhance` v2）和 `include/m6ga_menu2_toggle.h`，移除外部 `../../include` 路径。
- `plugin.json` 补齐维护者 `@Ran-ying`，所有 `requires` 统一增加 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机单元测试。
