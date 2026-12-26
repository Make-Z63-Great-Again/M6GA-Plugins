# AGENTS.md — M6GA-Plugins

本文件对本仓库所有目录生效，用于指导 AI Agent 在开发、审查、整合或提交插件前按顺序阅读仓库规范文档并遵守硬约束。

## 1. 必读文档（动手前先读完）

按以下顺序阅读，不要只看构建脚本或单个源文件就做假设：

1. [README.md](README.md)：仓库定位、核心规则与常用命令。
2. [CONTRIBUTING.md](CONTRIBUTING.md)：**仓库规范 v1**（`main` 准入门槛、一插件一目录、零冲突 PR、`plugin.json` 字段、`README.md` 五个必填章节、Portable EL0 服务边界、验收清单）。
3. [docs/PLUGIN_TEMPLATE.md](docs/PLUGIN_TEMPLATE.md)：新建插件的 `plugin.json`、`README.md`、`Makefile` 标准模板。
4. [.github/pull_request_template.md](.github/pull_request_template.md)：PR 提交前自查清单。
5. [.github/CODEOWNERS](.github/CODEOWNERS)：根目录治理文件与已合入 `main` 插件的维护者归属。
6. [Makefile](Makefile) 与 [scripts/build_plugin.py](scripts/build_plugin.py)：实际强制执行的校验、编译、`release.json` 生成与 `--check-pr` 范围检查逻辑。
7. [EXCEPTIONS.md](EXCEPTIONS.md)、[NOTICE](NOTICE)、[LICENSE](LICENSE)：许可证与摄影用途额外许可。

> 若涉及与底座的 ABI / 服务接口对齐，还需同步阅读配套仓库 `M6GA-Fenestra` 根目录的 `AGENTS.md` 与 `docs/dev/MODULE-SERVICES.md`。

## 2. 阅读单个插件的顺序

检查或修改 `plugins/<id>/` 时，按以下顺序阅读：

1. `plugins/<id>/plugin.json`（清单、能力位、`requires`/`conflicts`、WLM v3 栈与调度参数、`switch` 默认开关）
2. `plugins/<id>/README.md`（插件目录内**唯一**文档：维护者、支持环境与依赖、功能与使用、测试记录、更新日志）
3. `plugins/<id>/Makefile`（插件独立校验/测试/构建入口）
4. `plugins/<id>/include/`（私有头与 `port_*.h` 服务 ABI 契约）
5. `plugins/<id>/src/module.c` 及 `src/` 下其他源码（注意区分 `fxhost` 协作栈模式与原生 `raw` 模式）
6. `plugins/<id>/tests/`（宿主机单元测试）

## 3. 硬约束

1. **一插件一目录，禁止跨插件依赖**：每个插件完全自包含于 `plugins/<id>/`，禁止引用其他插件目录或本机绝对路径。
2. **单文档规范**：每个插件目录内只能维护唯一一份 `README.md`，必须包含 `## 维护者`、`## 支持环境与依赖`、`## 功能与使用`、`## 测试记录`、`## 更新日志` 五个二级标题，且列出 `plugin.json` 中的全部 `@handle`。
3. **零冲突 PR 约束**：插件 PR 分支命名为 `plugin/<id>` 或 `plugin/<id>/<topic>`，**只能修改 `plugins/<id>/` 内部文件**；不得同时改动多个插件或根目录共享文件（`release.json`、`Makefile`、`scripts/`、`tools/`、`CONTRIBUTING.md` 等），除非是维护者打 `infra` 标签的基建 PR。
4. **仅限 Portable EL0**：插件只能通过 SDK 公开接口和 Port 授权服务工作；**绝不写机身 Flash/NOR/NAND/NVM，不写实体 SD 卡，不做原生代码注入**。
5. **新功能默认关闭**：`plugin.json` 中 `switch.default` 保持 `false`（除非仓库明确批准）。
6. **真机验收门槛**：`main` 只收已完成独立编译、规范检查与真机验证的插件；宿主机通过不等于真机已验证，汇报时必须区分“已测”与“未测”。
7. **公开仓库卫生**：每次提交前必须通过 `tools/check_public_export.py`（0 违规）。严禁提交 `build/`、`.wlm`、`.bin`、`.o`、`__pycache__/`、`*.pyc`、固件镜像、密钥或个人本机路径。
8. **原生菜单与 i 菜单优先**：凡是原厂已有对应位置的摄影/拍摄功能（如预拍摄画质、视频格式/档位、AF 主体侦测、快门声），必须优先接入原厂对应菜单页与 **i 菜单**，保持双端一致、零割裂感，不得凭空新增位置；无原厂对应位置或旧 Port 不支持时才允许回退「设定 › 扩展功能」并在 `README.md` 注明。
9. **问号 `?` 说明通俗易懂**：`plugin.json` 的 `menu.help_zh` / `menu.help_en` 及源码 `z63_menu2_register` 注册的每一行都必须提供简短直白的尼康风格 `?` 说明（≤30 UTF-16 字符，避免内部术语），让小白一眼看懂功能效果。
10. **不自行 push**：默认只做本地提交，推送由维护者确认。

