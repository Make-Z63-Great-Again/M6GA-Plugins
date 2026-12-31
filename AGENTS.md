# AGENTS.md — M6GA-Plugins

本文件对本仓库所有目录生效，用于指导所有 AI Agent 与贡献者在开发、审查、迁移、提交或发布插件前遵守硬约束。

---

## 0. 最高优先级硬约束：菜单职责边界与原生操作习惯融入（零妥协）

> **「扩展功能」菜单只允许放置功能开关，严禁把任何选择内容写进「扩展功能」菜单。所有参数、模式、档位、预设、倍率、文件列表等选择内容，不仅要挂进原厂菜单页面，还必须真正融入尼康用户原本的操作路径、控件层级与交互习惯之中——严禁只在原厂页面下“另起一行新建独立入口/子页”敷衍了事。**

1. **「扩展功能」菜单（`FX_Z63_MENU_PLACE_CAT_*` / `FXH_PLACE_*`）只能放什么**：每个启用中的插件都必须声明一个扩展菜单入口，但**仅限该功能的总开关 / 功能启停开关（ON/OFF Toggle）**及必要的只读状态提示。
2. **严禁放进「扩展功能」菜单的内容**：严禁放入任何模式循环、档位选择、预设列表、倍率选择、音效/WAV 文件选择、方向选择、语言选择、画质/码率选择、参考线选择、LUT 选择等**选择内容**；**禁止用 `m6ga_menu2_toggle.h`、`FX_Z63_MENU_PLACE_CAT_*` 或 `fxhost` 的 `MENU2_SUBPAGE` + `MENU2_CHOICE` 替代 `FX_Z63_MENU_PLACE_NATIVE_*` 原厂菜单入口**。
3. **选择内容必须融入“原厂原生操作流”，而不是“另起新入口”**：
   - 必须把选项放到**摄影师在原厂 Z6III 上天然会去找、去点的那个具体控件/列表/子级内**，并与原厂选项共享一致的选中、互斥、右键二级设置、返回与 `i` 菜单体验：
     - **正确示范**：`grid_unlock` 直接解锁原厂 `d16`/`g17` 网格线；`lang_switch` 直接解锁原厂 36 种语言；`shutter` 直接把自定义 WAV 追加进 `设定 › 相机声音 › 类型` 的 `Type A–E` 之后；`S-Log3` / `Log3G10` 必须在原厂 `视频拍摄菜单 › 色调模式（0x117）` 中**与原厂 `N-Log` 并列**，右键进入 `LUT 设置` 子页（不得另建独立 `"Log 格式"` 行）。
     - **反面示范（判定未达标）**：在 `视频拍摄菜单` 下新建独立的 `"N-RAW 档位"` 子页入口，而不是把 `High / Fine / Normal / Basic` 放进原厂 **视频品质 / 视频文件类型（N-RAW）** 的档位选择里；在 `视频文件类型` 下另起 `"录像码率"` 子页或 `"R3D NE"` / `"Open Gate"` 开关行，而不是融入原厂文件类型/画质互斥列表；在 `色调模式` 下只追加独立 `"Log 格式"` 或 `"N-Log 降噪"` 行而未融入对应 `N-Log`/`S-Log3`/`Log3G10` 原生交互流。
   - **唯一可接受的新增独立行场景**：仅当原厂相机**确实不存在**任何对应概念或父级控件（例如机身原本没有的手持辅助、构图辅助、电池防护、配置菜单等）时，才允许在最贴近的分类页新增行/子页，且须在 `README.md` 说明理由。
   - 若存在 `i` 菜单入口，须保持原厂菜单与 `i` 菜单双端显示与行为一致。
