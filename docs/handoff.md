# M6GA-Plugins 协同交接指南（第三轮内测）

> **强制同步规则**：本文档是 `M6GA-Plugins` 第三轮内测与多人 / 多 Agent 协作的**唯一实时交接账本**。任何涉及插件修复、版本升级、真机验收状态变更、仓库结构调整或发版的操作，**必须同步更新本文档**（见 [AGENTS.md](../AGENTS.md) §1.5）。

---

## 1. 文档定位与 PR 同步边界

1. **接手先读本文**：新贡献者或 AI Agent 启动任务前，先阅读 [AGENTS.md](../AGENTS.md) 与本文档，以确认当前分支、底座基线、插件状态、待修重点与发版规则，避免基于过期分支重复劳动。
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
| `M6GA-Fenestra` | `0.5.1`（Port `v0.5.0-beta.1`，Core ABI 3） | 底座 SDK 与 C2.01 Port（FPB1 单文件组合包 + `FXBPKG02` 分级按需启动包，不含彩蛋；第三轮实机调试依赖其 USB 截图采集与远程菜单按键原生掩码修复） |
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
- **严禁内容**：默认不合入、不打包任何彩蛋提交。
- **本轮重点关注与待修/复测清单**：
  1. **`debug_bridge` v0.3.3**：配合 `M6GA-Fenestra` 的 USB 截图采集与远程菜单按键原生入队修复，重点验证 op 38 后屏截图代理、40 字节 `UI_STATE`、远程按键、GATE 持久化与 `FS_LIST` 子目录。
  2. **`ai_model_switch` v0.1.1**：验证 V10 五模型（含 `BIRDFIND.BIN` 鸟类识别）在原厂 AF 列表中的切换与回滚稳定性。
  3. **`video_color_lut` v0.1.3**：复测 View Assist 缓存刷新、离线双平面 10-bit 四面体 LUT、NV12 预览帧与 BE10 4:2:2 色度渲染，以及选项是否闪回。
  4. **`theme` v0.5.0**：验证目录式主题加载、双语菜单文案协同与颜色动效。
  5. **重点复测组**：`r3d_ne`、`nraw_tier`、`blacklevel`（忙轮询与确认持久化）、`photo_look`（开关持久化）、`photo_tools`（框线清理）、`pixel_shift`（润饰入口合成 DNG）、`raw_precapture`（C120 与缓存计数）、`opengate`、`facereg`、`safe_format`（**高风险**：测试前务必备份卡内素材）。
- **已知底座约束**：在 `FXBPKG02`（静态分级启动包）模式下，Port 从 `BOOTPKG.BIN` 加载模块映射，不会自动用同名散装 `.wlm` 覆盖包内模块；涉及单插件热更联调时请确认所用底座加载模式并重打包 `BOOTPKG.BIN`。

---

## 5. 全部 32 个插件实时状态台账

> 每次改动插件、收到实测结论或完成发版时，请直接更新本表对应行。

