# M6GA-Plugins 仓库规范

适用范围为基于 `M6GA-Fenestra` v0.4.x / v0.5.x（ABI 3，第三轮内测基线 `v0.5.2-beta.3`）的 Nikon Z6III C2.01 Portable（EL0）WLM 插件。

> 核心硬约束与发版红线见 [AGENTS.md](AGENTS.md)，端到端开发与 Port 协同 SOP 见 [完整开发与 Port 协同指南](docs/DEVELOPMENT_GUIDE.md)，第三轮内测实时状态与协同交接见 [docs/handoff.md](docs/handoff.md)（每次更新必同步），发布操作步骤见 [docs/RELEASE_GUIDE.md](docs/RELEASE_GUIDE.md)，下载器接口契约见 [docs/DOWNLOADER_API.md](docs/DOWNLOADER_API.md)。

## 1. 核心原则

1. **`main` 只收已验收插件**：未经独立编译、规范检查与真机验证的插件留在开发分支，不得直接合入 `main`。
2. **一插件一文件夹**：每个插件完全自包含于 `plugins/<id>/`，禁止跨插件引用或依赖开发者本机路径。
3. **单一文档**：每个插件目录内**只维护一个 `README.md`**，必须包含维护者（GitHub `@handle`）、支持环境与依赖、功能与使用、测试记录和更新日志；更新日志是所有发版记录与下载器日志的唯一源头。
4. **仅限 Portable（EL0）**：插件只能通过 SDK 公开接口与 Port 授权的服务工作，禁止写机身闪存/NVM、禁止原生代码注入。
5. **菜单职责边界（零妥协，`AGENTS.md` §0）**：
   - **「扩展功能」菜单（`FX_Z63_MENU_PLACE_CAT_*` / `FXH_PLACE_*`）仅允许放置功能总开关（ON/OFF Toggle）及必要的只读状态提示**，严禁放入任何参数、模式、档位、预设、倍率、音效/WAV 列表等选择内容。
   - **所有选择内容必须挂到对应的 Nikon 原厂菜单槽位**（`FX_Z63_MENU_PLACE_NATIVE_*` 或 Port 原生菜单扩展服务）；若原厂菜单同时存在 `i` 菜单入口，须保持双端行为与状态一致。
   - 若所需原厂槽位或 Port 接口尚未就绪，必须**先向 Port 侧补齐接口**，或在 PR / `README.md` 明确标记为**阻塞待验收（不得直接合入 `main`）**；严禁把选择内容退回「扩展功能」菜单并标记为已完成。
6. **问号 `?` 详情说明通俗易懂（尼康风格）**：每个插件的 `plugin.json`（`menu.help_zh` / `menu.help_en`）以及通过 `z63_menu2_register` 注册的每一行菜单项，**都必须填写 `?` 详情说明**。表述简短直白，避免生僻缩写与内部术语，且 UTF-16 长度控制在 **30 字符以内**。
7. **双常驻分支与双模式发版**：`main` 仅收录已真机验收的稳定版，`dev` 为唯一长期测试集成主干。支持单插件独立发版（`<id>@vX.Y.Z[-beta.N]`）与统一插件合集包发版（`vX.Y.Z[-beta.N]`），统一由固定 `catalog` Release 的 `release.json`（稳定）/ `release-beta.json`（测试）索引提供给安装器。

## 2. 分支与零冲突 PR 规则

- **两条常驻分支**：
  - `main`：稳定主干，仅收已真机验收的 `plugin/<id>` 单目录 PR 和维护者 `infra` 基建 PR，对应 `stable` 通道（`release.json`）。
  - `dev`：唯一长期测试集成主干（当前处于第三轮内测，收录全部 32 个插件），多插件联调、Bug 修复与内测均汇总于此，对应 `beta` 通道（`release-beta.json`，以 `release.json` 为底兜底防遮蔽）。历史临时分支已清理。
