# video_color_lut

视频色彩 / LUT 插件的纯业务模块（阶段 3：从 M6GA-Fenestra 迁出决策逻辑，
不碰固件地址、cave、MMU、NOR 与卡 I/O）。

- 插件 ID：`video_color_lut`，对应统一构建产物 `video_color_lut.wlm` 与
  `video_color_lut.manifest.json`。
- 默认状态：**关闭**（`switch.default=false`），符合新功能默认关约束。

## 依赖的 SDK 服务

本插件通过服务句柄调用，不持有任何固件地址：

- `camera.video.color` v2：Log 曲线暂存、View Assist 280 字节记录暂存、带
  generation 的原子提交、恢复与状态查询；不跨 ABI 传地址或回调。
- `camera.video.tone` v1：白名单 DSID 键的读写与 generation 校验。
- `camera.video.photo_log` v1：清理照片 Log 缓存。
- `camera.video.log_display` v2：发布和清理菜单里的 Log 名称（取景画面上的图标是相机自己的）。
- `camera.card.config` v1：把读到的旧版 FXLUT1/FXLUT2 配置经校验后迁移写回
  `LUT.CFG`（仅 `camera.card.config` 写路径，APP_READY 后才绑定）。
- `z63.file`：只读流式打开/读取/关闭 `LUT.CFG` 与 `LUTS\...\*.cube`；
  目录列表仅用于插件侧 LUTS 文件夹扫描（相对路径、APP_READY 门控）。
- `z63.menu` / `z63.gate`：自声明菜单 v2 行，读写并持久化旧功能码 14。

## 看 S-Log3 / Log3G10 画面

相机的 View Assist 只认 N-Log。用 S-Log3 或 Log3G10 时请关掉 View Assist（看灰片），
或把对应曲线的 `.cube` 放进 `LUTS\SLOG3`、`LUTS\LOG3G10`，路线选“监看”。

## 录制路线

- 相机的 229 点 Log 表按**场景亮度**排列（节点 × 0.18 / 400，间距不等），不是按 Log 码值。
  所以录制曲线是 `out[i] = LUT(base[i])`，`base` 是所选 Log 的原曲线，强度也在它和 LUT
  之间混合。N-Log 的 `base` 由尼康公布的公式算出；没有 LUT 时 N-Log 仍用相机自己的表。
- 一条曲线只能带 LUT 的亮度，带不了颜色。
- “预览+录制”时画面已经带 LUT 的亮度，View Assist 记录只补颜色，不再套一次曲线。
  “View Assist 在 Log 曲线之后”是从代码推断的，真机未验证。

## 模块划分

- `src/lut3d.c` / `include/vcl_lut3d.h`：`.cube` 流式解析（17/33/65 点，65 点
  原地降采样到 33 点）、tetrahedral 采样、强度混合、229 点中性轴重采样、
  LUTS 目录常量与路径校验。
- `src/lut_config.c` / `include/vcl_lut_config.h`：LUT.CFG 严格编解码（FXLUT3
  248 B，兼容迁移 FXLUT1/FXLUT2，CRC32/SHA-256、文件名白名单）、FXLUT3
  记录构建，以及 LUTS 目录扫描的文件名解码/过滤/按名排序策略；纯策略层不
  直接读写卡，卡 I/O 由 `camera.card.config` 与 `z63.file` 承担。
- `src/log_curves.c` / `include/vcl_log_curves.h`：Log3G10 / S-Log3 229 点 Q15
  曲线数据、曲线选择与 16 字节名称块、33 点 View Assist 显示曲线推导。
- `src/log_interlock.c` / `include/vcl_log_interlock.h`：tone×file 互锁矩阵、
  期望 tone、选中 Log 类型与标签选择。
- `src/view_assist_policy.c` / `include/vcl_view_assist.h`：View Assist 激活条件、
  自定义 LUT 是否允许、强度/类型默认值、矩阵/curveA/curveB 表选择、cache
  失效字节策略，以及固定 280 字节 View Assist 记录生成（矩阵、curve A 解码、
  curve B 中性轴、C2 表）。

迁移来源：M6GA-Fenestra `src/platform/z63_c201/` 的 `lut3d.c`、
`assets/log_preload.c`（仅曲线数据与查表）、`view_assist_runtime.c`（仅选择
策略）、`log_interlock.h` / `log_display.c`（仅 tone×file 互锁）。Port 侧继续
保留 `*_routes.S` 与 cave 写入原语，见拆分设计文档 §1.2。

## 接口契约

- 入口：`src/module.c` 导出 `fenestra_module_entry`，WLM v2 / 入口 ABI 1。
- 构建：`scripts/build_plugin.py video_color_lut --compile`，需要
  `FENESTRA_SDK_DIR` 指向 M6GA-Fenestra 导出的 SDK 头目录（含
  `fenestra_sdk.h` 与 `fenestra.py`）。
