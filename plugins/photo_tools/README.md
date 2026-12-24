# photo_tools

Z6III C2.01 照片工具的 portable WLM：四项原厂画幅选择、SDR JPEG/HEIF 偏好、
RAW 不裁切切换、Route B 2.39:1 / 65:24 私有宽幅，以及从 Port 搬来的
裁剪几何、RAW 帧决策、NEF 裁剪记录与 XMP 元数据核心。插件默认关闭
（`switch.default=false`），关闭时只轮询 gate，不调用任何 `camera.photo.tools`
写入操作。

## 运行时接线

- `src/module.c` 通过 `FxModuleServices` 依次打开 `camera.photo.tools` v2、
  `z63.menu` v1、`z63.gate` v1。所有请求异步提交，一次只保留一个在途请求。
- 只有 `z63.gate GET(21)` 成功才记录 APP_READY；绑定失败、能力门控、
  `FX_INTERRUPTED` 或 `FX_BUSY` 时保持停用并限频重试，不进行策略写入或卡持久化。
- APP_READY 后注册并显示 catalog feature 21，再在 gate 开启时读取
  `camera.photo.tools STATUS`。v2 的 STATUS 只报告 Port 观察（准入、前像、
  普通照片模式、录制忙、stock 画幅键与 Tone 键）；菜单、SDR 与 Route B 的
  就绪判断全部由 `photo_tools_policy.c` 从这些位推导。
- 用户在 Port 原厂菜单页上的选择由 Port 以 `FX_EVENT_ACTION` 回传（见
  `include/photo_tools_protocol.h`，动作 1..11）。动作生效前会重新确认 gate 和
  STATUS，再由策略函数决定走哪条 v2 操作。
- 插件自己的选择（SDR HEIF、RAW 不裁切、Route B 私有选区）不写任何原厂键，
  只通过 `REPORT` 发布；Port 的固件 hook 与菜单投影只读这份 REPORT。
  gate 首次开启时先发一次全 stock 的 REPORT，避免 Port 在未发布时把画幅当成 FX。
- 每次状态变化都用 `z63.menu DISPATCH(FX_INPUT_CHANGE)` 投影一个 32 位摘要：
  低 8 位为显示画幅（Route B 选中时为私有选区 3 / 6），bit8 为 SDR HEIF，
  bit9 为 RAW 不裁切，bit10 为 Route B 活动。
- 2.39:1 与 65:24 是互斥的开关行：再按一次即关闭；在原厂画幅页选了 DX、
  16:9 或 1:1 后，宽幅自动取消。被拒绝或失败的操作会把菜单行改回真实状态。
- HEIF（SDR）行只在 Port 报告编码链核对通过（`SDR_PREIMAGE`）时显示。
- 选了 HEIF 但现在存不了时，这一行会写原因，照片仍按原厂存 JPEG：
  `HEIF停:RAW完整`（开了“RAW 保留完整画幅”）、`HEIF停:录像中`、
  `HEIF停:高速帧`（高速画面捕捉 C15/C30/C60/C120）。单拍和普通连拍都可以。
  条件恢复后自动继续存 HEIF，不用重选。
- 只存 RAW 时没有压缩图，HEIF 不起作用。拨杆在视频位置拍照时色调跟视频走：
  视频是 N-Log 时保持原厂做法。
- 每秒读一次状态；色调、画幅、释放模式或录制状态变了就重新发 `REPORT`。
  最终由 Port 在每张照片上重新判断，不依赖这份报告的新旧。
- gate 被外部关闭时，若插件做过修改则调用 `RESTORE` 回到原厂，不写 gate
  或卡。收到 `FX_EVENT_STOP` 时按“清 gate → 已确认 ready 后 PERSIST →
  RESTORE → 隐藏菜单 → 注销菜单 → 关闭三个绑定”的顺序收尾；未到
  APP_READY 的停止只关闭已打开的绑定，不碰 gate、持久化或恢复写入。
- 服务返回 `FX_ARGUMENT`、`FX_CAPABILITY`、`FX_STALE`、`FX_BUSY` 等错误时
  不推进本地策略，不绕过服务；Port 保持原厂行为，插件限频重试或 fail-closed。

## 动作命令

| `FX_EVENT_ACTION` 值 | 含义 | v2 操作 |
| ---: | --- | --- |
| 1 / 2 | SDR JPEG / SDR HEIF | 都用 `WRITE_TONE(SDR)` 写原厂 Tone 键（HLG 只能拍 HEIF）；HEIF 偏好本身只经 `REPORT(SDR_HEIF)` 发布 |
| 3 / 4 / 5 / 6 | FX / DX / 16:9 / 1:1 | `WRITE_AREA(0/1/4/8)` 写原厂画幅键（Port 写 + 回读 + 失败恢复），再 `REPORT` |
| 7 | 切换 RAW 不裁切 | 纯插件决定：只 `REPORT(RAW_UNCROPPED)`，不写原厂键 |
| 8 | 恢复原厂状态 | `RESTORE` |
| 9 / 10 | Route B 2.39:1 / 65:24 | 只在 stock 画幅为 FX 时：`ROUTEB_CONFIG`（ROI、LiveView 比例、AF 框），再 `REPORT(ROUTEB_ACTIVE|WIDE_DIRTY)` |
| 11 | 菜单页打开 | 清状态缓存，重新读取 STATUS 与 stock 画幅键 |
| 12（仅插件内部） | 关闭宽幅 | 空的 `ROUTEB_CONFIG`（selector 0），再 `REPORT`；由 2.39:1 / 65:24 菜单行再按一次触发 |

