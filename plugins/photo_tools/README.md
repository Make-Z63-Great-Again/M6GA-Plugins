# photo_tools

Z6III C2.01 照片工具的 portable WLM：四项原厂画幅选择、SDR JPEG/HEIF 偏好、
RAW 不裁切切换，以及从旧版提取的 Route B 纯几何/裁剪/LiveView/AF 策略。
插件默认关闭（`switch.default=false`），关闭时只轮询 gate，不调用任何
`z63.photo.tools` 写入操作。

## 运行时接线

- `src/module.c` 通过 `FxModuleServices` 依次打开 `z63.photo.tools`、
  `z63.menu`、`z63.gate` v1。所有请求异步提交，一次只保留一个在途请求。
- 只有 `z63.gate GET(21)` 成功才记录 APP_READY；绑定失败、能力门控、
  `FX_INTERRUPTED` 或 `FX_BUSY` 时保持停用并限频重试，不进行策略写入或卡持久化。
- APP_READY 后注册并显示 catalog feature 21，再在 gate 开启时读取
  `z63.photo.tools STATUS`。状态字段先由 `photo_tools_policy.c` 做范围、
  一致性、普通照片模式、RAW 与 Route B 冲突检查；不合法的状态会清除功能
  gate 并 fail-closed。
- 用户动作通过 `FX_EVENT_ACTION` 的固定命令进入插件（见
  `include/photo_tools_protocol.h`）。动作生效前会重新确认 gate 和 STATUS，
  再由策略函数决定是否提交 `SELECT_SDR`、`SELECT_AREA`、`TOGGLE_RAW`
  或 `RESTORE`。
- 每次状态变化都用 `z63.menu DISPATCH(FX_INPUT_CHANGE)` 投影一个 32 位摘要：
  低 8 位为策略归一化后的画幅，bit8 为 SDR HEIF，bit9 为 RAW 不裁切，
  bit10 为 Route B 活动。
- gate 被外部关闭时，若插件做过修改则调用 `RESTORE` 回到原厂，不写 gate
  或卡。收到 `FX_EVENT_STOP` 时按“清 gate → 已确认 ready 后 PERSIST →
  RESTORE → 隐藏菜单 → 注销菜单 → 关闭三个绑定”的顺序收尾；未到
  APP_READY 的停止只关闭已打开的绑定，不碰 gate、持久化或恢复写入。
- 服务返回 `FX_ARGUMENT`、`FX_CAPABILITY`、`FX_STALE`、`FX_BUSY` 等错误时
  不推进本地策略，不绕过服务；Port 保持原厂行为，插件限频重试或 fail-closed。

## 动作命令

| `FX_EVENT_ACTION` 值 | 含义 | Port 操作 |
| ---: | --- | --- |
| 1 / 2 | SDR JPEG / SDR HEIF | `SELECT_SDR(0/1)` |
| 3 / 4 / 5 / 6 | FX / DX / 16:9 / 1:1 | `SELECT_AREA(0/1/4/8)` |
| 7 | 切换 RAW 不裁切 | `TOGGLE_RAW` |
| 8 | 恢复原厂状态 | `RESTORE` |
| 9 / 10 | Route B 2.39:1 / 65:24 | v1 无接口，策略校验后保持 fail-closed |

## 与 Fenestra 9085628 旧版逐项对照

| 旧版能力 | 新插件处理 |
| --- | --- |
| FX/DX/16:9/1:1 原厂画幅写入、读回失败回滚 | 策略函数 `pt_select_area_result` 校验，调用 `z63.photo.tools SELECT_AREA`；实际设置读写、前像校验、锁、录制忙与回滚仍由 Port 原语完成。 |
| 退役 4:3、旧 2.39:1、旧 65:24 永不写原厂 ImageFrame | 已保留在 `pt_retired_area` / `pt_select_area_result`；动作 9/10 不写退役值，策略校验后 fail-closed。 |
| SDR JPEG/HEIF 偏好、普通照片/录制忙/RAW 互斥与失败保持原厂 | `pt_select_sdr_result`、`pt_sdr_route_ready`、`pt_sdr_effective_mode`、`pt_sdr_chain_mode` 已验证并链接；调用 `SELECT_SDR`。编码链、DCF/容器与 Tone 读写仍由 Port 原语实现。 |
| RAW 不裁切开关及 Route B 冲突 | `pt_toggle_raw_result` 校验普通照片模式与宽幅冲突，调用 `TOGGLE_RAW`；NEF 帧/元数据桥仍由 Port 持有。 |
| 居中 ROI 与 8 像素对齐 | `pt_rect_fit`、`pt_roi_area`、`pt_rect_valid` 保留并用于自检，保持 6048×4032 基线、2.39:1 `y=752/h=2528`、65:24 `y=900/h=2232`。 |
| Route B JPEG/HEIF ROI 复制、描述符校验/重打包、重叠保护 | 纯策略 `pt_plane_span`、`pt_plane_copy`、`pt_routeb_desc_parse`、`pt_routeb_prepare_plan`、`pt_routeb_copy_crop`、`pt_routeb_repack_descriptor` 保留在策略库；当前 `z63.photo.tools` v1 没有选择 Route B 或提交裁剪规划的操作，因此插件不自行做卡/帧 I/O，Route B 数据面未从 Port 搬走。 |
| LiveView 比例适配、AF 8.8 坐标映射与 ROI 内 AF 框 | `pt_routeb_liveview`、`pt_routeb_af_map`、`pt_routeb_af` 保留并在初始化自检执行；v1 未暴露 Route B 选择、显示窗口或 AF 坐标服务，不能安全接线，仍留 Port。 |
| 三项菜单页（Image area / Area / Tone）与 SDR 子页动态行 | 插件只通过 `z63.menu` 注册 feature 21、显示/隐藏、注销并派发状态摘要；Port v1 没有“菜单事件回传插件”的操作，当前也不能为 stock 页面动态加行。 |
| feature gate、回滚、持久化 | 通过 `z63.gate GET/SET/PERSIST` 完成；默认关闭，只在 ready 后按顺序持久化，模块自身不碰卡、Flash、NOR、NAND、NVM。 |
| 固件前像、路由汇编、状态槽与卡接口 | 不搬入 `.wlm`；`module.c` 不含裸地址、原子/volatile 状态槽、路由汇编或卡读写。 |

## 未闭合的 Port v1 接口

1. `z63.photo.tools` v1 没有 Route B 私有选区操作（2.39:1 / 65:24）、ROI/描述符
   复制计划操作、LiveView 窗口操作或 AF 坐标操作。插件已链接并校验对应策略，
   但无法在不绕过 Port 的前提下启用 Route B 数据面。
2. `STATUS` 只有 `routeb_active` 布尔值，不能区分当前私有选区是 2.39:1 还是
   65:24，也没有 `record_busy`、具体前像/锁状态；插件只能采用保守预检，最终
   以 Port 服务拒绝为准。
3. `z63.menu` v1 提供注册/显示/注销/派发，没有把用户菜单选择回传给插件的读取
   或回调操作；宿主契约用 `FX_EVENT_ACTION` 驱动动作。若目标 worker 不投递
   该事件，还需要 Port 增加事件投递或菜单回传接口。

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
