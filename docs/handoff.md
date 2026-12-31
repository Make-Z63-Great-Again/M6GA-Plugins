# M6GA-Plugins 协同交接指南（第三轮内测）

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
- **D2-13 六项复测包**（ZIP SHA-256 前 12 位 `2e700a89dcc1`）采用插件 `19e19ba` 和 Port `fa1bfbd8`，沿用 Loader `0.1.7`，包内不含 Loader。保留参考线、语言、自定义快门声和视频方向，新增照片画幅工具与像素位移合成。六项默认关闭，保留扩展入口、中文字体和格式化保护。未带照片风格、RAW 预拍、视频 Log 曲线、低码率或模型资源。先确认 D2-11 基线能正常冷启动和进入设定，再分项复测。
- **D2-12 六项内部对照包**（ZIP SHA-256 前 12 位 `8a9b4afd7cfc`）在四项基础上新增照片风格和照片画幅工具。Port `fa1bfbd8` 含首次取景参考线恢复和画幅关闭清理，快门声仍为 `0.3.2`。保留对照，未向开发组分发。
- **D2-11 四项复测包**（ZIP SHA-256 前 12 位 `f04632ab2209`）只换 D2-10 的 `BOOT.BIN`，Port `8d9f8082` 限制原厂文字回退范围。四项插件、默认开关、声音和字体均未变。仍使用 Loader `0.1.7`，未附任何 Loader。优先复测多次进出设定菜单。
- **D2-10 四项复测包**（Z6III C2.01，ZIP SHA-256 前 12 位 `48a01660efee`）沿用已能启动的 Loader `0.1.7`，包内不含 Loader。采用基于 `0.5.2-beta.3` 的修复版 Port `6ee7f7e5`，和 D2-09 的旧底座不同。扩展入口、中文字体和格式化保护开启，参考线、语言、自定义快门声、视频方向四项默认关闭。保留旧包，在无素材的测试卡上整套使用新目录，不混用旧配置。待真机复测冷启动、进出设定菜单、开关互不干扰、重启保留和各原厂入口。
- **D2-09 原底座全关对照包**只把 D2-08 的 `BOOT.BIN` 换回第三轮原包的 Core 和 Port（`0.5.1` 分支历史提交 `f1e9d80c`，内置版本 `v0.5.0-beta.1`，350 条路由）。其余 11 个文件逐字节不变，包括 28 项的 `BOOTPKG.BIN` 和全关 `GATE.CFG`。仅用于复测开机和设定菜单，勿打开功能或恢复默认设置。使用另一张能正常识别、无素材的测试卡，整目录复制。**安全格式化关闭，禁止在机内格式化。**
- **D2-08 全关诊断包**沿用 D2-07 的两个启动文件和全部资源，只新增一份全关的 `GATE.CFG`。已收到整目录替换后开机仍无响应及卡识别异常的反馈，缺少故障当次日志，暂缓 D2-07 和 D2-08 扩大内测。停止使用异常卡，保留原始数据。
- **D2-07 定向复测包**在 D2-06 的基础上只打入 28 项。去掉 `raw_precapture`、`video_color_lut`、`vidrate` 和 9 个视频 LUT 示例，因而没有 H.265 降码率和 ProRes 422 扩展档位。保留照片风格、N-Log 降噪、N-RAW 画质和 Open Gate。仅调整此包内容，仓库默认清单不变。两个启动文件按同版配套使用，D2-06 留作回退。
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
| `ai_model_switch` | `aimodels` | `0.1.2` | `focus` | 第三轮修复待真机复测 | 读取失败与恢复原厂失败分开提示，恢复结果不确定时不勾选旧模型。已核对 V10 本地构建的五个模型、版本和 CRC，补齐资源可重选。权重不进仓库，待实测安装、合焦和恢复。 |
| `battery_guard` | `batguard` | `0.1.0` | `system` | `dev` 第三轮内测 | 常规回归：低电量暂停写入保护 |
| `blacklevel` | `blklvl` | `0.1.1` | `photo` | `dev` 第三轮内测 | 重点复测：照片门控已归入照片分组 |
| `burst_c40` | `burstc40` | `0.2.0` | `photo` | 暂停占位（未入包） | 暂未打入第三轮组合包，`extensions_switch` 临时豁免 |
| `cfgmenu` | `cfgmenu` | `0.1.0` | `system` | `dev` 第三轮内测 | 常规回归：扩展配置菜单开关记忆。D2-08、D2-09 均保留底座入口，扩展状态为已关闭，插件目录未加载。D2-11 在扩展入口刚显示时限制原厂文字查询范围，插件未改。 |
| `compose` | `compose` | `0.1.0` | `assist` | `dev` 第三轮内测 | 常规回归：多画幅构图框线与竖拍切换 |
| `debug_bridge` | `dbgbrdg` | `0.3.3` | `tools` | 第三轮修复待真机复测 | 写入子目录前自动逐级调用 `FS_MKDIR` 创建缺失父目录；已修 FS_LIST 子目录溢出/长度限制、目录 FS_STAT 误报不存在；配合 0.5.1 底座测 op 38 截图、原厂入队 ui_key、GATE 持久化（真机待新包验收）。D2-08、D2-09 关闭 USB 调试和开发者模式，通过读卡器保留启动日志 |
| `desqueeze` | `desq` | `0.1.1` | `display` | 第三轮修复待真机复测 | 修复机内回放仍为 16:9（Port 后屏回放框按比例收缩）；关机回「关」为倍率仅存 RAM 的设计行为；离线对照 1.33×、1.5×、2× 均居中，关闭恢复原框。待真机复测回放画幅 |
| `facereg` | `facereg` | `0.4.2` | `focus` | 第三轮修复待真机复测 | 侦测状态读取失败时清除上次判断，避免误报关闭。登记超时原因缩短至原生状态栏宽度。合成数据验证冻结、短暂丢失和恢复，不改变识别阈值。待实测登记与优先对焦。 |
| `fn3` | `fn3` | `0.1.1` | `assist` | 第三轮修复待真机复测 | 明确未在 f2/f3/g2 确认分配前 Fn1+Fn2 走原厂功能；修复菜单 `GATE_SET` 路径改运行态未同步 `next_mask`/`dirty` 导致关机重启开关回退（Port 侧）；宿主复测 11 个配置选项和双键触发。待真机验证组合键映射与冷热启动保持 |
| `grid_unlock` | `gridunlk` | `0.1.1` | `assist` | `main` 存量已验收，配套 Port 待复测 | Port `fa1bfbd8` 分别保留 d16、g17 未完成的刷新。画面不可见或原厂暂拒时等待重试。D2-13 已验证保存后冷启恢复开关。机身开启参考线，复测首次取景无需切换 LCD / EVF 即可从 16:9 恢复 4:3。 |
| `guide` | `guide` | `0.2.2` | `assist` | `dev` 第三轮内测 | 常规回归：手持稳定辅助常亮与方向提示 |
| `gyro_sidecar` | `gyroside` | `0.2.1` | `video` | `dev` 第三轮内测 | 常规回归：录像同步导出陀螺仪动作数据 |
| `hlrange` | `hlrange` | `0.2.0` | `photo` | `dev` 第三轮内测 | 常规回归：高光重点测光扩展范围 |
| `lang_switch` | `langsw` | `0.1.2` | `system` | **`main` 已验收** | `main` 存量 `v1`，`dev` 已升 `0.1.2`；待后续独立验收 PR。D2-13 模拟重启后仍解锁，待真机复测连续开启六项后的语言列表和重启恢复。 |
| `nlog_nr` | `nlog_nr` | `0.1.0` | `video` | `dev` 第三轮内测 | 常规回归：N-Log 高感降噪独立调节 |
| `nraw_tier` | `nrawtier` | `0.3.0` | `video` | `dev` 第三轮内测 | 重点复测：忙状态轮询下保留最新原厂档位 |
| `opengate` | `opengate` | `0.2.1` | `video` | 第三轮修复待真机复测 | 修复拆分文件时 N-RAW IFD `count` le32 解析与首 box 覆盖回退、hook 漏掉 `>0x400` 头、`installed` 门误拒 3:2、latch 刷新点单一、`word[5]` 串味，移除乱注册的 menu3 PAGE_HOOK/IMENU_BIND；Port 侧同步修复；待真机复测 4K/6K OG 监看、回放比例与 6K Basic/Fine 切换稳定性 |
| `photo_enhance` | `photenh` | `0.1.0` | `photo` | `dev` 第三轮内测 | 常规回归：延时曝光平滑与长曝降噪计时 |
| `photo_look` | `photlook` | `0.1.3` | `photo` | 第三轮修复待真机复测 | 黑白全幅读写 252 次。在取得照片或首读时收到 STOP，未开始写回就原样交还。正常关机时已写回的照片继续处理至交还或租约到期。待真机核对耗时和保存完整性，超时、故障或断电仍可能局部写入。 [cc6ddb3: bounded retries now cover FX_BUSY, FX_TIMEOUT, and FX_INTERRUPTED before clearing menu handles and Port bindings; host regression added.] |
| `photo_tools` | `phottool` | 0.1.6 | photo | Port 侧已修复，待真机复测 | STOP 注销 v3 裁切绑定和 v2 原厂菜单行遇到 FX_BUSY 时保留句柄并重试。新代际挂载清理残留 ROUTEB_CONFIG，撤销动作 12 允许直接取消画幅。宿主测试 4/4，模块契约 122/122，未替代真机验收。针对 Feishu 的 SDR HEIF 回放反馈，Port 本地分支新增每次曝光独立请求绑定、重试时新鲜转换/容器结果校验和完整 DCF 键分类，提交为 ba601246、0a69c80f、10c5dda3。插件 ABI 与现行 Port 头文件一致。当前未发布包，仍需真机拍摄后机内回放复测。 |
| `pixel_shift` | `pixshift` | 0.1.4 | photo | 已合入当前集成分支，待真机复测 | 关闭、STOP 和故障回退先完成 CANCEL 再释放 binding，取消失败重试。新增源文件范围、帧索引、窗口算术和分带状态校验，在 Port 分带 I/O 前 fail-closed。未取得 Port 日志或真机现场，不能把重启归因于插件。当前环境缺 C 编译器和 SDK，新增宿主 C 用例未运行。 [Feishu reproduced a crash and reboot after Compose without an output photo. Port logs and the camera scene are missing, so the root cause remains unconfirmed.] |
| `r3d_ne` | `r3d_ne` | `0.1.1` | `video` | 第三轮修复待真机复测 | 先处理原厂选项事件再同步确认值，刷新父页标识和取景器图标，切回或关闭恢复原厂。复测菜单确认、取消和 62 组关闭与重开时序。仅调整 R3D 专属显示，LCD / EVF 与返回时机待真机复测。 |
| `raw_precapture` | `rawprec` | `0.1.1` | `photo` | 第三轮修复待真机复测 | 移除全局 HSFC(0x403bdd94) 与 0x2403/tier 劫持，收敛到 mark/keep/restore/fill 4 个挂点；修复 strip 缓冲池 pin 提前清零且无法归还导致的池泄漏死机与空描述符 0×0 NEF；非标准 strip 尺寸 fail-closed 拒预拍，C120 与 rXXX 真机计数待复测 |
| `recfx` | `recfx` | `0.3.0` | `audio` | `dev` 第三轮内测 | 常规回归：录音通道、滤波与增益 |
| `safe_format` | `safefmt` | `0.1.0` | `system` | 第三轮 Port 修复待真机复测 | 插件未改；Port 修复拦截清理后未重挂卷即返回成功、保护窗口状态设反及 SETTLE 非 READY 即误判丢卡触发 `loader_drain` 卸载扩展菜单的问题，收紧 fail-closed 挂载/关闭判据；高风险，测前必备份素材。D2-08、D2-09 均为 OFF，D2-09 回退后不含新版 Port 修复。仅核对开关状态，不执行格式化 |
| `shutter` | `shutter` | 0.3.3 | `audio` | `main` 存量已验收，新版待真机复测 | 反选原厂声音后立即关闭也保存。重开时重新扫描，按文件名恢复，缺失或损坏回退机身原声。D2-10 起沿原厂页在 Type E 后追加 WAV，优先 `SHUTSND`，兼容旧目录。新增过滤点开头临时文件，仅保留大小写不敏感的 WAV 普通文件。D2-13 模拟选择示例后成功提交 218880 字节 PCM。待实测试听、拍摄与重启。 [cc6ddb3: a failed reopen scan now preserves the old WAV list and selection instead of being cleared by the caller.] |
| `theme` | `theme` | `0.5.1` | `display` | 第三轮修复待真机复测 | 校正扩展开关路径说明为「设定 › 扩展功能 › 系统设置 › 显示风格」与日志版本串；`zh_font failed -6` 由 Port 字体块分配前回收未 pin 闲置块修复；需完整复制 THEMES/ 与 FONTS/ 后真机复测 |
| `video_color_lut` | `videocol` | `0.1.3` | `video` | 第三轮修复待真机复测 | 统一 `plugin.json` 扩展开关标题为「视频色彩 LUT」；`menu3` 注册及事件处理后先排空 `POLL_EVENT` 再发 `SET_VALUE`，防止覆盖待消费的 S-Log3/Log3G10 选择；配合底座 `0x116`/`0x117` 脏刷新与幽灵选项清理，待真机复测; STOP/detach cleanup now unregisters menu3/menu2 handles and completes FX_LIFE_FINISH; host regression added, hardware pending |
| `vidrate` | `vidrate` | `0.1.2` | `video` | 第三轮 Port 修复待真机复测 | 配套 Port `v0.5.2-beta.2` 修复 `0x80001008` 子页误判与 `0x117` H.265 码率显隐/弹窗（宿主机测试通过，待真机复测）；常规回归：H.265 目标码率与 ProRes 422 档位 |
| `vorient` | `vorient` | `0.1.1` | `video` | `main` 存量已验收，新版待真机复测 | D2-10 总开关默认关闭，首次启用且无方向配置时自动识别。保留已保存的关闭选项，读取异常保持关闭。D2-13 模拟首次启用及冷启均为自动。待对照新录竖拍原片和代理文件的方向标记及电脑播放。 |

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
| 2026-12-31 | integration/round3-debug2-20261229 (SDR HEIF follow-up) | [feedback] 对照 Feishu 的 SDR HEIF 不能回放反馈，确认插件侧没有编码、封装或回放实现，根因在 Port 的曝光请求所有权与 DCF 分类链。Port 当前修复提交为 ba601246、0a69c80f、10c5dda3，公开仓卫生检查通过。宿主针对性测试因本机缺少 C 编译器和 C2.01 原厂镜像而跳过，未做真机验收。无包发布。 |
| 2026-12-31 | integration/round3-debug2-20261229 (Feishu development-group feedback review) | Source messages om_x100b7c7522538ca4b1f7c7b40022417, om_x100b7c75d409c0a4b2eb4e083a51374, om_x100b7c75e410a8a4b1f82641cde4a64, and om_x100b7c6a2e77b8acddb926e7a172a0f. Commit cc6ddb3 fixes shutter-choice retention after reopen and photo_look menu-detach retry. Pixel shift now fails closed before Port I/O. The SDR HEIF replay failure still lacks Port and hardware evidence. The .zplugin root-directory report belongs to M6GA-Installer. No package release, push, or hardware acceptance. |
| 2026-12-30 | integration/round3-debug2-20261229（PR #72 / #73） | 合入 photo_tools v0.1.6 与 pixel_shift v0.1.3。前者覆盖 FX_BUSY 注销重试并通过 4/4 宿主测试和 122/122 模块契约，后者覆盖取消先于 binding close、失败重试和分带 fail-closed，并在 SDK 环境下通过 7/7 宿主测试。未发布 alpha，未做真机验收。 |
| 2026-12-30 | integration/round3-debug2-20261229 (development feedback audit) | [feedback] Audited debug_bridge and ai_model_switch with no new code defect. Added video_color_lut STOP/detach cleanup for menu3/menu2 unregister and FX_LIFE_FINISH, with host tests and public-export sanitization passing. No package release or hardware acceptance. |
| 2026-12-30 | integration/round3-debug2-20261229 (development feedback fixes) | [feedback] Pixel shift now validates source range, frame index, window arithmetic and band state before Port I/O, then fails closed. Photo tools clears stale crop state on generation restart and accepts direct crop revoke. Shutter filters hidden temporary entries and keeps only regular case-insensitive WAV files. Commits are 8829739, a461a0d and 381b2a0. No package release or hardware acceptance. |
| 2026-12-30 | `integration/round3-debug2-20261229`（D2-13 补测） | #8 在像素位移已加载的状态下，逐个关闭再开启其余五项。10 次受控点击后，开关值均符合预期，像素位移空闲后回到按需状态。连同交付前 8 组，共验证 9 组 QEMU 场景，未修改交付文件。 |
| 2026-12-30 | `integration/round3-debug2-20261229`（D2-13） | 已交付六项复测包并回下载核对 SHA-256。8 组 QEMU 通过，覆盖有无 USB 供电检测信号的设定页往返、正反序启用、12 次关开、按需进入润饰、保存后冷启、FAT32 和 exFAT。开关和润饰入口采用受控调用，未验收真机。Port 全量 CI 的失败项均可在 0.5.1 基线中找到。 |
| 2026-12-30 | `integration/round3-debug2-20261229`（人脸登记） | #28 修正侦测状态查询失败后旧提示残留和超时原因截断。合成夹具恢复取景后可继续登记，未复现持续无法登记的现场现象。D2-12 仅内部验证了六项开关、菜单进出、重载和重启恢复。 |
| 2026-12-30 | `integration/round3-debug2-20261229`（声音与对焦） | #25 更新自定义快门声到 0.3.3，覆盖缺失、恢复、移除、损坏和原声反选。#27 更新 AI 对焦模型到 0.1.2，区分读取、加载及恢复失败。#13、#16、#22 已有修复通过离线复测。仓库 160 项含补跑的真实 Port 主题索引均通过。未验收机身播放、合焦或实际画面。 |
| 2026-12-30 | `integration/round3-debug2-20261229`（照片与参考线） | #6 修复写回前收到 STOP 仍开始修改照片的问题。#7 清除重启插件前的菜单选择和宽幅状态。#8 原有入口回归通过。#23 修复首次取景隐藏或原厂暂拒时丢失刷新。三个照片插件 15 项宿主测试及 Port 11 项定向测试通过，含 AArch64 参考线用例。待真机复测。 |
| 2026-12-30 | `integration/round3-debug2-20261229`（D2-11） | 修复设定页挂接期间的文字回退问题。宿主覆盖 29 个语言槽，AArch64 入口回归通过。QEMU 用 Loader 0.1.7 验证设定页往返、四项正反序启用和保存配置后冷启恢复。0.1.8 的启动时序对照未复现真机死机，独立 Loader 修复 `eff7dc3` 仅处理交接时 A 槽失效，未包含在测试包内。 |
| 2026-12-30 | `integration/round3-debug2-20261229`（D2-10） | 四项复测包已交付。修正首次方向选择、快门声挂接和开关延迟回写。插件及底座 21 项定向宿主测试通过。Loader 0.1.7 搭配原包在 QEMU 中通过有无 USB 信号的设定菜单导航，另用模拟点击正序、倒序开启四项并核对保存值。内部 28 项对照由 22 项活动恢复为 24 项，余下两项由底座管理、两项按需启动。未确认 Loader 0.1.8 的真机死机原因，未作稳定发布。 |
| 2026-12-29 | `integration/round3-debug2-20261229`（D2-09） | D2-08 仍有开机死机反馈。改用第三轮原始组合启动文件，重编核验 Port 一致，以旧服务清单重打 28 项插件包也一致。QEMU 照片模式下 USB 供电检测信号关闭和开启各冷启一次，均零活动插件，设定首行文字正常，上下可移动。未模拟真实电脑会话，待真机复测，尚不能归因于单一组件。 |
| 2026-12-29 | `integration/round3-debug2-20261229`（D2-08） | D2-07 的 28 项启动包和资源保持不变，增加全关配置。QEMU 照片模式在 USB 供电检测信号关闭和开启两种条件下，总开关、自动加载和字体均关闭，零活动插件，首行正常且光标可移动。未模拟真实电脑会话，未真机验收。 |
| 2026-12-29 | `integration/round3-debug2-20261229`（D2-07 现场反馈） | 收到未接电脑时开机进入设定菜单无响应、首行文字空白的反馈。启动日志显示 24 项活动，没有记录到菜单卡住时的调用栈。QEMU 默认配置和全开配置均可显示首行并移动光标。原因未明，保留原包对照。 |
| 2026-12-29 | `integration/round3-debug2-20261229`（D2-07 补测） | #25、#27 配套安装器 `f915c24` 通过 69 项定向宿主测试与 12 项界面测试。调试桥单独模拟分块写入本包 WAV 和 5 个模型，回读一致。视频模式下本包默认配置、全开配置与原厂对照均在模拟器未实现的同一外设写入处停止，均未计通过。实机 USB 和视频待验。 |
| 2026-12-29 | `integration/round3-debug2-20261229`（D2-07） | 按本轮要求重建 28 项启动包和菜单缓存，剔除 #9、#10、#15 及对应视频 LUT 示例。QEMU 照片模式 4 组自然冷启通过，默认 0、全开 24 个活动模块。受控调用覆盖顺序、逆序开关与按需进入润饰，全开时第 25 个模块启动。保留 D2-06。未发布，未真机验收。 |
| 2026-12-29 | `integration/round3-debug2-20261229`（D2-06） | #3 合入 Port `a5e7a0a9`，卸载时撤销分类行绑定，阻止刷新前旧行切换新占用者。#35 在 `e1d898e1` 加入热恢复回归测试，原厂与配套模拟器都停在同一关机回调，尚未定位 U1 延迟恢复，未修改预设或快门。Port `ff76e98d` 只修正 Windows 测试编译。 |
| 2026-12-29 | `integration/round3-debug2-20261229`（D2-03 至 D2-05） | #3、#8、#25 配套 Port `e5c0654d`、`70ce8229`。按需加载支持内存不足后重试，首次手动启用共享已有分配预算，快门声音频优先保留连续空间。未放宽合成的内存门槛。31 项包全开时仍可能需先关闭占用较大的插件。 |
| 2026-12-29 | `integration/round3-debug2-20261229`（本地 D2-02） | 第三轮 #3 / #25 合入 `shutter` 0.3.2 和 Port `e0b71a8f`、`835f2081`。修复 FAT32 长目录打不开及音频分配失败，更新打包与转换工具。QEMU 照片模式冷启 31 项、27 个活动模块，未选样例时发现 1 个 WAV，已选时成功提交 218880 字节。视频模式遇到模拟器未实现的外设写入，未计通过。真机仍待复测。 |
| 2026-12-29 | `integration/round3-debug2-20261229`（本地） | 第三轮 #25 / #27 合入 `shutter` 0.3.1，配套安装器 `9c70a01` 在提交启动包前校验并传输所选资源。单装 WAV 清单、插件编译、模拟安装及失败回滚通过。模型权重不进公开仓，USB 实机传输待验收。 |
| 2026-12-29 | `integration/round3-debug2-20261229`（本地） | 第三轮 #6 / #23 合入 `photo_look` 0.1.2 和 Port `7d1c7943`、`7dca47c2`。在宿主复现租约丢失导致部分黑白，覆盖写前停机、写中完成、超时退出和首次取景刷新。机身耗时和关机保存完整性均待验收。 |
| 2026-12-29 | `integration/round3-debug2-20261229`（本地） | 第三轮 #13 合入 `r3d_ne` 0.1.1，配套 Port `8c5c8e18`。原厂影像区域、回放润饰页、菜单和 R3D 显示合并后 20 项宿主及离线用例通过，未验收真机。 |
| 2026-12-29 | `integration/round3-debug2-20261229`（本地） | 第三轮 #7 / #8 合入 `photo_tools` 0.1.4 和 `pixel_shift` 0.1.2，配套 Port `7dec083b`。同时纳入等序开关按目录顺序显示、加载内存重试保留实际读包错误。已过宿主定向验证，待配套整包真机复测。 |
| 2026-12-29 | `dev`（文档完善） | 新增端到端 [DEVELOPMENT_GUIDE.md](DEVELOPMENT_GUIDE.md)（三仓架构、EL0 编码/停机/内存/菜单规范、现行服务全景与 Port 跨仓协同 7 步 SOP），并在 `README.md`、`AGENTS.md`、`CONTRIBUTING.md` 挂链且对齐 `M6GA-Fenestra v0.5.2-beta.3` 基线；配套 `M6GA-Fenestra` 同步新增 `docs/PLUGIN-PORT-COLLABORATION.md`。 |
| 2026-12-29 | `dev` | 修复第三轮日志与截图反馈并配套发布 `M6GA-Fenestra v0.5.2-beta.3`：`ai_model_switch` 补齐 `FX_EVENT_STOP` 停机清理与 `FX_LIFE_FINISH` 防热启 `FX_STALE`，加载失败时第 0 项显示「原厂模型(加载失败)」；`video_color_lut` 增加 `m3_events_drained` 确保 `menu3` 先排空 `POLL_EVENT` 再执行 `SET_VALUE`；`debug_bridge` 写入子目录前自动逐级调用 `FS_MKDIR` 创建缺失父目录；配套底座修复多插件 `FX_BUDGET` 预载释放重试、`nlog_nr.level` 泄露进 `0x117`、`0x116`/`0x117` 色调回显与幽灵选项、`CONTROL_LIST` 标题回显、字体发布顺序及缺字「探→查」。宿主机测试与编译通过，待真机验收。 |
| 2026-12-28 | `dev` | 统一 `video_color_lut` `plugin.json` 扩展菜单开关标题/帮助文案与运行态 `videocol.gate`（「视频色彩 LUT」/「Video Color LUT」），消除开关后名称跳变；同步配套底座基线至 `M6GA-Fenestra` `v0.5.2-beta.2`（修复 `0x80001008` 原生列表子页误判、`0x117` `vidrate` H.265 码率行显隐/弹窗及 `0x10a` 行 `0x31b8` `r3d_ne` 图标型值控件 Badge 显示与还原）。宿主机测试通过，待真机复测。 |
| 2026-12-28 | `integration/round3-bugs-20261228`（本地，未 push） | 第三轮内测飞书与内测群反馈集中修复（仅宿主机测试/静态与反汇编证据，未真机验收）：升级 `desqueeze` v0.1.1（回放画幅 Port 框高修复）、`opengate` v0.2.1（N-RAW 头解析/覆盖回归、hook 长度与 3:2 门控、latch/word[5]、移除乱注册 menu3 事件）、`facereg` v0.4.1（DSID 读取+提示去抖，配 Port AF 环索引修复）、`pixel_shift` v0.1.1（STOP 无条件取消/结束扫描，配 Port 句柄关闭修复与列表页 Back/句柄保留）、`raw_precapture` v0.1.1（去全局 HSFC 劫持、修 strip 池泄漏与 0×0 NEF）、`fn3` v0.1.1（分配提示与菜单 `GATE_SET` 持久化修复）、`theme` v0.5.1（路径说明；Port 字体块回收修 `-6`），Port 另修通用 LIST 选中勾选/黄框与格卡保护重挂/挂载窗口误判丢卡（`safe_format` 插件代码未改）。另将 `photo_tools` 升至 v0.1.3：Port 菜单开关对 bit 24 同步 `enabled_mask` 并在关闭时立即 `sdr_revoke`/`pt_i_revoke_wide` 撤销宽幅裁切，LV 路由补齐 `+0x14/+0x16` 居中偏移。 |
| 2026-12-28 | `main` / `dev` | 收敛远端为双常驻分支（清理 78 条历史分支，归档 `archive/dev-dehaze-20261221`）；合入双通道 `m6ga.release/v2` Schema、`release-plugin.yml` / `release-bundle.yml`；建立本文档并登记第三轮内测 32 插件基线。 |
| 2026-12-28 | `main` / `dev` | 新增独立发布操作手册 [RELEASE_GUIDE.md](RELEASE_GUIDE.md) 并从 `AGENTS.md`/`CONTRIBUTING.md`/`README.md` 挂链；修复 `release-bundle.yml`（YAML `!inputs.dry_run` 解析失败、移除覆盖单插件链接的循环并补 `dry_run` 校验）、`release-plugin.yml`（`notes.md` 移出附件目录、稳定回填 beta 版本保护）与 `tests/test_oneshot_audit.py`（`main` 存量 `v1` 插件版本门控兼容）。 |
| 2026-12-28 | `dev` | `debug_bridge` v0.3.3：修复 `FS_LIST` 子目录缓冲 16B 越界与长度限制、超长拼接路径截断、子目录 `FS_STAT` 误报 `exists=0`；明确 Thin Port `status.modules.active` 口径。配套 Port `0.5.1` 修复原厂按键入队（`0x403f903c` + `GuiWcEv2` bit1）、`GATE_SET` catalog 持久化与并发重试、op 38 全菜单页截图；Host 同步修复 `ui_tap` 打包/长度与超时恢复。仅宿主机测试通过，待新包真机验收。 |