## 4. 常用命令与环境变量

工具路径一律通过环境变量传入，不得写死进仓库：

| 变量 | 用途 |
| --- | --- |
| `FENESTRA_SDK_DIR` | `M6GA-Fenestra` SDK 目录（含 `fenestra.py` 与 `include/fenestra_sdk.h`） |
| `FENESTRA_LLVM_BIN` | LLVM 工具链目录（`clang`、`ld.lld`、`llvm-nm`、`llvm-objcopy`） |

```sh
# 校验全部插件清单与 README.md
make validate

# 校验单个插件、跑宿主机测试、单独编译
make -C plugins/<id> validate test build FENESTRA_SDK_DIR=/path/to/M6GA-Fenestra

# 运行仓库规范测试与全部插件宿主机测试
make test

# 公开导出脱敏检查（提交前必跑）
make check

# 校验 PR 是否只改动单个 plugins/<id>/ 目录
python3 -B scripts/build_plugin.py --check-pr main

# 维护者发版时从 plugins/*/plugin.json 重新生成 release.json
make release-json
```

## 5. WLM v3 性能与栈字段说明

`scripts/build_plugin.py` 额外校验并透传以下可选字段（注意同步更新 `CONTRIBUTING.md` §4 文档）：

- `native_stack_bytes`：RTOS worker 栈，范围 `32768..8388608`，4 KiB 页对齐。
- `user_stack_bytes`：EL0 模块栈，范围 `4096..8388608`，4 KiB 页对齐（`fxhost` 插件业务跑在自身 `.bss` `FXH_STACK_BYTES` 上，硬件 EL0 栈仅跑 trampoline；修改前须先实测函数栈帧，**不得盲缩 `FXH_STACK_BYTES`**）。
- `period_ms`：空闲轮询周期建议值，范围 `8..5000`（主动请求期间不等待该周期；低频配置插件可用 `100`，实时/热路径/调试桥按需保留 `33` 或更低）。
- `budget_ms`：单 tick 预算建议值，范围 `10..2000`。
- `min_port_version`：可选，最低兼容 Port SemVer（如 `"v0.4.0-alpha.3"`），写入 `.wlm` 扩展头偏移 `160..167`（`FX_MODULE_HEADER_FLAG_MIN_PORT = 1<<2`）；旧 Port 会拒绝加载并提示所需最低版本。
- `optimize`：LLVM 优化级别（`"2"`、`"s"`、`"z"`）。热路径/像素/追踪/调试桥插件建议保留 `"2"`，无热路径的轻量壳插件可用 `"z"` 缩小 `.wlm` 体积。

## 6. 当前插件索引（32 个，以 `release.json` 与各目录 `plugin.json` 为准）

