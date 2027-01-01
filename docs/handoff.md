# M6GA-Plugins 协同交接指南（第三轮内测）

## 视频色彩 0.1.13 · H22.14

实机报告 H22.13 菜单偶尔没有显示，启动和两次换表的日志未见加载错误。H22.14 处理分片中断和首次目录打开失败，配套 Port 等待完整列表，34 项内使用原生滚动。需实机复测，尤其是刚启动、快速进入和返回。

## 视频色彩 0.1.12 · H22.13

H22.12 用户确认可用。还原和创意改为两个原厂列表，均直接选文件，沿用完整路径。安装器可以按相对路径生成 LUTS/names.json，手动复制无须提供。配套 Port 同时处理两张列表的异步选中反馈。需上机验证。

## 视频色彩 0.1.11 · H22.12

H22.11 实机分类后没有文件列表，且原厂查看辅助开启时关闭还原仍显示还原效果。改为直接列出各子目录的文件并保留相对路径，关闭时同步关闭原厂查看辅助。需上机复测翻页、勾选和关闭后的取景。

## 视频色彩 0.1.10 · H22.11

三种曲线的分类改为卡上各自的一级目录，根目录的 RED BASE 仍作为自动还原。配置保留相对路径，回退前先选自动。取景切换仍通过原厂提交接口，录制门禁保持。待真机验收。

## 视频色彩 0.1.9 · H22.10

Log3G10 的文件选择按 IPP2 技术还原、RED 创意风格、其他文件分类。自动项仍加载 RED BASE。分类只过滤列表，文件确认后沿用按曲线保存与失败回退的流程。N-Log 和 S-Log3 沿用原列表。待真机核实长列表翻页、勾选与重启恢复。


## 视频色彩 0.1.8 · H22.9

还原只供监看。录制采用内置 Log 曲线，配套 Port 拒绝非原始表及旧录制路线。格式回退与 LUT 安装错误分别处理。待机身验证三种曲线连续切换、还原开关及失败后重试。


> **强制同步规则**：本文档是 `M6GA-Plugins` 第三轮内测与多人 / 多 Agent 协作的**唯一实时交接账本**。任何涉及插件修复、版本升级、真机验收状态变更、仓库结构调整或发版的操作，**必须同步更新本文档**（见 [AGENTS.md](../AGENTS.md) §1.5）。

---

## 1. 文档定位与 PR 同步边界

1. **接手先读本文**：新贡献者或 AI Agent 启动任务前，先阅读 [AGENTS.md](../AGENTS.md)、[完整开发与 Port 协同指南](DEVELOPMENT_GUIDE.md) 与本文档，以确认当前分支、底座基线、插件状态、待修重点与发版规则，避免基于过期分支重复劳动。
2. **随改动同步更新**：
   - 在 **`dev` 分支**（第三轮内测集成主干）进行修复、合入、测试登记或发版时，**必须在同一次提交或同一次 PR 中同步更新本文档**（更新第 5 节对应插件行的状态/备注，并在第 7 节追加一条简短日志）。
   - 向 **`main` 分支**提交单插件稳定验收 PR（`plugin/<id>` 或 `plugin/<id>/<topic>`）时，仍严格遵守零冲突规则（**仅修改 `plugins/<id>/` 内部文件**，以通过 CI 的 `--check-pr origin/main`）；合入 `main` 后，由维护者在 `dev` 或单独的 `infra` 提交中同步更新本文档状态。
3. **禁止跨插件冲突与脱敏红线**：本文档位于公开仓库，严禁写入本机绝对路径、固件镜像名/哈希、密钥、个人邮箱、私有内测表 URL token 或未脱敏日志。每次提交前必须通过 `make check`（`tools/check_public_export.py` 0 违规）。

---

## 2. 最新仓库结构与配套基线

### 2.1 `M6GA-Plugins` 双常驻分支

旧有的历史临时分支（`dev-*`、`integ/*`、`pre-release` 等共 78 条）已清理收敛，远端仅保留两条常驻分支：

| 分支 | 定位与准入门槛 | 对应分发通道 | 索引文件（固定 `catalog` Release） |
|---|---|---|---|
| `main` | 仅收录**已真机验收**的稳定插件（当前 4 个）与根目录基建（`infra`） | `stable`（`prerelease = false`） | `release.json` |
| `dev` | **唯一长期测试集成主干**（全部 32 个插件，当前处于第三轮内测修 Bug 与联调阶段） | `beta`（`prerelease = true`） | `release-beta.json`（以 `release.json` 为底兜底） |
| `plugin/<id>` / `plugin/<id>/<topic>` | 短期开发或修复分支，合入后即删 | 不直接发版 | — |

