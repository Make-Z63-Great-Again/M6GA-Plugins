# photo_look（照片风格）

将原 `photolut`（照片 LUT）、`photofx`（镜头特效）、`filmlook`（影像风格）合并为单一便携模块，并替代占位 `dehaze`。在尼康 Z6III（C2.01）把照片压缩成 JPEG 之前，通过单一 `camera.photo.finish` 通道**读取一次、顺序执行三阶段、写回一次**：

1. **3D LUT（`.cube`）** — `src/core/lut.c`
2. **镜头特效（微缩 / 柔光 / 留色）** — `src/core/photofx.c`
3. **影像风格（色调 / 噪点 / 通透去雾）** — `src/core/film.c`

RAW 不受影响，取景画面不变，不写相机闪存，不含固件地址。

## 维护者

- `@Ran-ying`

## 支持环境与依赖

- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 目标平台：尼康 Z6III（C2.01），Fenestra Portable EL0 模块（`m6ga.plugin/v1`）
- SDK 版本：基于 `M6GA-Fenestra` v0.4.0-alpha.4（`af4a2f53`）权威 `port_photo_finish.h`
- 必需服务（`requires`）：
  - `service:card.files`（读写配置、日志与读取 `.cube` LUT）
  - `service:camera.photo.finish`（单次注册顺序 `FX_PHOTO_ORDER_LUT = 100`，内部串行三阶段）
  - `service:z63.menu`（在原厂照片色调槽位 `FXH_PLACE_NATIVE_PHOTO_TONE` 下注册 6 行菜单）
- 硬件能力：`required = 0x770000`、`simd = true`、`optimize = 2`
- 冲突插件（`conflicts`）：`photolut`、`photofx`、`filmlook`、`dehaze`（请勿与上述插件同时启用）
- `camera.photo.log` 为可选服务。仅当 `PHOTOLOOK.CFG` 设置 `L1` 时请求 N-Log 显影。服务不可用时回退至普通 SDR 流程，N-Log 显影仍待真机验证。

## 功能与使用

> **菜单职责边界（`AGENTS.md` §0）**：扩展功能菜单（`cat_photo`）仅放置总开关。已通过 `z63.menu` v3 `INSERT_ROW` 将「照片风格」子页挂载至 `2/0x0056`（设定优化校准），并移除重复的 `LIST_EXTEND (PICTURE_CTRL)` 注册；关闭总开关时立即注销子页并停用照片管线。待配合新 Port 真机回归验收。

- `make pack` 使用 FAT32 短文件名 `FENESTRA/PLUGINS/photlook.wlm`。独立构建仍生成 `photo_look.wlm`。
菜单位置：`照片拍摄菜单 › 设定优化校准 (2/0x0056)` › **照片风格**（共 6 行，字库已避开缺字 `靠 / 胶 / 颗 / 粒 / 雾`）：

| 行 | 标题 | 选项 |
| --- | --- | --- |
| 0 | `LUT` | `关闭` / `没有文件` / `A:\FENESTRA\LUTS\*.cube`（最多 48 个，2–65 级 3D LUT） |
| 1 | `强度` | `100%` / `75%` / `50%` / `25%` |
| 2 | `镜头特效` | `关闭`、`微缩-中/上/下`、`柔光-弱/中/强`、`留色-红/黄/绿/蓝`、`微缩+柔光` |
| 3 | `影像风格` | `关闭`、`沉稳`、`鲜艳`、`柔和`、`负片`、`电影`、`琥珀`、`黑白` |
| 4 | `噪点/通透` | `关闭`、`通透-弱/中/强`、`噪点-弱/中/强 × 细/粗`、常用组合（弱细+通透弱、中细+通透中、强粗+通透强） |
| 5 | `状态` | 只读状态提示（未启用 / 等待拍摄 / 已处理张数与耗时 / 错误说明） |

### 配置文件与日志

