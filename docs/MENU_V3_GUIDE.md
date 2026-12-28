# `z63.menu` v3（`z63.menu3`）插件接入指南

本文面向插件开发者，说明如何在遵守 [AGENTS.md](../AGENTS.md) §0 的前提下，使用 `z63.menu` v3 声明式原生菜单抽象原语把功能真正融入尼康 Z6III 原厂菜单与 `i` 菜单。底层 ABI、容量池、条件求值与 Port 运行时契约的权威参考见配套仓库 `M6GA-Fenestra` 的 `docs/dev/MENU-V3-NATIVE-PRIMITIVES.md`。

---

## 1. v2 与 v3 选型决策表

「扩展功能」分类页只允许放功能总开关与必要的只读状态；选择内容必须进入原厂操作流。

| 场景 | 选用协议 | 常用原语 / 位置 |
| --- | --- | --- |
| 「扩展功能」分类总开关 / 只读状态 | `z63.menu` v2 | `FX_Z63_MENU_PLACE_CAT_*` + `TOGGLE` / `STATUS` |
| 与原厂选项并列的互斥单选（如 N-RAW 精细/基本、S-Log3/Log3G10、R3D NE） | `z63.menu` v3 | `FX_Z63_MENU3_MUTEX_OPTION`（加 `FLAG_KEEP_GATE`） |
| 给原厂父行右侧显示当前生效的扩展值 | `z63.menu` v3 | `FX_Z63_MENU3_BADGE_BIND`（联动 `MUTEX_OPTION` 或静态标签） |
| 给原厂已有行挂载右键二级设置子页（如 LUT 设置） | `z63.menu` v3 | `FX_Z63_MENU3_ATTACH_SUBPAGE` |
| 原厂确无对应控件时，在最贴近原生页插入行/子页入口 | `z63.menu` v3 | `FX_Z63_MENU3_INSERT_ROW`（`POS_BEFORE` / `POS_AFTER` / `POS_APPEND`） |
| 带单位的步进数值调节 | `z63.menu` v3 | `FX_Z63_MENU3_VALUE_SLIDER` |
| 最多 16 项的分块动态列表 | `z63.menu` v3 | `FX_Z63_MENU3_LIST_EXTEND`（`LIST_CHUNK = 8`） |
| 动态隐藏/禁用原厂行或覆盖其标题与 `?` 帮助 | `z63.menu` v3 | `FX_Z63_MENU3_ROW_STATE` / `FX_Z63_MENU3_OVERRIDE_TEXT` |
| 同步绑定 `i` 菜单入口 | `z63.menu` v3 | `FX_Z63_MENU3_IMENU_BIND` |
| 感知原生页进入/退出以按需刷新状态 | `z63.menu` v3 | `FX_Z63_MENU3_PAGE_HOOK` |
| 绑定机身自定义快捷键 | `z63.menu` v3 | `FX_Z63_MENU3_KEY_SHORTCUT` |

> `z63.menu` v3 在 Port 端会硬拒绝 `group == 2 && 0x7000 <= page_id < 0x7080` 的扩展功能分类页请求，任何业务选择项只能挂在原厂页。

---

## 2. 头文件自包含规范

遵守仓库「一插件一目录、禁止跨插件依赖」硬约束：

1. 使用 v3 的插件必须在自己的 `plugins/<id>/include/fenestra_z63_menu3.h` 中维护一份与 `M6GA-Fenestra/src/platform/z63_c201/z63_menu3_abi.h` **字节布局完全一致**的头文件。
2. 保留全部 `_Static_assert` 尺寸断言（例如 `FxZ63Menu3Mutex == 360u`、`FxZ63Menu3Insert == 480u`、`FxZ63Menu3SetValue == 8u`），确保编译器在错位时直接报错。
3. 严禁把固件绝对地址、原厂镜像文件名或本机绝对路径写进插件头文件或源码；只允许引用语义页/行 ID（如 `2:0x0119`、`0x31b5`、`0x31e2`）。

---

## 3. 标准接入五步流程

所有调用继续复用 `FX_Z63_MENU_BINDING`，命令字为 `FX_Z63_M3_CMD(op) = FX_Z63_MENU3_VERSION * 256u + op`（`768..785`），遵循两段式提交 + 下一次入口 `fx_sdk_take()`。

### 第 1 步：用 v2 注册扩展总开关

先打开 `z63.menu` 并用 v2 在 `FX_Z63_MENU_PLACE_CAT_*` 注册唯一总开关（`toggle`）或只读状态（`status`）。未打开开关时，不得向原厂页注册业务选择项。

### 第 2 步：探测 v3 能力并优雅降级

在开关开启态下，发送 `FX_Z63_M3_CMD(FX_Z63_MENU3_QUERY_CAPS)`（或直接尝试首次注册）。若旧版 Port 返回 `FX_CAPABILITY` 或 `FX_ARGUMENT`，标记不支持 v3 并停止重试，保持插件总开关可见但避免无限轮询。

### 第 3 步：声明原生菜单项（多行优先用原子事务）

当插件需要同时挂接多个互斥项、徽章或子页时，建议使用事务避免半成品菜单：