> 历史原型说明：未合入主干的旧原型分支已归档为只读 Tag `archive/dev-dehaze-20261221`。

### 2.2 配套仓库基线（编译与联调必需）

| 仓库 | 当前推荐分支 / 基线 | 作用与关键特性 |
|---|---|---|
| `M6GA-Plugins` | `dev` | 全部 32 个 Portable（EL0）插件源码、双通道 `m6ga.release/v2` Schema 与发版工作流 |
| `M6GA-Fenestra` | `0.5.1`（Port `v0.5.2-beta.3`，Core ABI 3） | 底座 SDK 与 C2.01 Port（FPB1 单文件组合包 + `FXBPKG02` 分级按需启动包，不含彩蛋；第三轮实机调试依赖其 USB 截图采集与远程菜单按键原生掩码修复） |
| `M6GA-Installer` | `feat/fpb1-bootpkg-v2`（本地适配推进中） | 已适配 FPB1、`FXBPKG02`、固定 `catalog` 双通道索引、单插件按需安装与统一合集包一键安装 |

> RAW 预拍摄 R1 为本地联调版。插件 0.1.2 的主菜单支持 beta.3，照片 i 菜单需要配套的本地测试 Port `v0.5.2-beta.4`。公开基线未变。

> 提醒：编译最新 `theme` v0.5.0、`debug_bridge` v0.3.2（op 38）等插件必须使用匹配的 `M6GA-Fenestra` `0.5.1` SDK，不要混用旧版 SDK。

### 2.3 标准拉取、校验、构建与打包命令

```sh
# 1. 拉取当前第三轮内测联调源码与配套底座
git clone -b dev https://github.com/Make-Z63-Great-Again/M6GA-Plugins.git
git clone -b 0.5.1 https://github.com/Make-Z63-Great-Again/M6GA-Fenestra.git

# 2. 在 dev 分支校验全部插件（放行预发布版本与待真机验收 compat）
python3 -B scripts/build_plugin.py --channel beta

# 3. 稳定模式校验（main 分支强制使用）
make validate

# 4. 单独校验、测试并编译单个插件
make -C plugins/<id> validate test build FENESTRA_SDK_DIR=/path/to/M6GA-Fenestra

# 5. 运行仓库规范测试与全部插件宿主机测试
make test

# 6. 提交前必跑：公开导出脱敏检查（必须 0 违规）
make check

# 7. 本地打包统一合集包（确定性 zip + 内置/外置 SHA256SUMS.txt）
python3 -B scripts/build_plugin.py --channel beta --compile \
  --pack-bundle build/bundle/M6GA-Plugins-v0.5.0-beta.2.zip \
  <plugin_ids...>
```

---

## 3. 双通道与双模式发版要求（硬约束）

本仓库采用**分支管源码（`main` / `dev`）、Release 管分发通道、固定 `catalog` 索引统一喂给安装器**的架构，同时支持**单插件独立发版**与**统一插件合集包发版**（操作步骤见 [RELEASE_GUIDE.md](RELEASE_GUIDE.md)，接口契约见 [DOWNLOADER_API.md](DOWNLOADER_API.md)）。

### 3.1 三类不可变 Release Tag

| 发布类型 | 稳定版 Tag（来自 `main`） | 测试版 Tag（来自 `dev`） | 关键产物 |
|---|---|---|---|
| 单插件独立发版 | `<id>@vX.Y.Z`（如 `shutter@v0.3.1`） | `<id>@vX.Y.Z-beta.1`（如 `nraw_tier@v0.3.0-beta.1`） | `<card_file>`、`M6GA-Plugin-<id>-v<ver>.zip`、`SHA256SUMS.txt`、`manifest.json`、`changelog.json`、声明的 `assets` |
| 统一插件合集包 | `vX.Y.Z`（如 `v0.5.0`） | `vX.Y.Z-beta.1`（如 `v0.5.0-beta.2`） | `M6GA-Plugins-<tag>.zip`（含 `FENESTRA/PLUGINS/*.wlm`、声明资源、可选 `FENESTRA/BOOTPKG.BIN`、`SHA256SUMS.txt`）、外置 `SHA256SUMS.txt` |
| 固定聚合索引 | `catalog`（`latest=false`） | 同一个 `catalog` Release | `release.json`（稳定索引）、`release-beta.json`（测试索引）、`<id>.json`（全量更新日志） |