- **配置**：`A:\FENESTRA\PHOTOLOOK.CFG`
  - 第一行格式：`P1S<0-3>L<0-1>M<0-3>T<0-3>K<0-4>F<0-7>G<0-6>H<0-3>[C]\r\n`
    - `S` LUT 强度，`L` 可选 N-Log 请求，`M` 微缩，`T` 柔光，`K` 留色，`F` 影像风格，`G` 噪点，`H` 通透去雾，末尾 `C` 表示 Cr Cb 色度序。
    - 可直接写入任意 `M/T/K` 或 `G/H` 自定义组合，插件会保留并按原参数执行。
    - 损坏、截断或越界配置会被整体忽略并回退至全部关闭默认值。
  - 第二行：普通 SDR LUT 文件名（可空）。
  - 第三行：N-Log LUT 文件名（仅在未来 Port 支持 `camera.photo.log` 且设 `L1` 时使用，可空）。
- **日志**：`A:\FENESTRA\PHOTOLOOK.LOG`（记录版本、设置、Port 注册状态、`nlog` 可用性以及最近 16 张照片的处理耗时与阶段掩码 `note[0]`：`1=LUT, 2=FX, 4=FILM, 8=HAZE`）。

### 流水线说明

- 启用镜头特效（微缩/柔光/留色）时走环形缓冲单次读写路径：新块读入后立即执行阶段 1（LUT，含 blur 前瞻采样），然后按 4 行分片执行阶段 2（镜头特效）与阶段 3（色调/颗粒/通透），最后写回一次。
- 未启用镜头特效时走轻量 band 路径：每批 4 行读入 → LUT → 影像风格 → 写回一次。
- 仅当开启通透去雾（`H > 0`）时执行一次每隔 8 行的预采样以估算大气光（若启用 LUT 则对采样行同步套用 LUT）；否则零预扫。
- 所有选项默认关闭；全部关闭时不注册 `camera.photo.finish`，相机走原厂路径。

### 局限与风险（待真机验证）

- 只处理单张与自拍的 8 位 BT.601 4:2:2 JPEG；连拍、HEIF、HLG 原样保存。
- 三阶段同时开启时的静态内存占用（BSS）较单插件更高（见下节构建数据），在 Z6III 真机需确认模块内存预算、并发与单张处理耗时是否触及 `FX_PHOTO_LIMIT_MAX_MS`（30 秒）。
- 本次未在真机拍摄验证 N-Log 显影色偏、竖拍微缩方向与 `PHOTOLOOK.CFG` 的 Cr Cb 色度序。

### 中断限制

处理过程中使用行缓冲区。服务 v1 在超时或停用后会保留已经写回的行，无法整张还原。中断后插件会停止继续写入，部分处理不会计入成功张数。重要照片请保留原始文件。

## 测试记录

- 三通道 LUT 宿主对比（基线 `ec8529d`，Windows x86-64，Clang 23.1.6 `-O2`）：2³、65³ 合成 LUT × 四档强度 × 两种色度顺序，每组覆盖全部 256³ 种 Y/Cb/Cr 输入，三通道 Q6 表值和输出字节均一致。新表末尾紧邻禁读页，未触发越界。4096×4096 的 `lut_rows` 预热后交替测量 11 轮，中位耗时从旧到新，规律图案 106.90 → 108.07 ms，伪随机输入 380.76 → 378.38 ms，差异不明显。未测机身耗时。

- 分段烘焙优化分支已通过独立 WLM 编译和 4 项宿主机测试。BSS 从 2,055,364 降至 1,700,964 字节，运行期镜像从 2,173,412 降至 1,824,484 字节。WLM 文件增至 112,232 字节。
- 新增 65³ 全表比对、留色和粗细噪点切换、大文件截断、后置色域与回读失败恢复、6048 和 8256 宽度下环形缓冲与整帧像素比对。仍需真机验证加载及处理时延。

以下为 v0.1.1 原始构建记录。

