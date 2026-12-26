# M6GA-Plugins 仓库规范 v1

适用范围为基于 `M6GA-Fenestra` v0.4.x（ABI 3）的 Nikon Z6III C2.01 Portable（EL0）WLM 插件。

## 1. 核心原则

1. **`main` 只收已验收插件**：未经独立编译、规范检查与真机验证的插件留在开发分支，不得直接合入 `main`。
2. **一插件一文件夹**：每个插件完全自包含于 `plugins/<id>/`，禁止跨插件引用或依赖开发者本机路径。
3. **单一文档**：每个插件目录内**只维护一个 `README.md`**，必须包含维护者（GitHub `@handle`）、支持环境与依赖、功能与使用、测试记录和更新日志。
4. **仅限 Portable（EL0）**：插件只能通过 SDK 公开接口与 Port 授权的服务工作，禁止写机身闪存/NVM、禁止原生代码注入。
5. **菜单职责边界（零妥协，详见 [AGENTS.md](AGENTS.md) §0）**：「扩展功能」菜单（`FX_Z63_MENU_PLACE_CAT_*` / `FXH_PLACE_*`）**只允许放置功能启停开关（ON/OFF Toggle）及必要只读状态**；严禁把任何模式、档位、预设、倍率、文件列表等选择内容写进扩展功能菜单。所有选择内容必须接入相机对应的原厂菜单（及对应 `i` 菜单）；若 Port 侧槽位或接口尚未就绪，须先在 Port 侧补齐，并在 `README.md` 如实标记为阻塞待验收，不得直接合入 `main`。

## 2. 分支与零冲突 PR 规则

- **分支命名**：从最新 `main` 切出，命名为 `plugin/<id>`（首次收录）或 `plugin/<id>/<topic>`（后续更新/修复）。
- **单目录修改约束**：插件 PR **只能改动 `plugins/<id>/` 内部文件**，严禁同时修改其他插件目录或根目录共享文件（`release.json`、`Makefile`、`scripts/`、`CONTRIBUTING.md` 等）。不同插件的 PR 合并时互相零冲突。
- **自动校验（CI 强制拦截）**：`.github/workflows/plugin-ci.yml` 会在每个针对 `main` 的 PR 上自动执行 `python3 -B scripts/build_plugin.py --check-pr origin/main`（未打 `infra` 标签的 PR 若改动了 `plugins/<id>/` 以外文件或跨多个插件目录，CI 会直接失败）。配合 `.github/CODEOWNERS` 与 GitHub 分支保护规则（Required status check + Require review from Code Owners），可硬性保证插件 PR 绝不改动外部文件。提交前本地可先运行：
  ```sh
  python3 -B scripts/build_plugin.py --check-pr main
  ```
- **`release.json` 维护**：禁止在插件 PR 中手改 `release.json`。由仓库维护者在合入/发版时统一执行 `make release-json` 自动生成。

## 3. 目录结构

```text
plugins/<id>/
├── plugin.json    # 构建与元数据清单（必填）
├── README.md      # 唯一文档：维护者、依赖、使用、测试记录、更新日志（必填）
├── Makefile       # 插件独立构建/校验/测试入口（推荐）
├── src/           # 源码与入口（必填）
├── include/       # 私有头文件（可选）
└── tests/         # 宿主机单元测试（可选）
```

- 插件目录名 `<id>` 必须匹配 `^[a-z0-9][a-z0-9_-]{0,14}$`，避开 Windows 保留名，且与 `plugin.json` 中的 `id` 一致。
- 所有路径必须是相对于插件根目录的规范相对路径，禁止绝对路径和 `..` 越界。
- 构建产物统一输出到仓库根目录的 `build/<id>/`（已在 `.gitignore` 中忽略），不得提交 `.wlm`、`.o`、`.bin`、`.zip` 等二进制文件。

## 4. `plugin.json` 清单规范

使用 UTF-8 无 BOM 编码，`schema` 固定为 `"m6ga.plugin/v1"`：