- **不可变铁律**：已发布的版本 Tag 与附件永不覆盖或删除重发；发现严重缺陷必须通过 `--yank` 在索引中标记 `yanked: true` 与 `yanked_reason`，修复后升版本号重新发版。
- **防遮蔽兜底**：`release-beta.json` 始终通过 `--base-release` 以 `main` 的 `release.json` 为底增量覆盖，并保留既有顶层 `bundle` 指针；单插件发 beta 时**不会**顶掉其他插件或合集包。
- **禁用旧模式混淆**：禁止再把单插件测试包直接混发为无 `@` 前缀或不含 `catalog` 登记的孤立 Release。

### 3.2 三套 GitHub Actions 工作流

| 工作流文件 | 触发方式 | 核心职责 |
|---|---|---|
| `.github/workflows/plugin-ci.yml` | `main` 与 `dev` 的 `push` / `pull_request` | `main` PR 强制 `--check-pr origin/main`（`infra` 标签除外）与 `make validate`；`dev` 使用 `scripts/build_plugin.py --channel beta`；双分支均必跑 `make test` 与 `make check` |
| `.github/workflows/release-plugin.yml` | `main` 推 `plugins/**` 自动触发；或手动 `workflow_dispatch`（选 `channel=stable` / `beta`） | 单插件独立编译、打包单插件 zip、发不可变 Release，增量更新 `catalog/release.json`（`stable` 同步回填 `release-beta.json`）或 `catalog/release-beta.json` |
| `.github/workflows/release-bundle.yml` | 手动 `workflow_dispatch`（指定 `tag`、`channel`、可选 `exclude_burst_c40`、`min_port_version`、`sdk_ref`、`dry_run`） | 编译选定插件、调用 `--pack-bundle` 生成确定性合集包并发布 Release，仅调用 `--update-bundle` 更新对应通道索引的顶层 `bundle` 指针（保留既有单插件条目） |

> 云端自动编译需在仓库 Settings › Actions › Variables 配置 `FENESTRA_SDK_REPO`（`Make-Z63-Great-Again/M6GA-Fenestra`）与 `FENESTRA_SDK_REF`（如 `0.5.1`）。

### 3.3 发版前最低检查

- **合入 `dev` / 发测试版（`beta`）**：
  - `python3 -B scripts/build_plugin.py --channel beta` 通过；
  - `make test` 与 `make check` 通过；
  - 菜单职责边界满足 [AGENTS.md](../AGENTS.md) §0（扩展功能只放开关，选择项进原厂菜单/`i` 菜单）；
  - 同步更新本文档第 5 节状态与第 7 节日志。
- **合入 `main` / 发稳定版（`stable`）**：
  - 必须完成真机验收，`version` 无预发布后缀；
  - `plugin.json` 使用 `m6ga.plugin/v2`，`compat.verified_hardware` 非空且如实填写；
  - `README.md` 的 `## 更新日志` 顶部为 `### vX.Y.Z (YYYY-MM-DD)` 且与 `plugin.json` 一致；
  - PR 仅修改单个 `plugins/<id>/` 目录，且通过 `make validate`、`make test`、`make check` 与 `--check-pr origin/main`。

---

## 4. 第三轮内测（Round 3 Beta）当前进展与重点测试项

- **当前阶段**：第三轮内测进行中（测试反馈登记在组织内部飞书「内测反馈收集系统 › 第三轮内测」，如需表格入口请联系仓库维护者）。
- **测试包形态**：FPB1 单文件 `BOOT.BIN` + 31 插件 `FXBPKG02` 分级按需 `BOOTPKG.BIN`（内嵌简体中文字体，**不含暂停占位 `burst_c40`**；所有插件 `switch.default` 均为 `false`）。
- **严禁内容**：默认不合入、不打包任何彩蛋提交。
- **本轮重点关注与待修/复测清单**：
  1. **`debug_bridge` v0.3.3**：配合 `M6GA-Fenestra` 的 USB 截图采集与远程菜单按键原生入队修复，重点验证 op 38 后屏截图代理、40 字节 `UI_STATE`、远程按键、GATE 持久化与 `FS_LIST` 子目录。
  2. **`ai_model_switch` v0.1.1**：验证 V10 五模型（含 `BIRDFIND.BIN` 鸟类识别）在原厂 AF 列表中的切换与回滚稳定性。
  3. **`video_color_lut` v0.1.3**：复测 View Assist 缓存刷新、LUT 文件列表选中黄框（由 Port 通用 LIST 列表页 `list_focus_sync` 调原厂勾选函数修复，所有插件列表同受益）；已统一 `plugin.json` 扩展开关标题为「视频色彩 LUT」，消除打开总开关时由「Log 格式」跳变的问题。复测离线双平面 10-bit 四面体 LUT 与选项闪回。
  4. **`theme` v0.5.1**：验证目录式主题加载（需完整复制 `THEMES/`）、双语菜单文案协同、颜色动效与中文字体块回收。
  5. **重点复测组**：`r3d_ne`、`nraw_tier`、`blacklevel`（忙轮询与确认持久化）、`photo_look`（开关持久化）、`photo_tools`（框线清理）、`pixel_shift`（润饰入口合成 DNG）、`raw_precapture`（C120 与缓存计数）、`opengate`、`facereg`、`safe_format`（**高风险**：测试前务必备份卡内素材）。