- `python -B scripts/build_plugin.py photo_look`：通过
- `python -B scripts/build_plugin.py photo_look --compile`：通过（`M6GA-Fenestra` v0.4.0-alpha.4 `af4a2f53` + LLVM `clang` / `ld.lld`）
  - 运行期使用互斥共享工作区，保留原 LUT 精度与处理顺序。
- `python -B -m unittest discover -s plugins/photo_look/tests -v`：通过（4/4 OK）
  - `test_manifest_and_readme_valid`：manifest / README / PR 单目录规则 / 冲突与依赖校验通过
  - `test_port_photo_finish_abi_matches_sdk`：与权威 SDK `port_photo_finish.h` 一致且 ABI 尺寸校验通过
  - `test_menu_strings_glyph_safe_and_fit_limits`：菜单字库无缺字（避开 `靠/胶/颗/粒/雾`）
  - `test_module_behavior_and_3stage_pipeline_on_host`：宿主机 `-Wall -Wextra -Werror` C11 单测通过，验证配置编解码与损坏回退、无 `camera.photo.log` 安全降级、环形缓冲与 band 双路径单次读写、像素级等价于 `1) LUT -> 2) 镜头特效 -> 3) 影像风格` 顺序执行，以及 65³ LUT 重读/重烘焙、缺失/损坏/中止恢复、LUT 关闭时处理等效和共享暂存区阶段互斥
- 真机验证：待完成（需要 Z6III C2.01 实机测试单张处理耗时、内存占用与各菜单行显示无缺字）

## 更新日志

### 未发布

- 镜头特效逐通道复用中间行。每行前瞻取样与求和完成后，微缩、柔光与输出行复用这段空间，保持原有采样和混合顺序。

- 33³ LUT 每节点保留 Y、Cb、Cr 三个有符号 Q6 值，整表末尾预留 2 字节以保证最后一次 SIMD 读取在界内。表大小从 287,496 降至 215,624 字节，节省 71,872 字节。
- LUT 按相邻蓝色平面分段烘焙，复用照片行窗口。全部 33³ 个表项就绪后才启用，保留 2–65 级输入。大文件若在分段烘焙后改写输入色域，按最终色域回读一次，回读失败或色域再次变化时停用该 LUT。
- 前瞻取样与行特效共用缓冲，通透测量、平滑和增益分阶段复用内存。仅生成当前粗细的噪点纹理，切换 LUT 时保留纹理与留色表。配置、LUT 和日志顺序复用文件句柄槽。

### v0.1.1 (2026-12-26)

- 让仅在 LUT 加载/烘焙期使用的 `g_lut_nodes` 与处理期窗口、前瞻、镜头特效及影像风格工作区共用同一块静态暂存区。
- LUT 重建改为重新读取并烘焙，覆盖文件变化、强度变化和失败恢复路径，保持 65³ LUT、像素输出与关闭 LUT 时行为不变。
- 增加共享区阶段互斥、失败恢复及无 LUT 像素等效宿主回归。

### v0.1.0 (2026-12-26)

- 按三行完整记录读取配置（LF 或 CRLF，两行 LUT 名可空），拒绝截断、超长或带内嵌空字节的数据，保存失败显示提示。拒绝超出浮点范围的 LUT 数值。
- 通透和平均色采样每次最多读取 256 行。服务拒绝的照片和不支持的格式不参与处理。
- 合并 `photolut`（0.2.3）、`photofx`（0.3.3）、`filmlook`（0.3.3），替代占位 `dehaze`。
- 同步 `M6GA-Fenestra` v0.4.0-alpha.3 `port_photo_finish.h` 与 `grid_unlock` 最新版 `common/fxhost.*`。
- 实现单一 `camera.photo.finish` 通道的 1) LUT → 2) 镜头特效 → 3) 影像风格单次读写流水线。
- 移除对 `camera.photo.log` 的硬依赖，改为可选安全探测与优雅降级。
