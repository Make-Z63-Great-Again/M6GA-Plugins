# 显示风格与中文字体（theme）

整合原 `theme`（`.Z6T` 界面风格）与 `zh_font`（`FONTS/ZH_CN.HIF` 中文字体）的单一可移植插件（`theme.wlm`），仅在内存中替换 Nikon Z6III（C2.01）的界面图标、配色、字体、布局、背景图与简体中文字体，不写闪存 / NVM。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 依赖服务：
  - `card.files`（读取 `THEMES/*.Z6T` 与 `FONTS/ZH_CN.HIF`，写入日志与降级配置）
  - `camera.ui.theme` v1（`.Z6T` 事务应用、校验与卸载自动回滚）
  - `camera.assets.font` v1（`ZH_CN.HIF` 分配、写入、校验、发布与恢复）
  - `camera.card.config` v1（可选，持久化到 path 2；缺失时回退到 `THEME.CFG`）
  - `z63.menu` v2（系统分类 5 行菜单）
- 冲突插件：`zh_font`（已整合进本插件，避免双插件同时修改字体表导致冲突或回滚错乱）
- **合并依据与底座适配说明**：
  - 使用 `camera.assets.font` 处理字体，旧回调不参与恢复。
  - `camera.assets.font` v1 可直接通过 `fxhost` 打开与调用（无 `z63.gate` 依赖）。
  - 针对 `z63_font_runtime.c` 中 `FX_Z63_FONT_FILE_SIZE` 恒返回 `0` 且 `FX_Z63_FONT_FILE_READ` 忽略偏移的已知行为，本插件改用 `card.files`（`fxh_open` / `fxh_size` / `fxh_seek` / `fxh_read`）读取并校验 `FONTS/ZH_CN.HIF`，再通过 `ALLOC` / `WRITE`（≤512 B）/ `PREPARE` / `CLEAN` / `PUBLISH` 发布。

## 功能与使用

> **菜单职责边界（`AGENTS.md` §0）**：显示风格与中文字体选择已迁出扩展功能菜单，声明于 `FXH_PLACE_NATIVE_SETUP`（原厂 Setup 菜单 `FX_PORT_SETUP_ID`）；`cat_*` 仅放 ON/OFF 总开关。**原厂无直接对应控件说明（§0.3 例外）**：Z6III 原厂固件无界面主题与自定义字体选项，挂于 Setup 菜单为最接近位置。待配合新 Port 真机回归验收。

- 插件放置：`FENESTRA/PLUGINS/theme.wlm`
- 资源文件：
  - 界面风格：`A:\FENESTRA\THEMES\*.Z6T`（最多识别 16 个，使用 `z6iii-theme-loader` 的 `pc/z6theme.py` 制作）
  - 中文字体：`A:\FENESTRA\FONTS\ZH_CN.HIF`（使用者自备，仓库与安装包均不附带字体文件）
- 菜单位置：原厂设定菜单（`FXH_PLACE_NATIVE_SETUP`）› **显示风格**（共 5 行）：
  - `风格: <名称>`：按 OK 循环切换风格（转一圈回到 `Nikon 默认`），停止按键约 1.2 秒后生效
  - `中文字体: 开启 / 关闭`：按 OK 独立开关 `FONTS/ZH_CN.HIF`
  - `重新读取`：按 OK 重新扫描 `THEMES/` 并刷新字体状态
  - `状态: ...`：显示风格应用状态
  - `字体: ...`：中文字体状态（`未启用` / `已加载` / `主题优先` / `未找到 ZH_CN.HIF` / `缓存已满` / `文件损坏` / `需要新版 Port` 等）
- **`.Z6T` 主题与 `ZH_CN.HIF` 优先级规则**：
  - `.Z6T` 主题内的字体槽位**优先于** `ZH_CN.HIF`（仅覆盖 `.Z6T` 声明的槽位）；若 `.Z6T` 不含字体段或未覆盖槽位 2（简体中文），`ZH_CN.HIF` 保持生效。若 `.Z6T` 覆盖槽位 2，字体状态行显示 `主题优先`。
  - 在已应用含字体 `.Z6T` 主题时开关 `ZH_CN.HIF`，插件会先 `revert` 当前主题、再发布/还原 `ZH_CN.HIF`、最后重新应用该主题，保证 `camera.ui.theme` 的 `font_home` 基准表始终一致。
  - 启动时先按配置协调 `ZH_CN.HIF`，再应用已保存的 `.Z6T` 主题；若 Port 已通过默认 `autoload` 加载 `ZH_CN.HIF`，插件直接复用现有句柄，不重复占用缓存槽位。