- **同步交接文档**：在 `dev` 分支更新插件、测试状态或发版信息时，必须在同一次改动中同步更新 [docs/handoff.md](docs/handoff.md)；面向 `main` 的单目录 PR 严禁附带根目录文档改动，合入后再在 `dev` 或单独 `infra` 提交更新 `docs/handoff.md`。
- **短期分支命名**：从 `main` 或 `dev` 切出，命名为 `plugin/<id>`（首次收录）或 `plugin/<id>/<topic>`（后续更新/修复），合并即删。
- **单目录修改约束**：面向 `main` 的插件 PR **只能改动 `plugins/<id>/` 内部文件**，严禁同时修改其他插件目录或根目录共享文件（`release.json`、`Makefile`、`scripts/`、`CONTRIBUTING.md`、`schemas/` 等）。不同插件的 PR 合并时互相零冲突。
- **自动校验（CI 强制拦截）**：`.github/workflows/plugin-ci.yml` 会在每个针对 `main` 的 PR 上自动执行 `python3 -B scripts/build_plugin.py --check-pr origin/main`（未打 `infra` 标签的 PR 若越界修改，CI 直接失败）；在 `dev` 分支上使用 `--channel beta` 放行预发布版本与待真机验收清单。提交前本地可先运行：
  ```sh
  python3 -B scripts/build_plugin.py --check-pr main
  ```
- **`release.json` 与 `changelogs/` 维护**：禁止在插件 PR 中手改 `release.json` 或提交 `changelogs/*.json`。合入后由 `.github/workflows/release-plugin.yml`（单插件）或 `.github/workflows/release-bundle.yml`（合集包）自动更新固定 `catalog` Release 中的 `release.json` / `release-beta.json`。

## 3. 目录结构

```text
plugins/<id>/
├── plugin.json    # 构建、菜单位置、兼容性与下载器元数据（必填）
├── README.md      # 唯一文档：维护者、依赖、使用、测试记录、更新日志（必填）
├── Makefile       # 插件独立构建/校验/测试入口（推荐）
├── src/           # 源码与入口（必填）
├── include/       # 私有头文件（可选）
├── assets/        # 附带资源（如示例 WAV；须在 plugin.json assets[] 声明）
└── tests/         # 宿主机单元测试（可选）
```

- 插件目录名 `<id>` 必须匹配 `^[a-z0-9][a-z0-9_-]{0,14}$`，避开 Windows 保留名，且与 `plugin.json` 中的 `id` 一致。
- 所有路径必须是相对于插件根目录的规范相对路径，禁止绝对路径和 `..` 越界。
- 构建产物统一输出到仓库根目录的 `build/<id>/`（已在 `.gitignore` 中忽略），不得提交 `.wlm`、`.o`、`.bin`、`.zip` 等二进制文件。

## 4. `plugin.json` 清单规范（推荐 `m6ga.plugin/v2`）

使用 UTF-8 无 BOM 编码。新插件与升级发版必须使用 `"schema": "m6ga.plugin/v2"`（校验器暂时向后兼容存量 `"m6ga.plugin/v1"`）。机器校验 Schema 见 [schemas/plugin.schema.json](schemas/plugin.schema.json)。

### 基础与构建字段（v1 / v2 共用）