- **已知底座约束**：在 `FXBPKG02`（静态分级启动包）模式下，Port 从 `BOOTPKG.BIN` 加载模块映射，不会自动用同名散装 `.wlm` 覆盖包内模块；涉及单插件热更联调时请确认所用底座加载模式并重打包 `BOOTPKG.BIN`。

---

## 5. 全部 32 个插件实时状态台账

> 每次改动插件、收到实测结论或完成发版时，请直接更新本表对应行。

| 插件 ID | 短名 | 版本 | 分类 | 当前状态 | 第三轮关注点 / 备注 |
|---|---|---|---|---|---|
| `af_overlay` | `afoverly` | `0.2.0` | `focus` | `dev` 第三轮内测 | 常规回归：单点 AF 主体框叠加 |
| `ai_model_switch` | `aimodels` | `0.1.1` | `focus` | 第三轮修复待真机复测 | 补齐 `FX_EVENT_STOP` 停机恢复（`restore_all` + `detach` + `FX_LIFE_FINISH`）防热启 `FX_STALE`，无增强模型且加载失败时第 0 项提示「原厂模型(加载失败)」；重点测试：V10 五模型与鸟类识别切换 |
| `battery_guard` | `batguard` | `0.1.0` | `system` | `dev` 第三轮内测 | 常规回归：低电量暂停写入保护 |
| `blacklevel` | `blklvl` | `0.1.1` | `photo` | `dev` 第三轮内测 | 重点复测：照片门控已归入照片分组 |
| `burst_c40` | `burstc40` | `0.2.0` | `photo` | 暂停占位（未入包） | 暂未打入第三轮组合包，`extensions_switch` 临时豁免 |
| `cfgmenu` | `cfgmenu` | `0.1.0` | `system` | `dev` 第三轮内测 | 常规回归：扩展配置菜单开关记忆 |
| `compose` | `compose` | `0.1.0` | `assist` | `dev` 第三轮内测 | 常规回归：多画幅构图框线与竖拍切换 |
| `debug_bridge` | `dbgbrdg` | `0.3.5` | `tools` | H2 本地实验，待真机 | 新增只读 op 39/40，配套 H2 Port 与主机。原有写操作仍限 FENESTRA。保留截图和菜单控制。 |
| `desqueeze` | `desq` | `0.1.1` | `display` | 第三轮修复待真机复测 | 修复机内回放仍为 16:9（Port 后屏回放框按比例收缩）；关机回「关」为倍率仅存 RAM 的设计行为；待真机复测回放画幅 |
| `facereg` | `facereg` | `0.4.1` | `focus` | 第三轮修复待真机复测 | 修复开启人物侦测仍误报「请开启人物侦测」（读取 DSID 0x0600058d 区分 Auto/People/Off、空表去抖、冻结帧不残留误报；配合 Port AF 历史环最新帧/回溯方向修复）；待真机复测登记与自拍识别 |
| `fn3` | `fn3` | `0.1.1` | `assist` | 第三轮修复待真机复测 | 明确未在 f2/f3/g2 确认分配前 Fn1+Fn2 走原厂功能；修复菜单 `GATE_SET` 路径改运行态未同步 `next_mask`/`dirty` 导致关机重启开关回退（Port 侧）；待真机验证组合键映射与冷热启动保持 |
| `grid_unlock` | `gridunlk` | `0.1.1` | `assist` | **`main` 已验收** | `main` 存量 `v1`，`dev` 已升 `0.1.1`；待后续独立验收 PR |
| `guide` | `guide` | `0.2.2` | `assist` | `dev` 第三轮内测 | 常规回归：手持稳定辅助常亮与方向提示 |
| `gyro_sidecar` | `gyroside` | `0.6.3` | `video` | H22.17 本地候选，真机待验 | 停录提交失败保全数据，分别重试原始和 CSV 改名。 |
| `hlrange` | `hlrange` | `0.2.0` | `photo` | `dev` 第三轮内测 | 常规回归：高光重点测光扩展范围 |
| `lang_switch` | `langsw` | `0.1.2` | `system` | **`main` 已验收** | `main` 存量 `v1`，`dev` 已升 `0.1.2`；待后续独立验收 PR |
| `nlog_nr` | `nlog_nr` | `0.1.0` | `video` | `dev` 第三轮内测 | 常规回归：N-Log 高感降噪独立调节 |
| `nraw_tier` | `nrawtier` | `0.3.3` | `video` | 本地 R12.3，QEMU 专项通过 | 原厂四档确认时提交预算。复测主副码流、46 行时长、热重启和重复开启时的 Basic 恢复。实拍待验。 |
| `opengate` | `opengate` | `0.2.1` | `video` | 第三轮修复待真机复测 | 修复拆分文件时 N-RAW IFD `count` le32 解析与首 box 覆盖回退、hook 漏掉 `>0x400` 头、`installed` 门误拒 3:2、latch 刷新点单一、`word[5]` 串味，移除乱注册的 menu3 PAGE_HOOK/IMENU_BIND；Port 侧同步修复；待真机复测 4K/6K OG 监看、回放比例与 6K Basic/Fine 切换稳定性 |
| `photo_enhance` | `photenh` | `0.1.0` | `photo` | `dev` 第三轮内测 | 常规回归：延时曝光平滑与长曝降噪计时 |
| `photo_look` | `photlook` | `0.1.1` | `photo` | `dev` 第三轮内测 | 重点复测：风格开关持久化与 LUT/柔焦 |
| `photo_tools` | `phottool` | `0.1.9` | `photo` | H22.21 真机待验 | 配套 Port 声明高速能力后，SDR 子页的 HEIF 和 HEIF 超精细可在 C15、C30、C60、C120 申请拍摄。旧底座继续暂停，沿用 SDR1 卡上偏好。 |
| `pixel_shift` | `pixshift` | `0.1.1` | `photo` | 第三轮修复待真机复测 | 修复 Port 合成中断/介质抖动时文件与目录句柄泄漏，以及插件 STOP 时本地标志已清导致跳过服务侧 CANCEL/SCAN_END；另修 Port 列表页卸载清零 `list_origin` 与原地 memset 句柄；句柄/返回链与 Live View 黑屏的直接因果待真机复测 |
| `r3d_ne` | `r3d_ne` | `0.1.0` | `video` | 第三轮 Port 修复待真机复测 | 配套 Port `v0.5.2-beta.2` 修复 `0x10a` 行 `0x31b8` 图标型值控件 `"R3D NE"` Badge 显示与切回原厂还原；重点复测：仅持久化已确认 RAW 选择与重试 |
| `raw_precapture` | `rawprec` | `0.1.3` | `photo` | 本地 R12.10，待真机 | 图像品质页和扩展功能共用开关 39。配套 Port 在 C120 的 HE / HE★ 档确认 JPEG 待机后，选 RAW 即可用当前画质规划首帧。刚切入 C120、关闭后重开及缓冲不合格时可能仍为 JPEG。实际 NEF、取景和热重启待验收。 |
| `recfx` | `recfx` | `0.3.0` | `audio` | `dev` 第三轮内测 | 常规回归：录音通道、滤波与增益 |
| `safe_format` | `safefmt` | `0.1.0` | `system` | 第三轮 Port 修复待真机复测 | 插件未改；Port 修复拦截清理后未重挂卷即返回成功、保护窗口状态设反及 SETTLE 非 READY 即误判丢卡触发 `loader_drain` 卸载扩展菜单的问题，收紧 fail-closed 挂载/关闭判据；高风险，测前必备份素材 |
| `shutter` | `shutter` | `0.3.0` | `audio` | **`main` 已验收** | 原厂声音菜单追加自定义 WAV（`main` 存量 `v1`） |
| `theme` | `theme` | `0.5.1` | `display` | 第三轮修复待真机复测 | 校正扩展开关路径说明为「设定 › 扩展功能 › 系统设置 › 显示风格」与日志版本串；`zh_font failed -6` 由 Port 字体块分配前回收未 pin 闲置块修复；需完整复制 THEMES/ 与 FONTS/ 后真机复测 |
| `video_color_lut` | `videocol` | `0.1.15` | `video` | H22.17 本地候选，真机待验 | 拒绝过期 LUT 选择，重读配置并保留未保存的选择。 |
| `vidrate` | `vidrate` | `0.1.6` | `video` | 本地 R12.3，QEMU 专项通过 | 配套 Port `v0.5.2-beta.18`，修复 H.265 和 ProRes 确认随即录制时沿用旧档，忙时回退原厂设置。取景、成片和回放待实机。 |
| `vorient` | `vorient` | `0.1.0` | `video` | **`main` 已验收** | 视频方向标记（`main` 存量 `v1`） |

