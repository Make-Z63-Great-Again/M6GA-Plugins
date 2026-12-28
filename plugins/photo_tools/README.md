# 照片画幅与格式（photo_tools）

Nikon Z6III C2.01 照片画幅与格式 portable WLM 插件（默认关闭），提供原厂四项画幅选择、SDR JPEG/HEIF 偏好和 FX 宽幅直出，可在 RAW 与压缩图同时记录时保留原厂 FX 原片。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- SDR 格式选择要求配套 Alpha 5 Port 和 WLM 同时支持原厂 SDR 子页确认值 `FX_Z63_PT_F_SDR_CONFIRMED`（8192）。仅凭 Alpha 5 版本号无法判断。与旧版（1024 或 4096）混配时保留原厂 SDR 和 HLG，不提供格式子页。RAW 和宽幅仍按各自能力判断。
- 依赖服务：`service:camera.photo.tools` v2、`service:z63.menu` v2、`service:z63.gate` v1
- 冲突插件：无
- 闪存 / NVM：不直接写入；插件自身选择通过 `REPORT` 发布给 Port hook，原厂画幅/色调由 Port 写原语负责并带回读与失败恢复。

## 功能与使用

- `make pack` 使用 FAT32 短文件名 `FENESTRA/PLUGINS/phottool.wlm`。独立构建仍生成 `photo_tools.wlm`。
- 菜单位置：总开关与只读状态位于设定 › 扩展功能 › 照片功能（`cat_photo`）；所有选项行挂载在原厂影像区域 / 选择影像区域 / 色调页：
  - **RAW 保留完整画幅**（开关，位于照片拍摄菜单 › 影像区域 `2:0x002B`）：拍摄 RAW 与压缩图时打开此项，选择宽幅后仅裁切压缩图。NEF 沿用原厂 FX 读出。只存 RAW、实际画幅变为 DX 或未打开此项的双格式拍摄均沿用原厂画幅。
  - **SDR 格式（未完全原生对齐，阻塞验收）** 在照片拍摄菜单 › 色调模式，移到原厂 SDR 行，按右键进入 JPEG / HEIF 选择页。确认后返回色调模式。仅进入再返回不改格式或色调。原厂 SDR、HLG 两行仍可直接确认色调。扩展功能页仅提供总开关和状态。
  - 配套 Port 的生产回调已用原厂事件表离线回放。仍须核实真机按键、触控、焦点、返回栈、实时刷新和 `i` 菜单一致性，不能据此合入 `main`。
  - 两种选择均请求 SDR。只有底座核实拍摄和编码路径、画质包含压缩图且已确认选择后才显示 HEIF。RAW 保留完整画幅、录像或高速释放期间暂停覆盖，菜单同步后显示暂停原因。
  - 改选 JPEG、切换到原厂 HLG、改为纯 RAW 或失去必要能力会撤销 HEIF 选择。恢复条件后需要重新选择。底座确认最近一张 SDR HEIF 的同步编码或复制失败时也会撤销选择，当前出错文件不会自动重拍或改写。
  - **2.39:1 宽幅 / 65:24 超宽幅**（原厂单选行，位于照片拍摄菜单 › 影像区域 › 选择影像区域 `2:0x002C`）：配套 `z63.menu` v3 底座时，在 `16:9` 后插入互斥单选行并通过 `BADGE_BIND` 在影像区域父页 `2:0x002B` 行 `0x2A27` 显示徽章（点击即选中返回；选回原厂画幅即退出宽幅）；旧 Port 自动回退 v2 互斥开关。要求配套 Port 的四条宽幅路由均通过核验、设置和实际画幅都是 FX。仅对已核对的 6048×4032 双平面输入生效。输出区域为 6048×2528 或 6048×2232，取景和对焦框按相同比例调整。录像、高速释放、路由失配或输入不符时保留原厂处理。
- 已知问题：
  - **HEIF 真机失败**：在真机测试中，SDR HEIF 路线存在已知真机失败问题，目前尚未完成真机闭环验收；如遇编码/落盘异常，请切回 JPEG 或关闭插件总开关。
  - 拨杆在视频位置拍照时色调跟随视频设置。RAW 与压缩图同时记录时保留原厂 NEF 文件计划，实际 NEF 的压缩类型和预览仍待比对。
- 停用与回滚：外部关闭 gate 或收到 `FX_EVENT_STOP` 时，若已修改过状态则调用 `RESTORE` 恢复原厂；未达到 `APP_READY` 时卸载不写 gate 或卡。
- XMP 与裁剪：`XMP_CHUNK` / `XMP_COMMIT` 只在 Port 内暂存裁剪信息。本轮不改写 NEF 像素或原厂标签，没有启用 XMP 写入。

## 测试记录

- 构建校验：`python -B scripts/build_plugin.py photo_tools` / `--compile`（见本次适配验证结果）
- 宿主机测试：`python -B -m unittest discover -s plugins/photo_tools/tests -v`（覆盖清单/README 校验、`photo_tools_policy_test.c`、`xmp_meta_core_test.c`、`photo_tools_module_contract_test.c`）
- 配套 Port 的离线回放覆盖文件规划、原厂容器分派、同步编码与复制的返回值、封装参数交接。编码器由替身提供结果。仍需用真机验收 10 位 SDR 成片、机内回放、JPEG 与 HLG 往返和 RAW 配对。
- 宿主回归覆盖连续菜单繁忙期间切换纯 RAW 或开关、拒绝旧版能力、快速反选和暂停时撤销。配套 Port 的 `tests/replay_photo_sdr_native.py` 使用实际 Port 和 WLM，从原厂 SDR 行验证格式选择、返回、勾选请求与失效处理。集成树复测步骤见 `docs/z63-item51-sdr-heif-bringup.md`。

## 更新日志

### v0.1.3 (2026-12-28)

- [fixed] 配套 Port 修复扩展目录开关开启后画幅列表偶发缺失（菜单开关同步 bit 24 `enabled_mask`）、关闭开关后框线不立即消失（关闭时同步撤销宽幅裁切状态）及 65:24 Live View 窗口原点未居中（`routeb_lv_route` 同步调整 `+0x14/+0x16` 原点偏移）。宿主测试通过，真机待复测。
- [changed] 配套 Alpha 5 将 JPEG / HEIF 选择接入原厂 SDR 行的右向事件，移除追加的格式行。使用新的确认值拒绝新旧混配。真机和 `i` 菜单待验收。
- [fixed] 快速改选 JPEG 或关闭开关时立即撤销 HEIF。菜单繁忙时持续等待隐藏成功，恢复画质或开关后丢弃旧点击，需重新选择 HEIF。
- [compat] 配套 Alpha 5 使用新的 SDR 能力位和报告确认字段，旧版只保留非 SDR 功能。
- [fixed] 配套 Alpha 5 同时核验快照与单张拍摄路径。原厂设置写入未确认时请求恢复，失效或匹配的同步编码、复制失败时撤销 HEIF，保留原厂 HLG 与纯 RAW 行为。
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
