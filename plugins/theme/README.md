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
  - 界面风格放入 `FENESTRA/THEMES/<id>/THEME.Z6T`。先扫描一级主题目录，再扫描旧 `THEMES/*.Z6T`。同一主题标识只显示第一份，合计最多 32 个。目录名限 1–24 个 ASCII 字母、数字、短横线或下划线。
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

### 制作主题

在 M6GA-Installer 的「主题」页新建或打开 `theme.json`，添加颜色、动画、双语菜单文字或工程内的图片和字体。选择电脑上的空目录导出，得到带目录的分发 ZIP 和独立主题文件。相机只读取编译结果，工程、索引和原始素材留在电脑上。未指定的外观使用原厂资源。

开发者可以在 `plugins/theme/tools` 执行以下命令。`PORT` 替换为配套的 Port 源码目录。

```sh
python -B resource_index.py --port PORT -o index.json
python -B resource_index.py --port PORT -q PHOTO_AF
python -B resource_index.py --port PORT --data RECORDS --base BASE -q icon:100
python -B resource_index.py --port PORT --data RECORDS --base BASE -q color:39
python -B resource_index.py --port PORT --map bindings.json --theme carbon.json -o theme.json
```

`bindings.json` 给已确认的资源编号起名。`carbon.json` 用这些名字描述样式，生成的 `theme.json` 可用 Installer 打开。要移动控件，还需提供与该版本匹配的本地屏幕记录和起始地址，见 `resource_index.py --help` 与 `title.json`。未经确认的元素、图标或调色板槽位不会自动推断。索引只作本地开发使用。

`RECORDS` 为自备的本地资源数据，`BASE` 是首字节对应的地址。工具对完整表做 CRC 校验。`icon:N` 返回蒙版标志，数据包含对应 PNG 头时还显示宽、高、位深、颜色类型。`color:N` 和 `gradient:N` 返回 RGBA 值。工具不导出原厂图像。

### 兼容与限制

- 支持 Z6T v1–v4。包含菜单文案或动画时，Installer 输出 v5，在图标目录与图标数据之间写入 `UXT1`、两个小端 32 位计数、记录区 CRC32、最多 8 个 `ThemeText` 和 8 个 `PortThemeMotionItem`。缺少动态配色能力的 Port 在应用前拒绝该动画主题。
- 文字通过 `z63.menu` v3 按组、页、原厂行号覆盖中英文标题和帮助，仅影响参与菜单投影的行。全局系统消息与专用绘制界面不适用。文案批次成功后才提交主题，后续失败时尝试恢复前一批文案。两个服务各自提交，不能保证跨服务同时可见。切回默认或停用时注销覆盖。
- 动画由 Port 服务时钟更新已配置的普通颜色槽位，按原厂重绘节奏呈现。共享同一槽位的控件会一起变色。未改变系统转场、输入处理和拍摄行为。支持原有元素横竖屏矩形调整，不能新增任意控件。

## 测试记录

- 构建校验：`python -B scripts/build_plugin.py theme`（通过）
- 编译验证：`python -B scripts/build_plugin.py theme --compile`（通过，portable EL0，`required=0x370000`）
- 宿主机单测使用 `python -B -m unittest discover -s plugins/theme/tests -v`。配套 Port 源码及 Carbon 导出文件参与的 13 项测试通过，覆盖新旧格式、混合目录扫描、资源索引、菜单批处理、主题提交失败回退、HIF 校验与切换。
- 待真机验证项（Nikon Z6III C2.01，`M6GA-Fenestra` v0.4.0-alpha.3 `99d60bb3`）：
  - 单独开关 `中文字体` 加载/卸载 `FONTS/ZH_CN.HIF` 并验证补字效果（如 `厂` 等原厂缺失字）
  - 无字体 `.Z6T` 与 `ZH_CN.HIF` 同时启用时样式与中文字体均正常
  - 含槽位 2 字体的 `.Z6T` 与 `ZH_CN.HIF` 同时启用时显示 `字体: 主题优先`，切换回 `Nikon 默认` 后自动恢复 `ZH_CN.HIF`
  - 已应用含字体 `.Z6T` 时在线切换 `中文字体` 的 `revert -> font -> reapply` 时序与菜单稳定性
  - 旧版 12 字节 `THEME.CFG` / `camera.card.config` path 2 升级兼容与开机自动恢复
  - 退出/关机时自动回滚，无 `E9`、无安全模式触发、无多余字体缓存槽位泄露

## 更新日志

### v0.5.1 (2026-12-28)

- [fixed] 修正 `plugin.json` 扩展菜单路径为实际显示的「设定 › 扩展功能 › 系统设置 › 显示风格」，日志版本串更新为 `theme 0.5.1`。
- [compat] 中文字体开关反复启用报 `zh_font failed -6` 的根因在 Port 侧：`camera.assets.font` 仅 2 个保留块且未回收已不在固件缓存中的闲置块。需搭配回收闲置字体块的 Port 验证（另需完整复制第三轮包的 `FENESTRA/THEMES` 目录，包内 `THEME.Z6T` 与内嵌 `ZH_CN.HIF` 均已核对存在且版本为 0.5.x）。

### v0.5.0 (2026-12-28)

- 开发版，未真机验收。支持目录主题、资源索引、具名样式转换、双语原厂菜单文字及普通颜色过渡与往返动画。扩展功能总开关仍默认关闭。
- 宿主测试可指定 `FENESTRA_SDK_DIR` 和 `THEME_PORT` 为配套 Port 源码目录，`THEME_CARBON_Z6T` 为 Installer 中 Carbon 示例导出的文件，验证从读包到事务失败回滚。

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