1. `FX_Z63_MENU3_BATCH_BEGIN`（若他方占用事务返回 `FX_BUSY`，退避重试）；
2. 依次注册所需原语（单事务最多 `16` 次操作）；
3. 全部成功后 `FX_Z63_MENU3_BATCH_COMMIT`；任一步失败则 `FX_Z63_MENU3_BATCH_ABORT`。

在 `2:0x0119`（N-RAW 品质）等通用单选拼接页上，通过 `anchor_row_id` + `FX_Z63_M3_FLAG_POS_BEFORE` / `POS_AFTER` 把扩展档位插入原厂顺序之中，并默认保持点击后返回上级（不要轻易加 `FX_Z63_M3_FLAG_NO_BACK`）。

### 第 4 步：业务状态回写与事件消费

1. **回读后同步 UI**：每次通过底层业务服务确认实际状态变化后，调用 `FX_Z63_MENU3_SET_VALUE`（`FxZ63Menu3SetValue {handle, value}`）同步界面：
   - 对 `MUTEX_OPTION`，`value` 仅传 `0` 或 `1`（切勿把它当成子页句柄）；置 `1` 时若条件不满足会返回 `FX_STATE`。
2. **消费事件队列**：定期调用 `FX_Z63_MENU3_POLL_EVENT`（空队列返回 `FX_EMPTY`）：
   - 收到 `EV_MUTEX_SELECT` 后调用业务服务，待读回确认成功再 `SET_VALUE(1)`；
   - 收到 `EV_STOCK_SELECT` 后恢复原厂业务策略；若注册时带了 `FX_Z63_M3_FLAG_KEEP_GATE` 且 `ev.value == 1`，**保留扩展总开关为开启**。

### 第 5 步：停用与安全回滚

当用户关闭扩展总开关或插件收到 `FX_EVENT_STOP` 时：

1. 按已持有句柄逐一发送 `FX_Z63_MENU3_UNREGISTER`——**注意请求体是 4 字节 `uint32_t handle`**（与 v2 的 8 字节 `{handle, 0}` 不同）；
2. 将已修改的原厂业务策略恢复默认并等待回读确认；
3. 插件若意外崩溃或 detach，Port 也会按 `token` 自动清理全部 v3 绑定并回滚未提交事务。

---

## 4. 当前 Port 真实接线范围提醒

编写插件前请确认目标原语/条件在当前配套 Port 上是否已全链路消费，避免空依赖：

- **`LIST_EXTEND`**：`FX_Z63_M3_LIST_GENERIC (0)` 已接入通用列表页；具名容器 `GRID_STILL / GRID_VIDEO / LANGUAGE / SHUTTER_SOUND / PICTURE_CTRL / CUSTOM_WB (1..6)` 注册表已就绪，具体原厂容器接线前不要假设已渲染。
- **`KEY_SHORTCUT`**：当前 `z63_features.c` 已接线 `FX_Z63_M3_KEY_FN3`（`CTX_ANY`）；其他按键常量尚未接线。
- **`IMENU_BIND`**：当前 `imenu_strip.c` 已接线视频 `i` 菜单（`FX_Z63_M3_IMENU_VIDEO`）；照片与回放 `i` 菜单按需接线。
- **`BADGE_BIND`**：原厂动态文本槽（`src == 3 && slot <= 0x12b`）仅接受 ASCII；`src == 2` 文本 ID 槽支持 UTF-16LE。
- **条件谓词 `FxZ63Menu3Cond`**：`MASTER_ON`、`FEATURE_GATE_ON`、`RECORDING_*`、`PARENT_ROW_EQ`、`VIDEO_FILE_TYPE_*`、`VIDEO_TONE_*`、`AF_SUBJECT_EQ`、`LOCALE_EQ`、`ROW_VALUE_EQ` 已实时供给；`PHOTO_AREA_*`、`PHOTO_QUALITY_EQ`、`AF_MODE_EQ`、`PLAYBACK_MODE` 当前在 `m3_read_facts()` 中暂为 `0`，使用前须先向 Port 侧补齐实时读数。

---

## 5. 与 `plugin.json`、`README.md` 及 `?` 帮助的一致性

1. `plugin.json`（`m6ga.plugin/v2`）中 `menus.extensions_switch` 仅允许 `toggle` 或 `status`，不得出现选择项。
2. `menus.native_menus[]` 中记录的原厂路径、控件类型和 `i` 菜单路径必须与代码中实际注册的 v3 `group:page_id` 与行为一致。
3. 若因 Port 尚未提供某原厂挂点/条件读数而暂时阻塞，必须在 `README.md` 中如实写明「阻塞待验收」，禁止退回 `CAT_*` 假装完成。
4. 所有 `title_zh` / `title_en`、`help_zh` / `help_en` 必须先清零缓冲并 NUL 结尾；`?` 帮助说明简洁直白、不超过 `30` 个 UTF-16 字符（并注意结构体上限 `FX_Z63_MENU3_HELP_UTF16 = 32`，含 NUL）。
5. 宿主机测试应覆盖：不支持 v3 时的降级、注册顺序与 `anchor_row_id`、点击互斥项并回读确认、`EV_STOCK_SELECT` 恢复原厂但保留开关、关闭开关或 `STOP` 时 4 字节 `UNREGISTER`。