- 无 `FENESTRA_SDK_DIR` 时仅做 schema / 文件存在性校验，不产生二进制。
- 仍需 `export_sdk` 产出的符号：`FxModuleServices` / `FxServiceModule` 绑定、
  `fx_sdk_open` 与请求派发（`camera.video.color`、`camera.video.tone`、
  `camera.video.photo_log`、`camera.video.log_display`、
  `camera.card.config`、`z63.file`、`z63.menu`、`z63.gate`）、`FX_SDK_QUERY | FX_SDK_BINDING | FX_SDK_FILES`
  能力位；不需要任何裸地址、指针或内存映射能力。

## 验收边界

已通过 host 侧 C 单元测试（`.cube` 解析/采样/229 点重采样、曲线选择、
tone×file 互锁、View Assist 选择策略与 280 字节记录生成）、针对 C1 SDK 头文件
的定向编译、canonical 服务契约夹具与 schema / 脱敏校验；未跑 QEMU、未上真机。

## Runtime wiring

- `module.c` opens `camera.video.color`, `camera.video.tone`,
  `camera.video.photo_log`, `camera.video.log_display`,
  `camera.card.config`, then `z63.file` through `FxModuleServices`, and
  queries `camera.video.color` status once for the initial generation. The
  file binding is last, and `LUT.CFG`/`.cube` reads happen only after its
  APP_READY-gated attach succeeds.
- After APP_READY, the module opens `z63.gate`/`z63.menu` v1 and declares one
  `z63.menu v2` choice row (`video_color_lut.log`) under 扩展功能 › 视频功能,
  order 40: title `Log 格式` / `Log format`, help `选择视频录制的 Log 曲线` /
  `Select the video Log curve`, options `N-Log / S-Log3 / Log3G10`, default N-Log. Old feature code 14 is
  looked up by name, read for the initial state, and updated only after a
  successful menu selection; persistence stays on `z63.gate PERSIST`.
- The module is dormant by default; `FX_EVENT_ACTION` only applies while old
  feature code 14 is on. Value `0` restores stock N-Log, `1` selects S-Log3,
  `2` selects Log3G10, and other values restore stock. Custom Logs always use
  the tone 2 N-Log carrier; tone 3 is never sent. Apply stages the 229-point
  curve and (when derived from a LUT) the 280-byte View Assist record, then
  commits curve+tone with the observed generation and refreshes status.
- `LUT.CFG` is read through relative `z63.file` names, selects the current
  Log's validated `.cube`, and falls back to the built-in 229-point curve when
  no LUT is present. A legacy FXLUT1/FXLUT2 config is decoded and, only after
  `camera.card.config` is bound, rewritten once as a validated FXLUT3 record
  preserving route, strength and the current Log name before the LUT opens. Disable and `FX_EVENT_STOP` close open files, restore the
  color transaction (refreshing the generation from the restore reply), clear
  the photo Log and Log display caches, and restore tone 2.
- The `.wlm` retains the LUT, curve, interlock, and View Assist policy code.
  Gamut multiplication matrices remain out of scope.

## 菜单选择与保存

- 视频格式没有 Log（例如 N-RAW）时不会套用曲线，但插件仍会单独读一次
  `LUT.CFG`，菜单照常显示并保存 LUT、强度、类型、路线和照片联动。
- 旧版 FXLUT1/FXLUT2 配置在这种单独读取中不迁移，避免归到错误的 Log 下。
- 功能总开关（旧功能码 14）在新卡上是关的。选 S-Log3 / Log3G10，或者在插件自己的行里选 LUT 文件、
  强度、类型、路线、照片联动，都会打开它并记住。0.1.2 及以前只有选 S-Log3 / Log3G10 才会打开，
  只用 N-Log 的人选什么都会跳回去。
- N-Log 是相机自己的设置，关机后还在；所以存好的 N-Log LUT 在开机后也自动恢复。
  文件只读一次，读不到就保持原厂。相机当时不是 N-Log 时不套用、不改相机的色调，
  每 2 秒看一次，等相机切到 N-Log 再套用。S-Log3 / Log3G10 开机后仍回到 N-Log，要重新选。
- 菜单文字不要用“监”字：机身菜单字体没有它，会显示成方块，因此写“预览”。

## 菜单 v2 测试

`tests/video_color_lut_menu_v2_test.c` 校验 3 个选项、中英文字、位置 40
与默认 N-Log，并模拟卸载 `video_color_lut.wlm` 后菜单注册表移除该行。
真机需看 `DIAG.TXT` 的 menu2 槽位/owner 与 `Log 格式` 行是否出现。