| 插件 ID | 短名 | 版本 | 分类 | 当前状态 | 第三轮关注点 / 备注 |
|---|---|---|---|---|---|
| `af_overlay` | `afoverly` | `0.2.0` | `focus` | `dev` 第三轮内测 | 常规回归：单点 AF 主体框叠加 |
| `ai_model_switch` | `aimodels` | `0.1.1` | `focus` | `dev` 第三轮内测 | 重点测试：V10 五模型与鸟类识别切换 |
| `battery_guard` | `batguard` | `0.1.0` | `system` | `dev` 第三轮内测 | 常规回归：低电量暂停写入保护 |
| `blacklevel` | `blklvl` | `0.1.1` | `photo` | `dev` 第三轮内测 | 重点复测：照片门控已归入照片分组 |
| `burst_c40` | `burstc40` | `0.2.0` | `photo` | 暂停占位（未入包） | 暂未打入第三轮组合包，`extensions_switch` 临时豁免 |
| `cfgmenu` | `cfgmenu` | `0.1.0` | `system` | `dev` 第三轮内测 | 常规回归：扩展配置菜单开关记忆 |
| `compose` | `compose` | `0.1.0` | `assist` | `dev` 第三轮内测 | 常规回归：多画幅构图框线与竖拍切换 |
| `debug_bridge` | `dbgbrdg` | `0.3.3` | `tools` | `dev` 第三轮内测 | 修复 FS_LIST 子目录溢出/长度限制、目录 FS_STAT 误报不存在；配合 0.5.1 底座测 op 38 截图、原厂入队 ui_key、GATE 持久化（真机待新包验收） |
| `desqueeze` | `desq` | `0.1.0` | `display` | `dev` 第三轮内测 | 常规回归：后屏变形镜头反挤压监看 |
| `facereg` | `facereg` | `0.4.0` | `focus` | `dev` 第三轮内测 | 重点复测：人脸登记与优先对焦稳定性 |
| `fn3` | `fn3` | `0.1.0` | `assist` | `dev` 第三轮内测 | 常规回归：Fn1+Fn2 组合按键原厂菜单入口 |
| `grid_unlock` | `gridunlk` | `0.1.1` | `assist` | **`main` 已验收** | `main` 存量 `v1`，`dev` 已升 `0.1.1`；待后续独立验收 PR |
| `guide` | `guide` | `0.2.2` | `assist` | `dev` 第三轮内测 | 常规回归：手持稳定辅助常亮与方向提示 |
| `gyro_sidecar` | `gyroside` | `0.2.1` | `video` | `dev` 第三轮内测 | 常规回归：录像同步导出陀螺仪动作数据 |
| `hlrange` | `hlrange` | `0.2.0` | `photo` | `dev` 第三轮内测 | 常规回归：高光重点测光扩展范围 |
| `lang_switch` | `langsw` | `0.1.2` | `system` | **`main` 已验收** | `main` 存量 `v1`，`dev` 已升 `0.1.2`；待后续独立验收 PR |
| `nlog_nr` | `nlog_nr` | `0.1.0` | `video` | `dev` 第三轮内测 | 常规回归：N-Log 高感降噪独立调节 |
| `nraw_tier` | `nrawtier` | `0.3.0` | `video` | `dev` 第三轮内测 | 重点复测：忙状态轮询下保留最新原厂档位 |
| `opengate` | `opengate` | `0.2.0` | `video` | `dev` 第三轮内测 | 重点复测：N-RAW 6K/4K 3:2 开放式画幅 |
| `photo_enhance` | `photenh` | `0.1.0` | `photo` | `dev` 第三轮内测 | 常规回归：延时曝光平滑与长曝降噪计时 |
| `photo_look` | `photlook` | `0.1.1` | `photo` | `dev` 第三轮内测 | 重点复测：风格开关持久化与 LUT/柔焦 |
| `photo_tools` | `phottool` | `0.1.2` | `photo` | `dev` 第三轮内测 | 重点复测：画幅裁剪框线清理与格式扩展 |
| `pixel_shift` | `pixshift` | `0.1.0` | `photo` | `dev` 第三轮内测 | 重点复测：润饰菜单合成线性 DNG |
| `r3d_ne` | `r3d_ne` | `0.1.0` | `video` | `dev` 第三轮内测 | 重点复测：仅持久化已确认 RAW 选择与重试 |
| `raw_precapture` | `rawprec` | `0.1.0` | `photo` | `dev` 第三轮内测 | 重点复测：C120 与缓存计数 |
| `recfx` | `recfx` | `0.3.0` | `audio` | `dev` 第三轮内测 | 常规回归：录音通道、滤波与增益 |
| `safe_format` | `safefmt` | `0.1.0` | `system` | `dev` 第三轮内测 | 高风险复测：格卡前必备份素材 |
| `shutter` | `shutter` | `0.3.0` | `audio` | **`main` 已验收** | 原厂声音菜单追加自定义 WAV（`main` 存量 `v1`） |
| `theme` | `theme` | `0.5.0` | `display` | `dev` 第三轮内测 | 重点测试：目录主题加载、文案协同与动效 |
| `video_color_lut` | `videocol` | `0.1.3` | `video` | `dev` 第三轮内测 | 重点测试：离线双平面 10-bit LUT / NV12 / 4:2:2 |
| `vidrate` | `vidrate` | `0.1.2` | `video` | `dev` 第三轮内测 | 常规回归：H.265 目标码率与 ProRes 422 档位 |
| `vorient` | `vorient` | `0.1.0` | `video` | **`main` 已验收** | 视频方向标记（`main` 存量 `v1`） |

---

## 6. AI Agent 自动化协同清单

### 接手任务前（必做）
1. 依次阅读 [AGENTS.md](../AGENTS.md) → 本文档 → 目标插件 `plugins/<id>/{plugin.json,README.md,Makefile,src/}`。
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
| 2026-12-28 | `main` / `dev` | 收敛远端为双常驻分支（清理 78 条历史分支，归档 `archive/dev-dehaze-20261221`）；合入双通道 `m6ga.release/v2` Schema、`release-plugin.yml` / `release-bundle.yml`；建立本文档并登记第三轮内测 32 插件基线。 |
| 2026-12-28 | `main` / `dev` | 新增独立发布操作手册 [RELEASE_GUIDE.md](RELEASE_GUIDE.md) 并从 `AGENTS.md`/`CONTRIBUTING.md`/`README.md` 挂链；修复 `release-bundle.yml`（YAML `!inputs.dry_run` 解析失败、移除覆盖单插件链接的循环并补 `dry_run` 校验）、`release-plugin.yml`（`notes.md` 移出附件目录、稳定回填 beta 版本保护）与 `tests/test_oneshot_audit.py`（`main` 存量 `v1` 插件版本门控兼容）。 |
| 2026-12-28 | `dev` | `debug_bridge` v0.3.3：修复 `FS_LIST` 子目录缓冲 16B 越界与长度限制、超长拼接路径截断、子目录 `FS_STAT` 误报 `exists=0`；明确 Thin Port `status.modules.active` 口径。配套 Port `0.5.1` 修复原厂按键入队（`0x403f903c` + `GuiWcEv2` bit1）、`GATE_SET` catalog 持久化与并发重试、op 38 全菜单页截图；Host 同步修复 `ui_tap` 打包/长度与超时恢复。仅宿主机测试通过，待新包真机验收。 |