---

## 6. AI Agent 自动化协同清单

### 接手任务前（必做）
1. 依次阅读 [AGENTS.md](../AGENTS.md) → [DEVELOPMENT_GUIDE.md](DEVELOPMENT_GUIDE.md) → 本文档 → 目标插件 `plugins/<id>/{plugin.json,README.md,Makefile,src/}`。
2. 确认当前处于 `dev` 分支（修复第三轮内测问题）还是基于 `main` 切出的 `plugin/<id>`（提交已验收稳定版）。
3. 核对 `M6GA-Fenestra` SDK 版本与目标插件依赖服务一致。

### 完成每次更新后（必做）
1. 在 `dev` 分支运行 `python3 -B scripts/build_plugin.py --channel beta`（`main` 用 `make validate`）、`make test` 与 `make check`（全部 0 违规）。
2. 若在 `dev` 或维护者 `infra` 提交上变更了任意插件行为、版本、测试结论或发版状态，**同步更新本文档第 5 节与第 7 节**。
3. 若提交的是面向 `main` 的 `plugin/<id>` PR，不在该 PR 内改 `docs/handoff.md`（避免触发 `--check-pr origin/main` 拦截），改为在 PR 描述中注明「合入后需更新 `docs/handoff.md` 对应行」。
4. 明确区分「宿主机测试通过」与「真机已验收」，未经维护者确认不要自行 `git push` 或写实体卡。