| 插件 ID | 版本 | 分组 | 配置（优化 / 栈 native·user / 周期） | 名称 | 状态备注 |
| --- | --- | --- | --- | --- | --- |
| `af_overlay` | `0.2.0` | af | `-Oz` / 32K·12K / 33ms | 单点 AF 主体叠加 | 待真机验收 |
| `ai_model_switch` | `0.1.1` | af | `-O2` / 32K·12K / 100ms | AI 模型切换 | 待真机验收 |
| `battery_guard` | `0.1.0` | system | `-O2` / 32K·12K / 100ms | 电池防护 | 待真机验收 |
| `blacklevel` | `0.1.0` | video | `-Oz` / 32K·12K / 100ms | 黑电平序列 | 待真机验收 |
| `burst_c40` | `0.1.1` | capture | `-Oz` / 32K·12K / 100ms | C40 连拍 | 待真机验收 |
| `cfgmenu` | `0.1.0` | system | `-O2` / 32K·12K / 100ms | 配置菜单 | 待真机验收 |
| `compose` | `0.1.0` | video | `-Oz` / 32K·12K / 33ms | 构图辅助 | 待真机验收 |
| `debug_bridge` | `0.3.1` | debug | `-O2` / 64K·64K / 8ms | 调试桥 | 待真机验收（需确认 Port 新原语对齐） |
| `desqueeze` | `0.1.0` | video | `-O2` / 32K·12K / 100ms | 变形反挤压监看 | 待真机验收 |
| `facereg` | `0.4.0` | focus | `-O2` / 32K·8K / 33ms | 人脸登记 | 待真机验收（`fxhost`） |
| `fn3` | `0.1.0` | controls | `-O2` / 32K·12K / 33ms | Fn3 自定义控制 | 待真机验收 |
| `grid_unlock` | `0.1.0` | assist | `-Oz` / 32K·8K / 100ms | 参考线解锁 | `main` 已登记 `CODEOWNERS`（`fxhost`） |
| `guide` | `0.2.2` | assist | `-Oz` / 32K·8K / 33ms | 手持辅助 | 待真机验收（`fxhost`） |
| `gyro_sidecar` | `0.2.1` | video | `-O2` / 32K·16K / 33ms | 动作数据导出 | 待真机验收 |
| `hlrange` | `0.2.0` | photo | `-Oz` / 32K·8K / 100ms | 高光测光扩展 | 待真机验收（`fxhost`） |
| `lang_switch` | `0.1.0` | system | `-Oz` / 32K·8K / 100ms | 语言切换 | `main` 已登记 `CODEOWNERS`（`fxhost`） |
| `nlog_nr` | `0.1.0` | video | `-O2` / 32K·12K / 100ms | N-Log 高 ISO 降噪 | 待真机验收 |
| `nraw_tier` | `0.3.0` | video | `-Oz` / 32K·12K / 100ms | N-RAW 档位 | 待真机验收 |
| `opengate` | `0.2.0` | video | `-O2` / 32K·12K / 100ms | N-RAW/H.265 开放式画幅 | 待真机验收 |
| `photo_enhance` | `0.1.0` | photo | `-O2` / 32K·12K / 33ms | 照片增强 | 待真机验收 |
| `photo_look` | `0.1.0` | photo | `-O2` / 32K·8K / 33ms | 照片风格 | 待真机验收（`fxhost`） |
| `photo_tools` | `0.1.2` | photo | `-O2` / 32K·16K / 33ms | 照片画幅与格式 | 待真机验收 |
| `pixel_shift` | `0.1.0` | photo | `-O2` / 32K·16K / 33ms | 像素变化合成 | 待真机验收 |
| `r3d_ne` | `0.1.0` | video | `-Oz` / 32K·12K / 100ms | R3D NE | 待真机验收 |
| `raw_precapture` | `0.1.0` | capture | `-Oz` / 32K·12K / 100ms | 高速连拍 RAW | 待真机验收 |
| `recfx` | `0.3.0` | video | `-Oz` / 32K·8K / 33ms | 录音处理 | 待真机验收（`fxhost`） |
| `safe_format` | `0.1.0` | system | `-Oz` / 32K·12K / 100ms | 格卡保护 | 待真机验收 |
| `shutter` | `0.3.0` | assist | `-Oz` / 32K·8K / 33ms | 快门声 | `main` 已登记 `CODEOWNERS`（`fxhost`） |
| `theme` | `0.4.0` | system | `-Oz` / 32K·8K / 33ms | 显示风格与中文字体 | 待真机验收（`fxhost`） |
| `video_color_lut` | `0.1.3` | video | `-O2` / 32K·24K / 33ms | 视频色彩 LUT | 待真机验收 |
| `vidrate` | `0.1.1` | video | `-Oz` / 32K·8K / 100ms | 录像码率 | 待真机验收（`fxhost`） |
| `vorient` | `0.1.0` | video | `-Oz` / 32K·8K / 33ms | 视频方向数据 | `main` 已登记 `CODEOWNERS`（`fxhost`） |

> 变更插件元数据后，请以各插件 `plugin.json` 与 `README.md` 为准；维护者发版时运行 `make release-json` 更新 `release.json`。
