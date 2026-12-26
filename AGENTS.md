# AGENTS.md — M6GA-Plugins

本文件对本仓库所有目录生效，用于指导所有 AI Agent 与贡献者在开发、审查、迁移或提交插件前必须遵守的**最基础硬约束**。

---

## 0. 最高优先级硬约束：菜单职责边界（零妥协）

> **「扩展功能」菜单只允许放置功能开关，严禁把任何选择内容写进「扩展功能」菜单。所有参数、模式、档位、预设、倍率、文件列表等选择内容，必须进入相机对应的原厂菜单（及对应的 `i` 菜单）。**

这是本仓库最基础的设计要求，优先级高于一切迁移 convenience、框架默认值或历史兼容习惯：

1. **「扩展功能」菜单（`FX_Z63_MENU_PLACE_CAT_*` / `FXH_PLACE_*`）只能放什么**
   - 仅限该功能的 **总开关 / 功能启停开关（ON/OFF Toggle）**，以及必要的只读状态提示（如有需要）。
   - 不允许为了图省事，在扩展功能分类页下挂 `MENU2_SUBPAGE` / `MENU2_CHOICE` / `MENU2_LIST` / `MENU2_RADIO` 来承载业务选择项。

2. **严禁放进「扩展功能」菜单的内容**
   - 严禁放入任何模式循环、档位选择、预设列表、倍率选择、音效/WAV 文件选择、方向选择、语言选择、画质/码率选择、参考线选择、LUT 选择等**选择内容**。
   - **即使某插件复用了 `fxhost` 模板（`src/common/fxhost.c`）**，也不得把业务选择行通过 `fxh_row(...)` + `MENU2_OWN_PAGE` / `MENU2_CHOICE` 注册到 `FXH_PLACE_PHOTO` / `FXH_PLACE_VIDEO` / `FXH_PLACE_FOCUS` / `FXH_PLACE_SYSTEM` / `FXH_PLACE_ASSIST` 下。
   - **禁止用 `m6ga_menu2_toggle.h` 或 `FX_Z63_MENU_PLACE_CAT_*` 替代原本已接入 `FX_Z63_MENU_PLACE_NATIVE_*` 的原厂菜单入口**。

3. **选择内容必须放进哪里**
   - 必须挂到对应的 **Nikon 原厂菜单槽位**，例如：
     - `z63.menu` v2 的 `FX_Z63_MENU_PLACE_NATIVE_*`（如 `NATIVE_PHOTO_IMAGE`、`NATIVE_PHOTO_AREA`、`NATIVE_PHOTO_TONE`、`NATIVE_VIDEO_FILE`、`NATIVE_VIDEO_NRAW`、`NATIVE_VIDEO_TONE`、`NATIVE_MONITOR_ASSIST`、`NATIVE_SOUND_ROW`、`NATIVE_SETUP`、`NATIVE_AF_ROW` 等）；或
     - Port 提供的原生菜单扩展服务（例如 `camera.display.grid` 直接解锁原厂 `d16`/`g17` 菜单、`camera.system.language` 解锁原厂 36 种语言菜单、`camera.photo.wav_shutter` v2 将自定义 WAV 追加到原厂 `Type A-E` 菜单之后）。
   - 若原厂菜单同时存在 `i` 菜单入口，须保持原厂菜单与 `i` 菜单行为及状态一致。
   - **若某个功能所需的原厂菜单槽位或 Port 原生菜单接口尚未就绪**：必须**先向 Port 侧补齐原厂槽位/接口**，或在 PR / `README.md` 中明确标记为**未完成 / 阻塞待验收（不得直接合入 `main`）**；严禁擅自把选择内容退回「扩展功能」菜单并当成“已完成”。

4. **例外与历史代码警示**
   - 排查或移植旧插件时，**必须对照历史提交检查其原有 `place` 与 `control`**：不得因为合并、重写或更换模板（如从 `z63.menu` v2 迁到 `fxhost`，或从 `NATIVE_*` 改为 `CAT_*`）而把原厂菜单退回扩展功能菜单。
   - 提交前必须在 `README.md` 中如实写明：
     - 扩展功能菜单里的**开关**是什么；
     - 各项**选择内容**位于哪个原厂菜单路径。
   - `AGENTS.md` 中的此规则为强约束：任何把选择内容写进扩展功能菜单的新增插件或改动，均视为**违反仓库基础规范，审查直接拒绝**。