## 与 Port 的职责划分

| 能力 | 归属 |
| --- | --- |
| 画幅键 / Tone 键写入、读回、失败恢复 | Port 写原语（只有 Port 能写 stock 键）；是否允许由插件 `pt_select_area_result` / `pt_select_sdr_result` 决定 |
| 退役 4:3、旧 2.39:1、旧 65:24 永不写原厂 ImageFrame | `pt_retired_area` 拒绝；宽幅只走私有 selector + `ROUTEB_CONFIG`，stock 键保持 FX |
| SDR HEIF 就绪、编码链模式 | `pt_sdr_route_ready`、`pt_sdr_effective_mode`、`pt_sdr_chain_mode`；插件发布选择 `REPORT(SDR_HEIF)`，`SDR_READY` 只供诊断；Port hook 在每张照片上重新检查色调、释放模式、录制和 RAW 选项 |
| RAW 不裁切时 NEF / 压缩帧决策 | `pt_raw_frames`：NEF 保留全 FX 帧，压缩图走裁剪；经 `REPORT(RAW_UNCROPPED)` 交给 Port 的 NEF hook |
| NEF MakerNote 0x0045 / NEFInfo 0x000B 裁剪记录与 CRC-16 | `pt_nef_write_crop45`、`pt_nef_write_info0b`、`pt_nef_crc16`；Port 在 stock 写入后从暂存副本提交，出错保留原片 |
| 居中 ROI 与 8 像素对齐、各画幅裁剪尺寸 | `pt_crop_dims`、`pt_crop_rect_area`、`pt_rect_fit`、`pt_roi_area`；保持 6048×4032 基线、2.39:1 `y=752/h=2528`、65:24 `y=900/h=2232` |
| Route B JPEG/HEIF ROI 复制、描述符校验/重打包 | 纯策略 `pt_plane_span`、`pt_plane_copy`、`pt_routeb_desc_parse`、`pt_routeb_prepare_plan`、`pt_routeb_copy_crop`、`pt_routeb_repack_descriptor`；数据面拷贝仍在 Port hook 内，只消费插件发布的 ROI |
| LiveView 比例、AF 8.8 坐标 | `pt_routeb_liveview`、`pt_routeb_af_map`、`pt_routeb_af`；几何经 `ROUTEB_CONFIG(lv_num/lv_den, af_*)` 发布，Port 的 LiveView/AF hook 只做平移与夹取 |
| XMP 裁剪元数据 | `xmp_meta_core.c` 生成 packet，经 `XMP_CHUNK` 分块 + `XMP_COMMIT` 提交；Port 只在完整提交且不超 stock 记录长度时写入 |
| 菜单页布局、菜单回调、固件 hook 入口 | Port 保留：回调只转发动作码，不保留策略 |
| 固件前像、路由汇编、状态槽与卡接口 | 不搬入 `.wlm`；`module.c` 不含裸地址、原子/volatile 状态槽、路由汇编或卡读写 |

## 验证边界

- 宿主策略与契约测试覆盖状态机、策略拒绝、服务错误、gate 关闭恢复、unload
  顺序与 card I/O 边界；不等于真机验收。
- Route B 在真机上的运行期失败由 Port 撤回已发布的 selector（`DIAG.TXT` 的
  `wide_failed_stage` / `wide_rollback`），插件下一次 STATUS 会读到 stock 画幅回落。

## 构建与验证

- 清单：`plugin.json`（`m6ga.plugin/v1`），产物
  `photo_tools.wlm` / `photo_tools.manifest.json`。
- Host 策略：`python -B tests/run_tests.py` 编译运行
  `tests/photo_tools_policy_test.c`。
- 设置 `FENESTRA_SDK_DIR` 后，同一命令还会用真实 SDK 头编译运行
  `tests/photo_tools_module_contract_test.c`，覆盖异步打开、APP_READY、
  默认关闭、策略拒绝、服务错误、gate 关闭恢复、unload 顺序与 card I/O 边界。
- 链接后的 `.wlm` 可用 `llvm-nm` / `llvm-objdump` 核对
  `fenestra_module_entry` 与 `pt_*` 策略符号；宿主或 QEMU 结果不等于真机验收。

策略来源：M6GA-Fenestra `9085628` 的
`src/platform/z63_c201/photo_tools.c`、`photo_tools.h`、`photo_roi.c`、
`photo_roi.h`；组织私有分析与固件原文未进入本仓库。