| 字段 | 必填 | 规则 |
|---|---|---|
| `schema` | 是 | `"m6ga.plugin/v2"`（存量兼容 `"m6ga.plugin/v1"`） |
| `id` | 是 | 与目录名一致，匹配 `^[a-z0-9][a-z0-9_-]{0,14}$` |
| `card_stem` | ID 超过 8 位时必填 | FAT32 8.3 短名（1..8 位小写字母、数字、`_` 或 `-`），仓库内唯一 |
| `version` | 是 | 正式 SemVer 版本号：`X.Y.Z`（`main` 仅收稳定版，不接受预发布后缀） |
| `kind` / `target` | 是 | 均固定 `"portable"` |
| `maintainers` | 是 | 非空数组，每项为 GitHub `@handle` |
| `entry` | 是 | 唯一主入口源文件（如 `"src/module.c"`） |
| `required` / `optional` | 是 | 能力位掩码十六进制字符串（如 `"0x370000"` / `"0x0"`） |
| `sources` / `includes` | 否 | 附加源文件与头文件搜索目录相对路径数组 |
| `feature_id` | 否 | 稳定功能标识（如 `"org.m6ga.lang_switch"`） |
| `requires` / `provides` / `conflicts` | 否 | 依赖服务、提供服务、互斥插件 ID 数组 |
| `switch` | 否 | 菜单总控开关元数据（`default` 必须为 `false`） |
| `menu` | 否 | `?` 帮助文案（`help_zh` / `help_en`，单行 ≤30 UTF-16 字符） |
| `always_keep` / `simd` | 否 | 布尔值 |
| `optimize` | 否 | `"2"`、`"s"` 或 `"z"` |
| `native_stack_bytes` / `user_stack_bytes` | 否 | 栈字节数，4 KiB 对齐 |
| `period_ms` / `budget_ms` | 否 | 周期（8..5000）与预算（10..2000） |
| `min_port_version` | 否 | 最低兼容 Port 版本（v2 中须与 `compat.min_port_version` 一致） |

### v2 新增下载器与菜单结构字段（`m6ga.plugin/v2` 必填）

| 字段 | 必填 | 规则 |
|---|---|---|
| `name_zh` / `name_en` | 是 | 简洁中英文展示名（`name_zh` ≤24 字符、`name_en` ≤40 字符） |
| `description_zh` / `description_en` | 是 | 下载器列表功能简介（单行） |
| `category` | 是 | `photo` / `video` / `focus` / `display` / `audio` / `system` / `assist` / `tools` |
| `menus.extensions_switch` | 是 | `null` 或 `{ place, path_zh, path_en, control }`；**`control` 仅允许 `"toggle"` 或 `"status"`** |
| `menus.native_menus` | 是 | 数组，每项含 `{ place, path_zh, path_en, i_menu_path_zh, i_menu_path_en, control }`；`place` 严禁以 `cat_` 开头 |
| `compat` | 是 | `{ camera_models[], firmware[], min_port_version, verified_hardware[] }`；`verified_hardware` 必须非空，每条含 `model` / `firmware` / `port_version` / `date` |
| `assets` | 否 | 附带 SD 卡资源数组，每项含 `{ source, card_path, required, description_zh? }` |

完整可复制模板见 [docs/PLUGIN_TEMPLATE.md](docs/PLUGIN_TEMPLATE.md)。

## 5. `README.md` 与 `## 更新日志` 规范

每个 `plugins/<id>/README.md` 必须包含以下五个二级标题：

1. `## 维护者`：列出与 `plugin.json` 中 `maintainers` 完全一致的每一个 `@handle`。
2. `## 支持环境与依赖`：支持的机型、机身固件版本、最低 `M6GA-Fenestra` 版本、依赖的 Port 服务与已知限制。
3. `## 功能与使用`：明确分开写明：
   - **扩展功能菜单开关**（仅 ON/OFF 开关或只读状态）；
   - **原厂菜单路径**（与 `i` 菜单入口）中的全部选择内容；
   - 资源 / 配置路径及停用回滚方式。
4. `## 测试记录`：分别记录宿主机单测与真机实测结果（冷启动、关机唤醒、总开关关闭回滚、卡槽）。
5. `## 更新日志`：**下载器与 Release Notes 唯一源头**，必须遵守以下严格格式：
   - 每个正式版本使用标题 **`### vX.Y.Z (YYYY-MM-DD)`**。
   - 版本必须**严格按 SemVer 倒序排列**且不得重复。
   - 允许顶部保留 `### 未发布`（或 `### Unreleased`）草稿块，解析器会自动跳过。
   - **第一个正式版本标题的版本号必须与 `plugin.json` 的 `version` 完全一致**。
   - 更新要点使用 `- ` 列表，推荐使用前缀标签：`[added]`、`[fixed]`、`[changed]`、`[breaking]`、`[compat]`、`[security]`。