4. **Port 接口未就绪时的处理**：必须**先向 Port 侧补齐原生槽位或 `z63.menu` v3 渲染挂点**，或在 PR / `README.md` 明确标记为**未完全原生对齐 / 阻塞待验收（不得当成“已完成”合入 `main`）**；严禁擅自用扩展菜单行或“另起新入口的临时子页”冒充原生体验交付。
5. **审查红线**：任何把选择内容写进扩展功能菜单、把已有 `NATIVE_*` 退回 `CAT_*`、或未融入已有对应原厂控件却标记为“已原生对齐”的改动，一律直接拒绝。
6. **CI 机审红线（`m6ga.plugin/v2`）**：`menus.extensions_switch` 为必填（仅豁免暂停中的占位插件），且 `control` **仅允许 `"toggle"` 或 `"status"`**；`menus.native_menus[].place` 严禁以 `cat_` 开头。`scripts/build_plugin.py` 会直接拦截违规清单。

---

## 1. 必读文档（动手前先读完）

1. [docs/handoff.md](docs/handoff.md)：**第三轮内测与多 Agent 实时交接账本（置顶必读，每次更新必须同步更新）**。
2. [docs/DEVELOPMENT_GUIDE.md](docs/DEVELOPMENT_GUIDE.md)：**完整开发与 Port 协同指南**（三仓架构、EL0 编码/停机/内存/菜单规范、现行服务全景与跨仓协同 7 步 SOP）。
3. [docs/RELEASE_GUIDE.md](docs/RELEASE_GUIDE.md)：**插件与合集包发布操作手册**（双通道、单插件/合集包 SOP、仓库变量、`FXBPKG02` 边界与紧急撤回流程）。
4. [README.md](README.md)：仓库定位、核心规则与常用命令。
5. [CONTRIBUTING.md](CONTRIBUTING.md)：**仓库规范**（准入门槛、一插件一目录、零冲突 PR、`plugin.json` v2、`README.md` 五个必填章节、更新日志与双模式发版流程）。
6. [docs/PLUGIN_TEMPLATE.md](docs/PLUGIN_TEMPLATE.md)：新插件模板（`m6ga.plugin/v2` + 原厂菜单写法 + 标准 `## 更新日志`）。
7. [docs/DOWNLOADER_API.md](docs/DOWNLOADER_API.md)：官网下载器与本地桌面下载器对接契约（`m6ga.release/v2`、双通道 `release.json` / `release-beta.json`、统一合集包 `bundle`、`m6ga.changelog/v1`、`sha256`、`yanked`）。
8. [docs/MENU_V3_GUIDE.md](docs/MENU_V3_GUIDE.md)：`z63.menu` v3 原生菜单抽象原语插件接入规范与最佳实践。
9. [docs/PLUGIN_LIFECYCLE.md](docs/PLUGIN_LIFECYCLE.md)：插件分级与按需加载设计规范（阶段 A 已实现、阶段 B 试点、阶段 C/D 设计规范与验收契约）。
10. [schemas/](schemas/)：`plugin.schema.json`、`release.schema.json`、`changelog.schema.json`。
11. [.github/pull_request_template.md](.github/pull_request_template.md)：PR 提交前自查清单（覆盖 `dev` 第三轮内测与 `main` 稳定验收）。
12. [.github/CODEOWNERS](.github/CODEOWNERS)：根目录治理文件与已合入 `main` 插件的维护者归属。
13. [Makefile](Makefile)、[scripts/build_plugin.py](scripts/build_plugin.py) 与工作流 [.github/workflows/plugin-ci.yml](.github/workflows/plugin-ci.yml)、[.github/workflows/release-plugin.yml](.github/workflows/release-plugin.yml)、[.github/workflows/release-bundle.yml](.github/workflows/release-bundle.yml)：实际执行的双分支校验、编译、更新日志解析、单插件独立发布、统一合集包发布与增量目录更新逻辑。
14. [EXCEPTIONS.md](EXCEPTIONS.md)、[NOTICE](NOTICE)、[CREDITS.md](CREDITS.md)、[LICENSE](LICENSE)：许可证、上游致谢与摄影用途额外许可。