---

## 7. 交接更新日志

| 日期 | 分支 / 里程碑 | 变更摘要 |
|---|---|---|
| 2027-01-01 | 本地 H22.21，未发布 | `photo_tools` 0.1.9 将高速授权与普通档分开。主机回归覆盖四档授权、切回普通模式、旧端暂停和撤销。真机拍摄、实际速度和回放待验。 |
| 2027-01-01 | 本地 H22.20，未发布 | `photo_tools` 0.1.8 增加 HEIF 超精细，旧底座仍显示两个选项。插件与原生菜单主机测试覆盖格式切换、关机后偏好恢复和高帧率暂停，实际成片与机内回放待验。 |
| 2026-12-31 | 本地 H22.17，未发布 | gyro_sidecar 0.6.3 独立处理改名和关闭错误。video_color_lut 0.1.15 修复过期菜单选择和配置恢复。配套 Port v0.5.3-beta.24，真机待验。 |
| 2026-12-31 | 本地 H22.16，未发布 | `gyro_sidecar` 0.6.2 预写原始数据与同名 GCSV，忙时保留收尾状态。`video_color_lut` 0.1.14 修复目录和保存。配套 Port v0.5.3-beta.23，主机及 QEMU 验证，真机待验。 |
| 2026-12-31 | 本地 H21，未发布 | `gyro_sidecar` 0.6.1 在原始包提交成功后仅请求一次 GCSV 导出。H20 已实拍验证双文件导出，H21 自动选择待实机验证。 |
| 2026-12-31 | 本地 H20，未发布 | `gyro_sidecar` 0.6.0 在 GRAW 提交成功且 Port 明示支持后通过 op 21 分批写两份 GCSV。旧 Port 保留 GRAW 流程，未完成机身验收。 |
| 2026-12-30 | 本地 H2，未发布 | `debug_bridge` 0.3.5 支持分页查看卡根目录和只读下载。宿主覆盖缓存隔离、错误路径及普通和批量读取。实机浏览与校验仍待验收。 |
| 2026-12-30 | 本地 GRAW2，未发布 | `gyro_sidecar` 0.5.0 仅导出 M6GAGRY2，核对包总数、读写长度、显式 EOF 和提交状态。旧版接口将释放片段并报告错误。 |
| 2026-12-30 | 本地 R12.10，未发布 | `raw_precapture` 0.1.3 增加可选的 C120 JPEG 预备请求，旧底座拒绝后保留原 RAW 流程。配套底座在关闭时清除预备状态，已标记帧按原计划完成。尚未验证机身速度和产出。 |
| 2026-12-30 | 本地 R12.9，未发布 | `photo_tools` 0.1.5 在 SDR 选择成功回执后继续处理同一次选择，保留全部读回和授权步骤。未改变空闲轮询频率。真机延迟、拍摄与写卡仍需验收。 |
| 2026-12-30 | 本地 R12.5，未发布 | `photo_tools` 0.1.4 修复慢速调度漏处理选择。在 SDR 的 C15、C30、C60、C120 下首次选择或重复确认 HEIF 时保留偏好，停用高速拍摄后才允许恢复编码。配套底座分开显示勾选、应用中、暂停与生效。宿主及离线回放通过，实际文件和菜单交互待验收。 |
| 2026-12-29 | 本地 R12.3，未发布 | `vidrate` 0.1.6 与 `nraw_tier` 0.3.3 通过可选协议预先提供策略，原厂菜单确认时即生效。旧 Port 继续使用异步流程。QEMU 已核对立即录制、取消、忙期拒绝、停录保存与热重启。硬件编码、实际取景和成片仍待验证。 |
| 2026-12-29 | 本地 R6，未发布 | `vidrate` 0.1.5、`nraw_tier` 0.3.2 配套 Port `v0.5.2-beta.9`。4K 59.94p 10 位与 8 位各五档取值、跨轮询短录、热开和关开在 QEMU 验证。保留 R5 动作数据及此前 RAW 预拍。未连接相机，未作硬件验收。 |
| 2026-12-29 | 本地 R5，未发布 | `gyro_sidecar` 0.4.0 配套 Port v0.5.2-beta.8，op 17 识别格式，op 18 和 19 分别读取历史与原厂结果。合成输入下核对 65 组三路历史值和 39 条原厂返回。文件分别提交，旧底座按原流程导出。只在原有开关启用后采集。无真机验收。 |
| 2026-12-29 | 本地 R4，未发布 | 配套 Port `v0.5.2-beta.7`。保留 R3 菜单和其他插件。三段 QEMU 合成片段共 2,201 条六通道样本逐行核对。复核争锁和重复时间戳丢样、反向留出转角、视频时间及 GCSV 读回。旧 Port 回退为四列 GCSV。实际减震机构输出与长录待真机验证。 |
| 2026-12-29 | 本地 R3，未发布 | 按指定布局新增视频品质（H265）同级单选列表，放在视频品质（N-RAW）之后。原厂无 H.265 品质同名控件。使用 `z63.menu` v2 位置 21，档位不占用扩展页，切换 8 位与 10 位保留比例，选 100% 恢复原厂。根页位置、勾选、返回、文件类型和编码参数已离线验证。 |
| 2026-12-29 | 本地 R2，未发布 | 配套 Port `v0.5.2-beta.5`。保留 RAW 预拍摄 R1，更新 `vidrate`、`nraw_tier`、`gyro_sidecar` 和 `video_color_lut` 的格式标签。视频档位放入原厂列表，扩展分类仅提供开关与状态。AArch64 专项回放使用模拟设置、调度和传感器输入，不能代替整机启动、长录及回放验收。 |
| 2026-12-29 | `raw_precapture` R1 本地联调 | 修复扩展开关迁移遗漏的图像品质页。WLM 由同一个异步状态机处理两处开关。配套 Port 仅在照片画质界面选择普通列表。QEMU virt 测试使用模拟设置及显示服务，未跑整机冷启动。 |
| 2026-12-29 | `dev`（文档完善） | 新增端到端 [DEVELOPMENT_GUIDE.md](DEVELOPMENT_GUIDE.md)（三仓架构、EL0 编码/停机/内存/菜单规范、现行服务全景与 Port 跨仓协同 7 步 SOP），并在 `README.md`、`AGENTS.md`、`CONTRIBUTING.md` 挂链且对齐 `M6GA-Fenestra v0.5.2-beta.3` 基线；配套 `M6GA-Fenestra` 同步新增 `docs/PLUGIN-PORT-COLLABORATION.md`。 |
| 2026-12-29 | `dev` | 修复第三轮日志与截图反馈并配套发布 `M6GA-Fenestra v0.5.2-beta.3`：`ai_model_switch` 补齐 `FX_EVENT_STOP` 停机清理与 `FX_LIFE_FINISH` 防热启 `FX_STALE`，加载失败时第 0 项显示「原厂模型(加载失败)」；`video_color_lut` 增加 `m3_events_drained` 确保 `menu3` 先排空 `POLL_EVENT` 再执行 `SET_VALUE`；`debug_bridge` 写入子目录前自动逐级调用 `FS_MKDIR` 创建缺失父目录；配套底座修复多插件 `FX_BUDGET` 预载释放重试、`nlog_nr.level` 泄露进 `0x117`、`0x116`/`0x117` 色调回显与幽灵选项、`CONTROL_LIST` 标题回显、字体发布顺序及缺字「探→查」。宿主机测试与编译通过，待真机验收。 |
| 2026-12-28 | `dev` | 统一 `video_color_lut` `plugin.json` 扩展菜单开关标题/帮助文案与运行态 `videocol.gate`（「视频色彩 LUT」/「Video Color LUT」），消除开关后名称跳变；同步配套底座基线至 `M6GA-Fenestra` `v0.5.2-beta.2`（修复 `0x80001008` 原生列表子页误判、`0x117` `vidrate` H.265 码率行显隐/弹窗及 `0x10a` 行 `0x31b8` `r3d_ne` 图标型值控件 Badge 显示与还原）。宿主机测试通过，待真机复测。 |
| 2026-12-28 | `integration/round3-bugs-20261228`（本地，未 push） | 第三轮内测飞书与内测群反馈集中修复（仅宿主机测试/静态与反汇编证据，未真机验收）：升级 `desqueeze` v0.1.1（回放画幅 Port 框高修复）、`opengate` v0.2.1（N-RAW 头解析/覆盖回归、hook 长度与 3:2 门控、latch/word[5]、移除乱注册 menu3 事件）、`facereg` v0.4.1（DSID 读取+提示去抖，配 Port AF 环索引修复）、`pixel_shift` v0.1.1（STOP 无条件取消/结束扫描，配 Port 句柄关闭修复与列表页 Back/句柄保留）、`raw_precapture` v0.1.1（去全局 HSFC 劫持、修 strip 池泄漏与 0×0 NEF）、`fn3` v0.1.1（分配提示与菜单 `GATE_SET` 持久化修复）、`theme` v0.5.1（路径说明；Port 字体块回收修 `-6`），Port 另修通用 LIST 选中勾选/黄框与格卡保护重挂/挂载窗口误判丢卡（`safe_format` 插件代码未改）。另将 `photo_tools` 升至 v0.1.3：Port 菜单开关对 bit 24 同步 `enabled_mask` 并在关闭时立即 `sdr_revoke`/`pt_i_revoke_wide` 撤销宽幅裁切，LV 路由补齐 `+0x14/+0x16` 居中偏移。 |
| 2026-12-28 | `main` / `dev` | 收敛远端为双常驻分支（清理 78 条历史分支，归档 `archive/dev-dehaze-20261221`）；合入双通道 `m6ga.release/v2` Schema、`release-plugin.yml` / `release-bundle.yml`；建立本文档并登记第三轮内测 32 插件基线。 |
| 2026-12-28 | `main` / `dev` | 新增独立发布操作手册 [RELEASE_GUIDE.md](RELEASE_GUIDE.md) 并从 `AGENTS.md`/`CONTRIBUTING.md`/`README.md` 挂链；修复 `release-bundle.yml`（YAML `!inputs.dry_run` 解析失败、移除覆盖单插件链接的循环并补 `dry_run` 校验）、`release-plugin.yml`（`notes.md` 移出附件目录、稳定回填 beta 版本保护）与 `tests/test_oneshot_audit.py`（`main` 存量 `v1` 插件版本门控兼容）。 |
| 2026-12-28 | `dev` | `debug_bridge` v0.3.3：修复 `FS_LIST` 子目录缓冲 16B 越界与长度限制、超长拼接路径截断、子目录 `FS_STAT` 误报 `exists=0`；明确 Thin Port `status.modules.active` 口径。配套 Port `0.5.1` 修复原厂按键入队（`0x403f903c` + `GuiWcEv2` bit1）、`GATE_SET` catalog 持久化与并发重试、op 38 全菜单页截图；Host 同步修复 `ui_tap` 打包/长度与超时恢复。仅宿主机测试通过，待新包真机验收。 |
