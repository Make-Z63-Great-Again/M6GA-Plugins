# AGENTS.md — M6GA-Plugins

本文件对本仓库所有目录生效，用于指导所有 AI Agent 与贡献者在开发、审查、迁移、提交或发布插件前遵守硬约束。

---

## 0. 最高优先级硬约束：菜单职责边界（零妥协）

> **「扩展功能」菜单只允许放置功能开关，严禁把任何选择内容写进「扩展功能」菜单。所有参数、模式、档位、预设、倍率、文件列表等选择内容，必须进入相机对应的原厂菜单（及对应的 `i` 菜单）。**

1. **「扩展功能」菜单（`FX_Z63_MENU_PLACE_CAT_*` / `FXH_PLACE_*`）只能放什么**：仅限该功能的 **总开关 / 功能启停开关（ON/OFF Toggle）** 及必要的只读状态提示。
2. **严禁放进「扩展功能」菜单的内容**：严禁放入任何模式循环、档位选择、预设列表、倍率选择、音效/WAV 文件选择、方向选择、语言选择、画质/码率选择、参考线选择、LUT 选择等**选择内容**；**禁止用 `m6ga_menu2_toggle.h`、`FX_Z63_MENU_PLACE_CAT_*` 或 `fxhost` 的 `MENU2_SUBPAGE` + `MENU2_CHOICE` 替代 `FX_Z63_MENU_PLACE_NATIVE_*` 原厂菜单入口**。
3. **选择内容必须放进哪里**：必须挂到对应的 **Nikon 原厂菜单槽位**（`FX_Z63_MENU_PLACE_NATIVE_*` 或 Port 提供的原生菜单扩展服务，如 `d16`/`g17`、原厂 36 种语言、原厂 `Type A-E` 声音菜单）；若存在 `i` 菜单入口，须保持双端一致。
4. **Port 接口未就绪时**：必须**先向 Port 侧补齐原厂槽位/接口**，或在 PR / `README.md` 明确标记为**阻塞待验收（不得直接合入 `main`）**；严禁擅自把选择内容退回「扩展功能」菜单并当成“已完成”。
5. **审查红线**：任何把选择内容写进扩展功能菜单、或把已有 `NATIVE_*` 退回 `CAT_*` 的改动，一律直接拒绝。
6. **CI 机审红线（`m6ga.plugin/v2`）**：`menus.extensions_switch.control` **仅允许 `"toggle"` 或 `"status"`**（或为 `null`）；`menus.native_menus[].place` 严禁以 `cat_` 开头。`scripts/build_plugin.py` 会直接拦截违规清单。

---

## 1. 必读文档（动手前先读完）

1. [README.md](README.md)：仓库定位、核心规则与常用命令。
2. [CONTRIBUTING.md](CONTRIBUTING.md)：**仓库规范**（准入门槛、一插件一目录、零冲突 PR、`plugin.json` v2、`README.md` 五个必填章节、更新日志与独立发版流程）。
3. [docs/PLUGIN_TEMPLATE.md](docs/PLUGIN_TEMPLATE.md)：新插件模板（`m6ga.plugin/v2` + 原厂菜单写法 + 标准 `## 更新日志`）。
4. [docs/DOWNLOADER_API.md](docs/DOWNLOADER_API.md)：官网下载器与本地桌面下载器对接契约（`m6ga.release/v2`、`m6ga.changelog/v1`、`sha256`、`yanked`）。
5. [schemas/](schemas/)：`plugin.schema.json`、`release.schema.json`、`changelog.schema.json`。
6. [.github/pull_request_template.md](.github/pull_request_template.md)：PR 提交前自查清单。
7. [.github/CODEOWNERS](.github/CODEOWNERS)：根目录治理文件与已合入 `main` 插件的维护者归属。
8. [Makefile](Makefile)、[scripts/build_plugin.py](scripts/build_plugin.py) 与 [.github/workflows/release-plugin.yml](.github/workflows/release-plugin.yml)：实际执行的校验、编译、更新日志解析、单插件独立发布与增量目录更新逻辑。
9. [EXCEPTIONS.md](EXCEPTIONS.md)、[NOTICE](NOTICE)、[LICENSE](LICENSE)：许可证与摄影用途额外许可。

> 若涉及与底座的 ABI / 服务接口对齐，还需同步阅读配套仓库 `M6GA-Fenestra` 的 `AGENTS.md` 与 `docs/dev/MODULE-SERVICES.md`。

---

## 2. 插件发布、更新日志与下载器契约（硬约束）

本仓库采用 **单仓库存放 + 每插件独立发版 + 聚合索引增量更新**，确保官网下载器与本地下载器始终拉取到准确、可校验、可追溯的插件元数据：

1. **一插件一版本、独立 Tag**：
   - 每个插件独立管理自己的正式 SemVer 版本号（`X.Y.Z`；`main` 仅收稳定版，拒绝 `-alpha`/`-beta`/`-rc` 预发布后缀）。
   - 发布 Tag 格式固定为 **`<id>@v<version>`**（例如 `shutter@v0.3.1`），**禁止使用仓库级单一版本号强绑所有插件**。
   - **Tag 与 Release 不可变**：已发布的 `<id>@vX.Y.Z` 严禁覆盖、删除重发或偷偷替换 `.wlm`；任何修复必须提升版本号后重新发版。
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
   - 合并到 `main` 后，由 `.github/workflows/release-plugin.yml` 检测变更的 `plugins/<id>/`，仅编译与发布有新版本的插件，并通过 `--update-release` **只替换该插件的条目**，不改动其他未更新插件。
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