> 若涉及与底座的 ABI / 服务接口对齐，还需同步阅读配套仓库 `M6GA-Fenestra`（推荐 `0.5.1` 分支）的 `AGENTS.md`、`docs/PLUGIN-PORT-COLLABORATION.md`、`docs/dev/MODULE-SERVICES.md` 与 `docs/dev/MENU-V3-NATIVE-PRIMITIVES.md`。

---

## 1.5 自动化协同与交接硬约束（`docs/handoff.md`）

为保证多人与多 AI Agent 在第三轮内测期间完全自动对齐，**以下规则强制执行**：

1. **先读再动**：每次接手新任务前，必须先读取 [docs/handoff.md](docs/handoff.md)，核实当前 `dev` / `main` 分支状态、配套 `M6GA-Fenestra` 基线、第三轮内测重点与对应插件当前状态。
2. **每次更新必须同步更新 `docs/handoff.md`**：
   - 在 **`dev` 分支**（或维护者 `infra` 提交）上完成任何插件修复、版本升级、验证结论变化、打包或发版后，**必须在同一次改动中同步更新 `docs/handoff.md`**（第 5 节对应插件行 + 第 7 节交接更新日志）。
   - 向 **`main` 分支**提交单插件稳定验收 PR（`plugin/<id>` 或 `plugin/<id>/<topic>`）时，仍严格遵守零冲突规则（**仅修改 `plugins/<id>/` 内部文件**，以通过 CI 的 `--check-pr origin/main`）；合入 `main` 后，在 `dev` 或单独的 `infra` 提交中补齐 `docs/handoff.md` 状态变更。
3. **当前阶段口径**：仓库当前处于 **第三轮内测（Round 3 Beta）**，主联调与修 Bug 统一在 **`dev`** 分支推进（使用 `python3 -B scripts/build_plugin.py --channel beta` 校验），严禁将未真机验收插件直接强合入 `main`，严禁合入彩蛋提交。

---

## 2. 插件发布、更新日志与下载器契约（硬约束）

本仓库采用 **单仓库存放 + 每插件独立发版 + 聚合索引增量更新**，确保官网下载器与本地下载器始终拉取到准确、可校验、可追溯的插件元数据（完整 SOP 见 [docs/RELEASE_GUIDE.md](docs/RELEASE_GUIDE.md)）：

1. **双常驻分支与三类不可变 Release**：
   - `main` 仅收已真机验收的稳定版（对应 `catalog/release.json`，CI 运行 `make validate` 与单目录 PR 门禁）；`dev` 为唯一长期测试集成主干，承载当前第三轮内测全部 31 个插件（对应 `catalog/release-beta.json`，以 `release.json` 为底兜底防遮蔽，CI 运行 `scripts/build_plugin.py --channel beta`）。
   - 短期开发/修复分支命名为 `plugin/<id>` 或 `plugin/<id>/<topic>`，合并即删；历史冗余临时分支已清理。
   - 单插件发布 Tag 格式固定为 **`<id>@v<version>`**（测试版可带 `-alpha.N`/`-beta.N`/`-rc.N` 后缀）；统一插件合集包 Tag 格式固定为 **`vX.Y.Z`**（测试版 `vX.Y.Z-beta.N`）。两种模式并行写入固定 `catalog` Release，互不遮蔽。
   - **Tag 与 Release 不可变**：已发布的 Release 严禁覆盖、删除重发或偷偷替换 `.wlm`；任何修复必须提升版本号后重新发版。
   - 云端自动编译需配置仓库变量 `FENESTRA_SDK_REPO` 与 `FENESTRA_SDK_REF`（第三轮内测配套 `0.5.1`）。