---

## 1. 必读文档（动手前先读完）

1. [README.md](README.md)：仓库定位、核心规则与常用命令。
2. [CONTRIBUTING.md](CONTRIBUTING.md)：仓库规范 v1（准入门槛、一插件一目录、零冲突 PR、`plugin.json`、`README.md` 五个必填章节、Portable EL0 服务边界、验收清单）。
3. [docs/PLUGIN_TEMPLATE.md](docs/PLUGIN_TEMPLATE.md)：新插件模板（注意：模板中菜单交互仍必须遵守本文第 0 节，不得把选择内容写进扩展菜单）。
4. [.github/pull_request_template.md](.github/pull_request_template.md)：PR 提交前自查清单。
5. [.github/CODEOWNERS](.github/CODEOWNERS)：根目录治理文件与已合入 `main` 插件的维护者归属。
6. [Makefile](Makefile) 与 [scripts/build_plugin.py](scripts/build_plugin.py)：实际执行的校验、编译、`release.json` 生成与 `--check-pr` 检查逻辑。
7. [EXCEPTIONS.md](EXCEPTIONS.md)、[NOTICE](NOTICE)、[LICENSE](LICENSE)：许可证与摄影用途额外许可。

## 2. 阅读单个插件的顺序

检查或修改 `plugins/<id>/` 时，按以下顺序阅读：

1. `plugins/<id>/plugin.json`
2. `plugins/<id>/README.md`（插件目录内唯一文档）
3. `plugins/<id>/Makefile`
4. `plugins/<id>/include/`（私有头文件与 `port_*.h` 服务 ABI 契约）
5. `plugins/<id>/src/module.c` 及 `src/` 下其他源码（重点核查菜单注册：`FX_Z63_MENU_PLACE_NATIVE_*` vs `FX_Z63_MENU_PLACE_CAT_*` / `fxhost` `FXH_PLACE_*`）
6. `plugins/<id>/tests/`（宿主机单元测试）

## 3. 其他硬约束

1. **一插件一目录，禁止跨插件依赖**：每个插件完全自包含于 `plugins/<id>/`，禁止引用其他插件目录或本机绝对路径。
2. **单文档规范**：每个插件目录内只能维护唯一一份 `README.md`，必须包含 `## 维护者`、`## 支持环境与依赖`、`## 功能与使用`、`## 测试记录`、`## 更新日志` 五个二级标题，且列出 `plugin.json` 中的全部 `@handle`。
3. **零冲突 PR 约束**：插件 PR 分支命名为 `plugin/<id>` 或 `plugin/<id>/<topic>`，**只能修改 `plugins/<id>/` 内部文件**；不得同时改动多个插件或根目录共享文件（`release.json`、`Makefile`、`scripts/`、`tools/`、`CONTRIBUTING.md` 等），除非是维护者打 `infra` 标签的基建 PR。
4. **仅限 Portable EL0**：插件只能通过 SDK 公开接口与 Port 授权服务工作；禁止写机身闪存/NVM、禁止原生代码注入。
5. **新功能默认关闭**：`plugin.json` 中 `switch.default` 保持 `false`（除非仓库明确批准）。
6. **真机验收门槛**：`main` 只收已完成独立编译、规范检查与真机验证的插件；宿主机通过不等于真机已验证。
7. **公开仓库卫生**：每次提交前必须通过 `make check`（`tools/check_public_export.py` 0 违规），严禁提交 `build/`、`.wlm`、`.bin`、`.o`、`__pycache__/`、`*.pyc`、固件镜像、密钥或个人本机路径。
8. **不自行 push**：默认只做本地提交，推送由维护者确认。

## 4. 常用命令

```sh
# 校验所有插件的 plugin.json 与 README.md
make validate

# 单独校验、测试、构建某个插件
make -C plugins/<id> validate test build FENESTRA_SDK_DIR=/path/to/M6GA-Fenestra

# 运行仓库规范测试与所有插件宿主机测试
make test

# 运行公开导出脱敏检查（提交前必跑）
make check

# 校验 PR 是否只改了单个 plugins/<id>/ 目录
python3 -B scripts/build_plugin.py --check-pr main
```