示例：

```markdown
## 更新日志

### v0.3.1 (2026-12-26)

- [fixed] 仅在快门声应用成功后保存选择，失败时回退机身声音。
- [compat] 对齐 M6GA-Fenestra v0.4.0-alpha.4 原厂声音槽位。

### v0.3.0 (2026-12-20)

- [added] 支持在原厂相机声音菜单中列出自定义 WAV。
```

## 6. 发布流程（单插件独立发版 + 统一合集包）

完整操作步骤、工作流参数与 `FXBPKG02` 边界见 [docs/RELEASE_GUIDE.md](docs/RELEASE_GUIDE.md)。

1. **单插件稳定版（`main`）**：合并单目录 PR 进 `main` 后，`.github/workflows/release-plugin.yml` 自动检测变更的 `plugins/<id>/`，编译 `.wlm` 与单插件 zip，创建不可变 Release `<id>@vX.Y.Z`，增量更新 `catalog/release.json`（仅在 `release-beta.json` 未领先时回填）。
2. **单插件测试版（`dev`）**：在 `dev` 分支手动触发 `release-plugin.yml`（选择 `channel=beta`，可选填 `beta_suffix` 如 `beta.1`、`sdk_ref` 与 `dry_run`），创建 Pre-release `<id>@vX.Y.Z-beta.N`，以 `catalog/release.json` 为底增量更新 `catalog/release-beta.json`（保留既有 `bundle` 与其他插件条目）。
3. **统一插件合集包（`main` 或 `dev`）**：手动触发 `.github/workflows/release-bundle.yml`（填写 `tag` 如 `v0.5.0` 或 `v0.5.0-beta.2`、选择 `channel`，以及可选 `plugins`、`exclude_burst_c40`、`min_port_version`、`sdk_ref`、`dry_run`），编译选定插件，通过 `scripts/build_plugin.py --pack-bundle` 生成确定性 `M6GA-Plugins-<tag>.zip` + `SHA256SUMS.txt`，创建不可变 Release `<tag>` 并仅通过 `--update-bundle` 更新对应通道索引的顶层 `bundle` 字段（含 `BOOTPKG.BIN` 的本地打包流程见 [docs/RELEASE_GUIDE.md](docs/RELEASE_GUIDE.md)）。
4. **紧急撤回**：维护者可运行 `--update-release ... --yank --yank-reason "..."` 将该条目标记为已撤回，不删除或篡改历史 Release。

## 7. Portable EL0 接口边界

`M6GA-Fenestra` v0.4.x / v0.5.x（ABI 3，当前第三轮内测基线 `v0.5.2-beta.3`）当前提供的 Z6III C2.01 扩展与便携服务如下（详细协同与接入契约见 [docs/DEVELOPMENT_GUIDE.md](docs/DEVELOPMENT_GUIDE.md) 与 [docs/MENU_V3_GUIDE.md](docs/MENU_V3_GUIDE.md)）：

- **基础与核心扩展服务**：`card.files`、`camera.card.config`、`camera.assets.font`、`camera.plugin.callback`、`z63.menu`（v2 / v3 声明式原生菜单原语）、`z63.gate`、`z63.font`、`z63.file`、`z63.card_config`、`z63.callback`、`camera.events` v1（24 类事件与 `SETTING_FILTER`）
- **已接入主线底座的便携业务服务**：
  - `camera.system.language` v1、`camera.display.grid` v1、`camera.photo.wav_shutter` v2、`camera.video.orientation` v1
  - `camera.power.status` v1、`camera.exposure.highlight` v1、`camera.af.subjects` v1、`camera.af.prefer` v1
  - `camera.ui.theme` v1、`camera.audio.record` v1、`camera.photo.finish` v1、`camera.photo.log` v1
  - `camera.display.scene` v1、`camera.stabilizer.guide` v1、`camera.video.quality` v2、`camera.video.prores` v1
  - `module.memory` v1（仅 `QUERY` 返回内存池统计；`BORROW` 返回 `FX_CAPABILITY`）