2. **`plugin.json` 清单规范（新插件与发版必须用 `m6ga.plugin/v2`）**：
   - 必填面向下载器的展示字段：`name_zh`（简洁中文名）、`name_en`、`description_zh`、`description_en`、`category`。
   - 必填结构化菜单字段：`menus.extensions_switch`（仅 `toggle`/`status` 或 `null`）与 `menus.native_menus[]`（原厂菜单路径、`i` 菜单路径、控件类型）。
   - 必填兼容性字段：`compat`（`camera_models`、`firmware`、`min_port_version`、`verified_hardware`）。
   - **稳定版铁律**：`main` 只收已真机验收的稳定版，`m6ga.plugin/v2` 必须使用正式版本号，且 `compat.verified_hardware` **必须非空**，严禁把仅通过宿主机测试的插件合入 `main` 并发布。
   - 附带卡内资源文件（如示例 WAV、LUT、配置模板）时，必须在 `assets[]` 中声明 `source`、`card_path`、`required`。
3. **更新日志单源维护（`README.md` `## 更新日志`）**：
   - 每个插件目录仍严格保持**唯一一份 `README.md`**，禁止手工新增或编辑 `changelog.json`。
   - 正式版本标题必须严格使用 **`### vX.Y.Z (YYYY-MM-DD)`**，**严格按版本号倒序排列**。
   - 允许顶部暂存 `### 未发布`（或 `### Unreleased`）草稿，解析器自动跳过；**第一个正式版本标题必须与 `plugin.json` 的 `version` 完全一致**。
   - 条目推荐使用分类前缀：`[added]`、`[fixed]`、`[changed]`、`[breaking]`、`[compat]`、`[security]`。
   - 全量 `changelogs/<id>.json`（`m6ga.changelog/v1`）与 `release.json` 中的 `latest_notes` 由 `scripts/build_plugin.py` 自动从 `README.md` 解析生成。
4. **聚合索引增量更新**：
   - 禁止在插件 PR 中手改 `release.json`。
   - 合并到 `main` 后，由 `.github/workflows/release-plugin.yml` 检测变更的 `plugins/<id>/`，仅编译与发布有新版本的插件，并通过 `--update-release` **只替换该插件的条目**；统一合集包通过 `.github/workflows/release-bundle.yml` 发布并经 `--update-bundle` 更新顶层 `bundle` 指针。
   - 发现严重缺陷需要撤回时，使用 `--yank` 标记该条目 `yanked: true` 并附 `yanked_reason`，不篡改旧 Release 附件。

---

## 3. 其他硬约束

1. **一插件一目录，禁止跨插件依赖**：每个插件完全自包含于 `plugins/<id>/`，禁止引用其他插件目录或本机绝对路径。
2. **单文档规范**：每个插件目录内只能维护唯一一份 `README.md`，必须包含 `## 维护者`、`## 支持环境与依赖`、`## 功能与使用`（分别写明开关入口与原厂菜单路径）、`## 测试记录`、`## 更新日志` 五个二级标题，且列出 `plugin.json` 中的全部 `@handle`。
3. **零冲突 PR 约束**：插件 PR 分支命名为 `plugin/<id>` 或 `plugin/<id>/<topic>`，只能修改 `plugins/<id>/` 内部文件。
4. **仅限 Portable EL0**：插件只能通过 SDK 公开接口和 Port 授权服务工作；禁止写机身 Flash/NOR/NAND/NVM、禁止原生代码注入。
5. **新功能默认关闭**：`plugin.json` 中 `switch.default` 保持 `false`（除非仓库明确批准）。
6. **真机验收门槛**：`main` 只收已完成独立编译、规范检查与真机验证的插件；宿主机通过不等于真机已验证。
7. **公开仓库卫生**：每次提交前必须通过 `tools/check_public_export.py`（0 违规）。严禁提交 `build/`、`.wlm`、`.bin`、`.o`、`__pycache__/`、`*.pyc`、固件镜像、密钥或个人本机路径。
8. **问号 `?` 说明通俗易懂**：`plugin.json` 的 `menu.help_zh` / `menu.help_en` 及 `z63_menu2_register` 注册的每一行都必须提供简短直白的尼康风格 `?` 说明（≤30 UTF-16 字符）。
9. **不自行 push**：默认只做本地提交，推送由维护者确认。
