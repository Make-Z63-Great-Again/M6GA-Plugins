# AI 模型切换（ai_model_switch）

Nikon Z6III（C2.01）IPU 主体识别模型切换插件，默认关闭。插件负责主体到 IPU 槽位映射、版本循环、模型文件名、状态机与菜单交互。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 依赖服务：`service:camera.ai.model` v1、`service:camera.plugin.callback` v1
- 冲突插件：无
- 闪存 / NVM：不写入；模型权重不入仓，支持放置于 `A:\FENESTRA\MODELS\` 或 `B:\FENESTRA\MODELS\`（默认优先 `A:`，遇 `FX_IO` 自动回退尝试 `B:` 与兼容文件名；若底层 Port 的 `camera.ai.model` 服务限制单盘符，需同步在 Port 侧放开 `B:\`）

## 功能与使用

- 菜单位置（`z63.menu` v3）：
  - `设定 › 扩展功能 › 对焦与模型 › AI 模型切换`：仅 ON/OFF 总开关（`ai_model.gate`）
  - `照片拍摄菜单 › AF 主体侦测选项 (2:0x0092) › AI 识别模型`：`INSERT_ROW` + `PAGE_HOOK`（配合 Port `ai_model_bridge.c`）
  - `视频拍摄菜单 › AF 主体侦测选项 (2:0x016A) › AI 识别模型`：`INSERT_ROW`
  - `自定义设定菜单 › 调用拍摄功能 › 主体侦测 (2:0x0266) › AI 识别模型`：`INSERT_ROW`
- `make pack` 使用 FAT32 短文件名 `FENESTRA/PLUGINS/aimodels.wlm`。独立构建仍生成 `ai_model_switch.wlm`。
- 功能说明：
  - 支持人物 / 动物 / 鸟类 / 车辆 / 飞机（槽位 `754`）的版本切换与恢复原厂（鸟类支持 `V2` / `V3` / `V3_CAL` / `V4` 循环）。
  - 盘符前缀通过 `ai_build_apply_on_drive()` / `ai_model_path_ok()` 统一处理，支持 `A:\` 与 `B:\`（大小写不敏感并归一化为大写），拒绝其他盘符及 `..` 路径逃逸。
  - 状态文案针对 `754` 飞机槽位显示 `飞机(754) / 原厂`、`飞机(754) / 优化` 及 `飞机(754)模型不可用，保留原厂`。
  - 真实规格表 `ai_models_layout.h` 由 `host/z63_ai_layout.py` 在本地构建时生成，不提交到本仓库；未提供时自动按 fail-closed 占位编译，拒绝执行任何 `apply`，并在界面显示中文提示 `未内置布局表，无法切换模型`。
- 回滚：收到 `FX_Z63_CB_AI_ROLLBACK` 或切回原厂时调用 `restore_all`。

## 测试记录

- 宿主机测试：`python -B -m unittest discover -s plugins/ai_model_switch/tests -v`（覆盖清单/README/无越界校验、合成布局表下 `ai_models_policy.c` 映射/循环/`A:` 与 `B:` 动态盘符与非法盘符或 `..` 拦截/`754` 飞机槽位提示、缺失布局表 fail-closed 与中文提示测试）
- 构建校验：`python -B scripts/build_plugin.py ai_model_switch --compile`（通过，portable EL0，`required=0x310000`；未附带本地 `ai_models_layout.h`，按 fail-closed 占位编译）
- 待扩展 Port / 真机验证：Nikon Z6III C2.01 上配合提供 `camera.ai.model` 的 Port 与本地生成的 `ai_models_layout.h` 验证模型检测、切换与回滚。

## 更新日志

### 未发布

- [compat] 设置 `FENESTRA_SDK_DIR`、`FENESTRA_Z63_ORIGINAL` 和 `FENESTRA_AI_MODELS_DIR` 后运行 `make -C plugins/ai_model_switch build`。配套 Port 的 `host/z63_ai_layout.py` 校验目标原件、5 个槽位和 8 个本地模型，生成表仅保留在构建目录。无表构建仍拒绝切换。
- [fixed] 只接受 A、B 盘模型目录内的单个模型文件。新版 Port 在 APP_READY 后按请求盘符只读打开，校验第二次读取的数据，失败回退仍需真机验证。

### v0.1.1 (2026-12-26)

- 修复空轮询、异步恢复和异常回调处理，恢复失败时不再沿用旧模型文件名。
- 新增 `ai_build_apply_on_drive()`、`ai_drive_valid()`、`ai_model_path_ok()`，统一支持 `A:\` / `B:\` 动态盘符前缀（归一化大写），拒绝非法盘符与 `..` 逃逸；`module.c` 在 `FX_IO` 时依次尝试 `A:` / `B:` 与兼容文件名。
- 新增 `ai_models_layout_present()`、`ai_slot_status_prefix()`、`ai_slot_unavailable_hint()`，为 `754` 飞机槽位与缺失 `ai_models_layout.h` 状态补齐简洁中文提示。

### v0.1.0 (2026-12-26)

- 迁入并适配 `m6ga.plugin/v1` 规范与自包含结构。
- 内联 `include/fenestra_z63_sdk.h`（`camera.plugin.callback` v1 对齐 `M6GA-Fenestra` v0.4.0-alpha.3，`camera.ai.model` v1 对齐 `dev-all-features-20261224`）。
- 对缺失的本地生成表 `ai_models_layout.h` 增加 `__has_include` fail-closed 保护，并在 `tests/` 内置合成表验证策略逻辑。
- 服务依赖统一使用 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机测试。
