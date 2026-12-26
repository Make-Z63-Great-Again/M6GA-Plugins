# 语言切换（lang_switch）

仅在内存中切换 Nikon Z6III（C2.01）菜单语言并解锁设定菜单里的全部 36 种语言选项，不写 SNOR / Flash / NVM。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 依赖服务：`card.files`、`camera.system.language` v1、`z63.menu`
- 冲突插件：无
- 闪存 / NVM：不写入，仅会话级 RAM 生效

## 功能与使用

- `make pack` 使用 FAT32 短文件名 `FENESTRA/PLUGINS/langsw.wlm`。独立构建仍生成 `lang_switch.wlm`。
- 扩展功能菜单（仅开关）：设定 -> 扩展功能 -> 系统设置 -> **语言解锁**（直接显示开关和只读状态，无子页）
  - **语言解锁**：按 OK 切换 **开启 / 关闭**
- 原厂菜单位置（选择内容）：开启后，直接回原厂 **设定菜单 › 语言（Language）** 选择全部 36 种语言
- i 菜单入口：无
- 配置文件与日志：`LANG.CFG`（仅开关为 `"0\r\n"` / `"1\r\n"`；在解锁状态下通过原厂 36 种语言菜单手选语言后，约 1 秒内自动记忆为 `"<0|1> <prop_hex> <locale_dec>\r\n"` 并在下次开启/开机自动恢复；兼容旧版 `"2..5\r\n"` 与 `"0 <2..5>\r\n"`；需支持 `LANG_SET_CUSTOM`）、`LANG_SWITCH.LOG`（启动状态日志）
- 停用与回滚：在菜单中切回“关闭”或关闭扩展功能总开关 / 关机卸载时，自动调用 `LANG_RESTORE` 还原开机时的原厂 RAM 语言设置，且保留已记忆的语言选择

## 测试记录

- 宿主机测试：`python3 -B -m unittest discover -s plugins/lang_switch/tests -v`（通过，3/3，含 9 项 C 断言：默认关闭与还原、两态开关、手选记忆与开机恢复、`unlocked==0` 回滚保护、旧版 Port `FX_ARGUMENT` 降级兼容）
- 构建校验：`FENESTRA_SDK_DIR=../M6GA-Fenestra make plugins PLUGINS=lang_switch`（通过，portable EL0，`required=0x370000`）
- 真机测试（Nikon Z6III C2.01，SD 卡 `B:` 槽，`M6GA-Fenestra` v0.4.0-alpha.2-dev）：
  - 冷启动加载与 `LANG.CFG` 自动恢复：通过（2026-12-26）
  - 6 档切换即时刷新与 36 种语言解锁：通过（2026-12-26）
  - 关机清理 `B_236BBD.FLG` 与重启重新加载：通过（2026-12-26）
  - 卡槽读写（`LANG.CFG` / `LANG_SWITCH.LOG`）：通过（2026-12-26）
  - 关闭总开关自动回滚：已合入新菜单设计（默认常开），待单独验证

## 更新日志

### v0.1.2 (2026-12-26)

- 分类页直接注册开关和只读状态，移除子页及模拟选择项。语言仍在原厂设定菜单选择，保留 36 种语言解锁及旧版配置记忆。旧版无菜单 v2 时使用标准开关。待真机复验。

### v0.1.1 (2026-12-26)

- 按 `AGENTS.md` §0 调整菜单职责边界：扩展功能菜单仅保留「语言解锁: 开启 / 关闭」开关与状态，不再提供 6 档预设循环；具体语言选择统一在原厂「设定菜单 › 语言」完成并自动记忆到 `LANG.CFG`。
- 保留 `390aba6` 的确认后保存与保存失败提示（`已生效, 未保存`），并兼容旧版 `LANG.CFG` 预设格式（`"2..5"`）。

### 未发布（仅宿主机验证）

- 仅在语言设置得到确认后保存。应用失败保留原手选配置，手选或预设保存失败时提示“已生效, 未保存”。宿主测试覆盖这两类失败及旧版服务降级。
- 修复 `fxhost` 将 `z63.file` 的非空读取误判为文件结束的问题。文件服务临时忙时重试，只读时不发起写入打开请求。

### v0.1.0 (2026-12-25)

- 初始版本，接入 M6GA-Plugins v1 规范与 `M6GA-Fenestra` v0.4.0-alpha.1。
- 移除未使用的 `preset_to_idx()`；在 `LANG_SET` 失败时补调 `LANG_STATUS` 获取准确的失败原因（如 `LANG_TAKEN`）。
- 支持自动记忆原厂 36 种语言菜单中手选的 `(prop, locale)` 并写入 `LANG.CFG`（配合 `LANG_SET_CUSTOM` 开机自动恢复，旧版 Port 自动降级为仅解锁）。
- 随插件内置 `port_language.h` 线协议头文件与宿主机单元测试。
