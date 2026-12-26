# M6GA-Plugins 仓库规范 v1

适用范围为基于 `M6GA-Fenestra` v0.4.x（ABI 3）的 Nikon Z6III C2.01 Portable（EL0）WLM 插件。

## 1. 核心原则

1. **`main` 只收已验收插件**：未经独立编译、规范检查与真机验证的插件留在开发分支，不得直接合入 `main`。
2. **一插件一文件夹**：每个插件完全自包含于 `plugins/<id>/`，禁止跨插件引用或依赖开发者本机路径。
3. **单一文档**：每个插件目录内**只维护一个 `README.md`**，必须包含维护者（GitHub `@handle`）、支持环境与依赖、功能与使用、测试记录和更新日志。
4. **仅限 Portable（EL0）**：插件只能通过 SDK 公开接口与 Port 授权的服务工作，禁止写机身闪存/NVM、禁止原生代码注入。
5. **原生菜单与 i 菜单体验优先（零割裂感）**：凡是机身原厂已有对应语义位置的摄影/拍摄功能，**必须优先接入原厂对应菜单页与 i 菜单（快捷菜单）**，不得凭空新增割裂的入口。例如：预拍摄（`raw_precapture`）须同时在**普通「图像品质」菜单与 i 菜单画质选择页**可用；视频录制档位/格式（`opengate` / `nraw_tier` / `r3d_ne`）须接入原厂视频「文件类型」页与视频 i 菜单条；AI 主体侦测模型（`ai_model_switch`）须接入原厂照片/视频 AF 主体侦测页与照片 i 菜单；快门声（`shutter`）须接入原厂「相机声音 › 类型」。仅当功能确实无原厂对应位置（如调试桥、格卡保护、配置管理、字体/主题）或运行在尚未提供该原厂页挂钩的旧版 Port 上时，才回退到「设定 › 扩展功能」分类页，并在插件 `README.md` 中如实写明原厂挂载位置与降级行为。
6. **问号 `?` 详情说明通俗易懂（尼康风格）**：每个插件的 `plugin.json`（`menu.help_zh` / `menu.help_en`）以及通过 `z63_menu2_register` 注册的每一行菜单项，**都必须填写 `?` 详情说明**。表述须参考尼康原厂帮助文案风格：简短、直白、告诉普通用户“这个功能能帮你拍出什么效果”，避免生僻缩写与内部术语（如不要写 `EL0`、`FDBG v2`、`暗电流控制`），且 UTF-16 长度须控制在 **30 字符以内**（兼容原厂 LCD 单行显示与 `menu2` 校验上限，底座槽位 `FX_Z63_MENU2_HELP_UTF16 = 48`）。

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
| `menu` | 否 | 扩展菜单附加元数据（含 `help_zh` / `help_en`，须通俗易懂、尼康风格、≤30 UTF-16 字符，供 `?` 键显示） |
| `always_keep` | 否 | 布尔值，是否在首启整理中始终保留 |
| `simd` | 否 | 布尔值，默认 `false` |
| `optimize` | 否 | LLVM 优化级别字符串（`"2"`、`"s"`、`"z"`），默认 `"2"` |
| `native_stack_bytes` | 否 | WLM v3 RTOS worker 栈字节数，范围 `32768..8388608`，4 KiB 页对齐 |
| `user_stack_bytes` | 否 | WLM v3 EL0 模块栈字节数，范围 `4096..8388608`，4 KiB 页对齐 |
| `period_ms` | 否 | 空闲轮询周期建议值（ms），范围 `8..5000` |
| `budget_ms` | 否 | 单 tick 预算建议值（ms），范围 `10..2000` |
| `card_stem` | ID 超过 8 位时必填 | FAT32 打包短名，使用 1 到 8 位小写字母、数字、下划线或短横线，以字母或数字开头。超过 8 位的插件 ID 需指定短名。 |
| `min_port_version` | 否 | 最低兼容 Port 版本（SemVer，如 `"v0.4.0-alpha.4"`）；打包进 `.wlm` 扩展头，旧 Port 拒绝加载并提示所需版本 |

完整可复制模板见 [docs/PLUGIN_TEMPLATE.md](docs/PLUGIN_TEMPLATE.md)。

## 5. `README.md` 必填章节

每个 `plugins/<id>/README.md` 必须包含以下五个二级标题：

1. `## 维护者`：列出与 `plugin.json` 中 `maintainers` 完全一致的每一个 `@handle`。
2. `## 支持环境与依赖`：支持的机型、机身固件版本、最低 `M6GA-Fenestra` 版本、依赖的 Port 服务与已知限制。
3. `## 功能与使用`：菜单入口（**写明原厂菜单位置与 i 菜单入口；若因无原厂位置或旧 Port 回退至「设定 › 扩展功能」分类页，须说明原因与降级行为**）、操作方法、资源/配置路径及停用/回滚方式。
4. `## 测试记录`：分别记录宿主机单测与真机实测结果（冷启动、关机唤醒、总开关关闭回滚、卡槽）。
5. `## 更新日志`：按版本倒序记录，格式 `### vX.Y.Z (YYYY-MM-DD)`。

## 6. Portable EL0 接口边界

`M6GA-Fenestra` v0.4.x（ABI 3）当前提供的 Z6III C2.01 扩展与便携服务如下（按仓库 32 个插件实际依赖汇总）：

- **基础与核心扩展服务**：`card.files`、`camera.card.config`、`camera.assets.font`、`camera.plugin.callback`、`z63.menu`、`z63.gate`、`z63.font`、`z63.file`、`z63.card_config`、`z63.callback`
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
- [ ] 已使用匹配版本的 `M6GA-Fenestra` 独立编译通过
- [ ] 存在原厂对应位置的功能已接入原生菜单与 **i 菜单**（双端同步、无割裂感；如暂回退至扩展功能分类页已在 `README.md` 如实注明）
- [ ] 真机已验证核心功能、原厂菜单与 i 菜单一致性、冷启动、关机与快速热重启、关闭总开关回滚
- [ ] 通过 `make check`（无密钥、无固件、无个人路径、无二进制文件）