| 字段 | 必填 | 规则 |
|---|---|---|
| `schema` | 是 | 固定 `"m6ga.plugin/v1"` |
| `id` | 是 | 与目录名一致，匹配 `^[a-z0-9][a-z0-9_-]{0,14}$` |
| `version` | 是 | 语义化版本号（如 `"0.1.0"`） |
| `kind` | 是 | 固定 `"portable"` |
| `target` | 是 | 固定 `"portable"` |
| `maintainers` | 是 | 非空数组，每项为 GitHub `@handle`（如 `["@Ran-ying"]`） |
| `entry` | 是 | 唯一主入口源文件（如 `"src/module.c"`） |
| `required` | 是 | 必需能力位掩码十六进制字符串（如 `"0x370000"`） |
| `optional` | 是 | 可选能力位掩码十六进制字符串（如 `"0x0"`） |
| `sources` | 否 | 附加源文件相对路径数组，默认 `[]` |
| `includes` | 否 | 头文件搜索目录相对路径数组，默认 `[]` |
| `feature_id` | 否 | 稳定功能标识（如 `"org.m6ga.lang_switch"`） |
| `requires` | 否 | 依赖的 Port 服务名称数组，默认 `[]` |
| `provides` | 否 | 提供的服务名称数组，默认 `[]` |
| `conflicts` | 否 | 互斥插件 ID 数组，默认 `[]` |
| `switch` | 否 | 菜单总控开关元数据（`id`/`name_zh`/`description`/`default`/`group`） |
| `menu` | 否 | 扩展菜单附加元数据 |
| `always_keep` | 否 | 布尔值，是否在首启整理中始终保留 |
| `simd` | 否 | 布尔值，默认 `false` |
| `optimize` | 否 | 优化级别字符串，默认 `"2"` |

完整可复制模板见 [docs/PLUGIN_TEMPLATE.md](docs/PLUGIN_TEMPLATE.md)。

## 5. `README.md` 必填章节

每个 `plugins/<id>/README.md` 必须包含以下五个二级标题：

1. `## 维护者`：列出与 `plugin.json` 中 `maintainers` 完全一致的每一个 `@handle`。
2. `## 支持环境与依赖`：支持的机型、机身固件版本、最低 `M6GA-Fenestra` 版本、依赖的 Port 服务与已知限制。
3. `## 功能与使用`：分别写明**扩展功能菜单里的开关**、**选择内容对应的原厂菜单路径与 `i` 菜单入口**（如因 Port 未就绪暂阻塞须如实标注）、操作方法、资源/配置路径及停用/回滚方式。
4. `## 测试记录`：分别记录宿主机单测与真机实测结果（冷启动、关机唤醒、总开关关闭回滚、卡槽）。
5. `## 更新日志`：按版本倒序记录，格式 `### vX.Y.Z (YYYY-MM-DD)`。

## 6. Portable EL0 接口边界

`M6GA-Fenestra` v0.4.x（Milestone 2A + 2B + 3A）当前提供的 Z6III C2.01 扩展与便携服务如下：

- **核心扩展服务（6 项）**：`z63.menu`、`z63.gate`、`z63.font`、`z63.file`、`z63.card_config`、`z63.callback`
- **便携业务服务（17 项）**：
  - `camera.system.language` v1、`camera.display.grid` v1、`camera.photo.wav_shutter` v2、`camera.video.orientation` v1
  - `camera.power.status` v1、`camera.exposure.highlight` v1、`camera.af.subjects` v1、`camera.af.prefer` v1
  - `camera.ui.theme` v1、`camera.audio.record` v1、`camera.photo.finish` v1、`camera.photo.log` v1
  - `camera.display.scene` v1、`camera.stabilizer.guide` v1、`camera.video.quality` v1、`camera.video.prores` v1
  - `module.memory` v1（仅 `QUERY` 返回内存池统计；`BORROW` 返回 `FX_CAPABILITY`）

## 7. 编译、校验与验收清单

```sh
# 1. 校验单个插件清单与 README.md
python3 -B scripts/build_plugin.py <id>

# 2. 编译单个插件（生成 build/<id>/<id>.wlm 与 <id>.manifest.json）
FENESTRA_SDK_DIR=../M6GA-Fenestra make plugins PLUGINS=<id>
#    或直接进入插件目录使用独立 Makefile：
#    make -C plugins/<id> validate test build FENESTRA_SDK_DIR=/path/to/M6GA-Fenestra

# 3. 校验 PR 只改了单个插件目录
python3 -B scripts/build_plugin.py --check-pr main

# 4. 仓库测试与公开导出脱敏检查
make test && make check
```

提交 PR 前请确认：

- [ ] PR 仅改动 `plugins/<id>/` 内部文件（无共享文件或跨插件修改）
- [ ] `plugin.json` 与 `README.md` 通过 `make validate`
- [ ] 遵守 [AGENTS.md](AGENTS.md) §0：扩展功能菜单仅放功能开关，所有选择内容均进入原厂菜单（及对应 `i` 菜单）
- [ ] 已使用匹配版本的 `M6GA-Fenestra` 独立编译通过
- [ ] 真机已验证核心功能、冷启动、关机与快速热重启、关闭总开关回滚
- [ ] 通过 `make check`（无密钥、无固件、无个人路径、无二进制文件）