- **配置兼容**：
  - 保存于 `camera.card.config` path 2（缺失时回退 `THEME.CFG`）。
  - 兼容旧版 12 字节格式 `{CFG_MAGIC, theme_key, ~theme_key}`；扩展为 24 字节 `{CFG_MAGIC, theme_key, ~theme_key, ZH_CFG_MAGIC, zh_on, ~zh_on}`。
  - 从旧版 12 字节配置升级且尚未手动切换字体开关时，仅展示 Port 当前真实字体状态，不强行覆盖 Port 的 `autoload` 行为。
- 停用与回滚：
  - 退出 / 停用时，`camera.ui.theme` 由 Port 自动还原原厂界面；若本次会话由本插件发布了 `ZH_CN.HIF`，插件退出时调用 `PORT_FONT_RESTORE`（并尝试非致命 `FREE`）回滚，且不覆盖已保存配置。
- 日志：`A:\FENESTRA\THEME.LOG`（每 8 次风格切换自动重置避免占满）。

## 测试记录

- 构建校验：`python -B scripts/build_plugin.py theme`（通过）
- 编译验证：`python -B scripts/build_plugin.py theme --compile`（通过，portable EL0，`required=0x370000`）
- 宿主机单测：`python -B -m unittest discover -s plugins/theme/tests -v`（通过，5/5，含 `plugin.json`/`README.md` 校验、SDK ABI 对齐、无 `../` 越界检查及 6 组 C 行为测试：HIF 校验、`zh_font_send` 边界/重试/回收、旧版 12 B 配置保留 Port autoload、启动与切换重排时序、退出回滚与服务缺失降级、切回 `Nikon 默认` 刷新字体状态）
- 待真机验证项（Nikon Z6III C2.01，`M6GA-Fenestra` v0.4.0-alpha.3 `99d60bb3`）：
  - 单独开关 `中文字体` 加载/卸载 `FONTS/ZH_CN.HIF` 并验证补字效果（如 `厂` 等原厂缺失字）
  - 无字体 `.Z6T` 与 `ZH_CN.HIF` 同时启用时样式与中文字体均正常
  - 含槽位 2 字体的 `.Z6T` 与 `ZH_CN.HIF` 同时启用时显示 `字体: 主题优先`，切换回 `Nikon 默认` 后自动恢复 `ZH_CN.HIF`
  - 已应用含字体 `.Z6T` 时在线切换 `中文字体` 的 `revert -> font -> reapply` 时序与菜单稳定性
  - 旧版 12 字节 `THEME.CFG` / `camera.card.config` path 2 升级兼容与开机自动恢复
  - 退出/关机时自动回滚，无 `E9`、无安全模式触发、无多余字体缓存槽位泄露

## 更新日志

### 未发布（仅宿主机验证）

- 原厂仍引用已关闭的中文字体时，逐块比对卡内文件，完整匹配才复用保留的字体。旧版 Port 不支持比对时仍按原流程加载。只有分配预算耗尽才显示“内存不足”。
- 重新读取目录后按主题标识恢复含字体的风格。找不到文件时保留当前风格，重新应用失败时显示实际错误。退出时先撤销占用字体表的风格，再还原本次发布的中文字体。
- 兼容配置服务返回的 12、24 字节记录。中文字体暂时无法加载时保留开关偏好。复查重新打开的主题布局和图标范围，拒绝超界数据并中止事务。
- 新增宿主测试覆盖目录重排、文件移除、偏好保留、退出顺序和实际主题读取与发送。
- 修复 `fxhost` 将 `z63.file` 的非空读取误判为文件结束的问题。文件服务临时忙时重试，只读时不发起写入打开请求。

### v0.4.0 (2026-12-26)

- 整合原 `zh_font` 插件到 `plugins/theme/`，声明 `"conflicts": ["zh_font"]`，菜单扩展为 5 行（风格、中文字体、重新读取、风格状态、字体状态）。
- 适配 `M6GA-Fenestra` v0.4.0-alpha.3（`99d60bb3`）：移除已失效的 `camera.plugin.callback` / `z63.gate` 依赖，内置自包含 `port_assets_font.h` 与最新版 `port_ui_theme.h`。
- 绕过 `z63_font_runtime.c` 中 `FILE_SIZE` 恒返回 0 与 `FILE_READ` 忽略偏移的问题，改用 `card.files` 随机读取并校验 `FONTS/ZH_CN.HIF` 后再写入 `camera.assets.font`。
- 明确 `.Z6T` 主题字体与 `ZH_CN.HIF` 优先级与切换重排时序（`revert -> font -> reapply`），避免字体表基准错位。
- 公共宿主库（`include/common/*`、`src/common/*`）同步到 `plugins/grid_unlock/` 最新版，保留 `theme` 专用 `fxhost_config.h`（24 KiB 栈 / 4 KiB 日志）。
- 补齐 `Makefile`、5 节中文 `README.md` 与宿主机单元测试（`tests/test_theme_host.py`）。
