# AI 模型切换（ai_model_switch）

Nikon Z6III（C2.01）IPU 主体识别模型切换插件，默认关闭。插件负责主体到 IPU 槽位映射、版本循环、模型文件名、状态机与菜单交互。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 依赖服务：`service:camera.ai.model` v1、`service:camera.plugin.callback` v1、`service:z63.menu` v1（原厂 AF 列表使用 Menu2）。
- 冲突插件：无
- 只使用 Port 受控读卡与 IPU 内存服务。权重和生成表仅限本地使用，不随插件源码发布。没有机身闪存或 NVM 写入。

## 功能与使用

在 `设定 › 扩展功能 › 对焦与模型` 打开 `AI 对焦模型`。总开关默认关闭。相机原有的主体列表选择侦测对象，机身没有选择模型版本的控件，因此模型选择使用同一列表内的 `AI 识别模型` 行。照片拍摄菜单和照片 i 菜单进入 AF 主体侦测选项，视频拍摄菜单进入 AF 主体侦测选项中的主体侦测。三处共用 `FX_Z63_MENU_PLACE_NATIVE_AF_ROW`，原有主体选择和返回操作保留。实际机身交互待验收。

- 选择与拍摄主体对应的一项，例如 `鸟类 V10`。模型行不改机身的侦测对象。每次先恢复原厂，再尝试应用一个模型。星号标记最近一次确认的选择。选 `原厂模型`、关闭总开关或收到回滚请求时，调用 `restore_all`。恢复失败时停止切换。
- 把和本次构建配套的文件放在同一张卡的 `FENESTRA/MODELS/` 下。优先读 A 盘，遇到 I/O 错误再尝试 B 盘。新版五文件布局仅使用原名。旧版布局还允许与校验值匹配的兼容文件名。
- 新版五文件为 `PCNNP700.BIN`、`PCNNP740.BIN`、`BIRDFIND.BIN`、`PCNNP750.BIN` 和 `PCNNP754.BIN`。鸟类检测使用既有 V3 传输字段和本次生成的校验值。当前只接入检测阶段，不加载 `BIRDEXAM.BIN`，也不改变镜头控制或合焦判定。
- 完整配套包需同时安装 `FENESTRA/MODELS/` 目录。单独安装插件时需另备匹配的权重，单独复制 WLM 或 BOOTPKG.BIN 不会补齐模型。每次只读取所选主体的文件。
- 若显示「原厂模型(MODELS读取失败)」，检查两张卡上的配套文件，补齐后重新选择该主体。若显示「原厂模型(加载失败)」，检查插件与权重版本是否匹配。若显示「原厂模型(恢复失败)」，当前状态无法确认，列表不标星，先重选原厂模型再切换。
- 旧八文件布局仍支持鸟类 V2、V3、V3_CAL 和 V4。两套鸟类文件请分目录构建。缺少本地布局表的构建不显示模型选择行，并拒绝加载。独立编译产物名为 `ai_model_switch.wlm`，打包短名为 `aimodels.wlm`。使用静态目录包时须重新打包 `BOOTPKG.BIN`。

## 测试记录

- v0.1.2 使用合成五文件表逐项模拟两盘均读取失败、补齐后重选及恢复失败。检查回退时仅原厂标星、重试成功时仅新模型标星、恢复失败时无选中项，重新恢复成功后清除错误。真机双卡安装与识别效果待测。
- 宿主机运行 `python -B -m unittest discover -s plugins/ai_model_switch/tests -v`。设置 `FENESTRA_SDK_DIR` 后可同时验证原生列表事件、错句柄、越界、双盘回退、原厂恢复、`FX_EVENT_STOP` 干净停机退出、加载失败标签提示和无表拒绝。
- 历史验证（v0.1.2 之前）：本地生成五文件布局后已通过独立编译和 QEMU 冷启动，确认仅启用本插件时开关和原生列表均已注册。五份文件经 Port 宿主机模拟内存加载、读回并恢复原厂。真机仍需验证原生交互、识别率、合焦及休眠唤醒。

## 更新日志

### v0.1.2 (2026-12-30)

- [fixed] 区分模型文件读取失败、加载失败和恢复原厂失败。恢复结果不确定时取消选中标记，保留停机回滚状态。
- [compat] 补充原厂菜单服务依赖和 V10 五文件安装说明，统一开关名称为「AI 对焦模型」。
- [fixed] 处理 `FX_EVENT_STOP`：在停机阶段先恢复已激活或切换中的自定义模型（`restore_all`）、解除回调绑定并发送 `FX_LIFE_FINISH`，避免热启返回 `FX_STALE`。
- [added] 支持五文件布局。照片、视频和照片 i 菜单共享已校验模型列表。
- [fixed] 按文件表映射主体和模型版本，修正原生列表使用档位序号导致的错误选择。
- [compat] 设置 `FENESTRA_SDK_DIR`、`FENESTRA_Z63_ORIGINAL` 和 `FENESTRA_AI_MODELS_DIR` 后运行 `make -C plugins/ai_model_switch build`。配套 Port 的 `host/z63_ai_layout.py` 校验目标原件、5 个槽位和 5 或 8 个本地模型，生成表仅保留在构建目录。无表构建仍拒绝切换。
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
