# AGENTS.md — M6GA-Plugins

本文件对本仓库所有目录生效，用于指导所有 AI Agent 与贡献者在开发、审查、迁移或提交插件前遵守硬约束。

---

## 0. 最高优先级硬约束：菜单职责边界（零妥协）

> **「扩展功能」菜单只允许放置功能开关，严禁把任何选择内容写进「扩展功能」菜单。所有参数、模式、档位、预设、倍率、文件列表等选择内容，必须进入相机对应的原厂菜单（及对应的 `i` 菜单）。**

1. **「扩展功能」菜单（`FX_Z63_MENU_PLACE_CAT_*` / `FXH_PLACE_*`）只能放什么**：仅限该功能的 **总开关 / 功能启停开关（ON/OFF Toggle）** 及必要的只读状态提示。
2. **严禁放进「扩展功能」菜单的内容**：严禁放入任何模式循环、档位选择、预设列表、倍率选择、音效/WAV 文件选择、方向选择、语言选择、画质/码率选择、参考线选择、LUT 选择等**选择内容**；**禁止用 `m6ga_menu2_toggle.h`、`FX_Z63_MENU_PLACE_CAT_*` 或 `fxhost` 的 `MENU2_SUBPAGE` + `MENU2_CHOICE` 替代 `FX_Z63_MENU_PLACE_NATIVE_*` 原厂菜单入口**。
3. **选择内容必须放进哪里**：必须挂到对应的 **Nikon 原厂菜单槽位**（`FX_Z63_MENU_PLACE_NATIVE_*` 或 Port 提供的原生菜单扩展服务，如 `d16`/`g17`、原厂 36 种语言、原厂 `Type A-E` 声音菜单）；若存在 `i` 菜单入口，须保持双端一致。
4. **Port 接口未就绪时**：必须**先向 Port 侧补齐原厂槽位/接口**，或在 PR / `README.md` 明确标记为**阻塞待验收（不得直接合入 `main`）**；严禁擅自把选择内容退回「扩展功能」菜单并当成“已完成”。
5. **审查红线**：任何把选择内容写进扩展功能菜单、或把已有 `NATIVE_*` 退回 `CAT_*` 的改动，一律直接拒绝。

---

## 1. 必读文档（动手前先读完）

1. [README.md](README.md)：仓库定位、核心规则与常用命令。
2. [CONTRIBUTING.md](CONTRIBUTING.md)：**仓库规范 v1**（准入门槛、一插件一目录、零冲突 PR、`plugin.json`、`README.md` 五个必填章节、Portable EL0 服务边界、验收清单）。
3. [docs/PLUGIN_TEMPLATE.md](docs/PLUGIN_TEMPLATE.md)：新插件模板（菜单交互须遵守本文第 0 节）。
4. [.github/pull_request_template.md](.github/pull_request_template.md)：PR 提交前自查清单。
5. [.github/CODEOWNERS](.github/CODEOWNERS)：根目录治理文件与已合入 `main` 插件的维护者归属。
6. [Makefile](Makefile) 与 [scripts/build_plugin.py](scripts/build_plugin.py)：实际执行的校验、编译、`release.json` 生成与 `--check-pr` 检查逻辑。
7. [EXCEPTIONS.md](EXCEPTIONS.md)、[NOTICE](NOTICE)、[LICENSE](LICENSE)：许可证与摄影用途额外许可。

> 若涉及与底座的 ABI / 服务接口对齐，还需同步阅读配套仓库 `M6GA-Fenestra` 的 `AGENTS.md` 与 `docs/dev/MODULE-SERVICES.md`。

## 2. 其他硬约束

1. **一插件一目录，禁止跨插件依赖**：每个插件完全自包含于 `plugins/<id>/`，禁止引用其他插件目录或本机绝对路径。
2. **单文档规范**：每个插件目录内只能维护唯一一份 `README.md`，必须包含 `## 维护者`、`## 支持环境与依赖`、`## 功能与使用`（分别写明开关入口与原厂菜单路径）、`## 测试记录`、`## 更新日志` 五个二级标题，且列出 `plugin.json` 中的全部 `@handle`。
3. **零冲突 PR 约束**：插件 PR 分支命名为 `plugin/<id>` 或 `plugin/<id>/<topic>`，只能修改 `plugins/<id>/` 内部文件。
4. **仅限 Portable EL0**：插件只能通过 SDK 公开接口和 Port 授权服务工作；禁止写机身 Flash/NOR/NAND/NVM、禁止原生代码注入。
5. **新功能默认关闭**：`plugin.json` 中 `switch.default` 保持 `false`（除非仓库明确批准）。
6. **真机验收门槛**：`main` 只收已完成独立编译、规范检查与真机验证的插件；宿主机通过不等于真机已验证。
7. **公开仓库卫生**：每次提交前必须通过 `tools/check_public_export.py`（0 违规）。严禁提交 `build/`、`.wlm`、`.bin`、`.o`、`__pycache__/`、`*.pyc`、固件镜像、密钥或个人本机路径。
8. **问号 `?` 说明通俗易懂**：`plugin.json` 的 `menu.help_zh` / `menu.help_en` 及 `z63_menu2_register` 注册的每一行都必须提供简短直白的尼康风格 `?` 说明（≤30 UTF-16 字符）。
9. **不自行 push**：默认只做本地提交，推送由维护者确认。