- **扩展 Port 服务（依赖对齐后的 `M6GA-Fenestra` 扩展 Port）**：
  - `camera.af.subject_overlay`、`camera.ai.model`、`camera.controls.fn3`、`camera.debug.control`、`camera.motion.gyro`
  - `camera.photo.enhance`、`camera.photo.pixel_shift`、`camera.photo.tools`、`camera.sensor.black_level`
  - `camera.video.codec_nraw`、`camera.video.color`、`camera.video.log_display`、`camera.video.photo_log`、`camera.video.r3d_ne`、`camera.video.tone`
  - 兼容历史命名空间：`z63.log_curve`、`z63.nlog_nr`、`z63.opengate`、`z63.raw.precapture`、`z63.tone`

## 8. 编译、校验与验收清单

```sh
# 1. 校验单个插件清单、菜单边界与 README.md 更新日志
python3 -B scripts/build_plugin.py <id>

# 2. 查看该插件的发布元数据（tag / card_file / assets）
python3 -B scripts/build_plugin.py --plugin-info <id>

# 3. 本地生成单个或全部插件的更新日志 JSON（仅调试用，勿提交）
python3 -B scripts/build_plugin.py --gen-changelogs --changelogs-dir build/changelogs <id>

# 4. 编译单个插件（生成 build/<id>/<id>.wlm 与 <id>.manifest.json）
FENESTRA_SDK_DIR=../M6GA-Fenestra make plugins PLUGINS=<id>
#    或直接进入插件目录使用独立 Makefile：
#    make -C plugins/<id> validate test build FENESTRA_SDK_DIR=/path/to/M6GA-Fenestra

# 5. 校验 PR 只改了单个插件目录
python3 -B scripts/build_plugin.py --check-pr main

# 6. dev 分支第三轮内测校验与合集包打包
python3 -B scripts/build_plugin.py --channel beta
python3 -B scripts/build_plugin.py --channel beta --compile --pack-bundle build/bundle/M6GA-Plugins-v0.5.0-beta.2.zip <plugin_ids...>
python3 -B scripts/build_plugin.py --update-release release-beta.json <id> --channel beta --base-release release.json --artifact build/<id>/<id>.wlm --release-url-base <URL>
python3 -B scripts/build_plugin.py --update-bundle release-beta.json --channel beta --base-release release.json --bundle-tag v0.5.0-beta.2 --bundle-artifact build/bundle/M6GA-Plugins-v0.5.0-beta.2.zip --release-url-base <URL>

# 7. 仓库测试与公开导出脱敏检查
make test && make check
```

提交 PR 前请确认：

- [ ] PR 仅改动 `plugins/<id>/` 内部文件（无共享文件或跨插件修改）
- [ ] `plugin.json` 使用 `m6ga.plugin/v2`，并填写完整的展示名、分类、菜单定位与 `compat`
- [ ] 扩展功能菜单仅包含 ON/OFF 开关或只读状态，所有选择内容均位于原厂菜单及 `i` 菜单（`AGENTS.md` §0）
- [ ] 若要发布，已提升 `version` 并在 `README.md` 的 `## 更新日志` 顶部添加严格格式的 `### vX.Y.Z (YYYY-MM-DD)`
- [ ] 已完成真机验收并在 `compat.verified_hardware` 中如实填写实测记录
- [ ] 已使用匹配版本的 `M6GA-Fenestra` 独立编译通过
- [ ] 真机已验证核心功能、原厂菜单与 i 菜单一致性、冷启动、关机与快速热重启、关闭总开关回滚
- [ ] 通过 `make test` 与 `make check`（无密钥、无固件、无个人路径、无二进制文件）
