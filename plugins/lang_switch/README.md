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
- 菜单位置：设定 -> 扩展功能 -> 系统设置 -> **语言切换**（两行：语言、状态）
- 预设循环（按 OK 切换）：
  1. 关闭（机身默认）
  2. 仅解锁 36 种语言
  3. 简体中文（zh-CN）
  4. 繁體中文（zh-TW）
  5. English
  6. 日本語
- 配置文件与日志：`LANG.CFG`（预设模式保存单数字 `"0..5"`；在解锁状态下通过原厂 36 种语言菜单手选语言后，约 1 秒内自动记忆为 `"1 <prop_hex> <locale_dec>"` 并在下次开机自动恢复；需支持 `LANG_SET_CUSTOM`）、`LANG_SWITCH.LOG`（启动状态日志）
- 停用与回滚：在菜单中切回“关闭”或关闭扩展功能总开关 / 关机卸载时，自动调用 `LANG_RESTORE` 还原开机时的原厂 RAM 语言设置，且**不会**覆盖 `LANG.CFG`

## 测试记录

- 宿主机测试：`python3 -B -m unittest discover -s plugins/lang_switch/tests -v`（通过，3/3，含 9 项 C 断言：默认关闭与还原、6 档循环、手选记忆与开机恢复、`unlocked==0` 回滚保护、旧版 Port `FX_ARGUMENT` 降级兼容）
- 构建校验：`FENESTRA_SDK_DIR=../M6GA-Fenestra make plugins PLUGINS=lang_switch`（通过，portable EL0，`required=0x370000`）
- 真机测试（Nikon Z6III C2.01，SD 卡 `B:` 槽，`M6GA-Fenestra` v0.4.0-alpha.2-dev）：
  - 冷启动加载与 `LANG.CFG` 自动恢复：通过（2026-12-26）
  - 6 档切换即时刷新与 36 种语言解锁：通过（2026-12-26）
  - 关机清理 `B_236BBD.FLG` 与重启重新加载：通过（2026-12-26）
  - 卡槽读写（`LANG.CFG` / `LANG_SWITCH.LOG`）：通过（2026-12-26）
  - 关闭总开关自动回滚：已合入新菜单设计（默认常开），待单独验证

## 更新日志

### 未发布（仅宿主机验证）

- 仅在语言设置得到确认后保存。应用失败保留原手选配置，手选或预设保存失败时提示“已生效, 未保存”。宿主测试覆盖这两类失败及旧版服务降级。
- 修复 `fxhost` 将 `z63.file` 的非空读取误判为文件结束的问题。文件服务临时忙时重试，只读时不发起写入打开请求。

### v0.1.0 (2026-12-25)

- 初始版本，接入 M6GA-Plugins v1 规范与 `M6GA-Fenestra` v0.4.0-alpha.1。
- 移除未使用的 `preset_to_idx()`；在 `LANG_SET` 失败时补调 `LANG_STATUS` 获取准确的失败原因（如 `LANG_TAKEN`）。
- 支持自动记忆原厂 36 种语言菜单中手选的 `(prop, locale)` 并写入 `LANG.CFG`（配合 `LANG_SET_CUSTOM` 开机自动恢复，旧版 Port 自动降级为仅解锁）。
- 随插件内置 `port_language.h` 线协议头文件与宿主机单元测试。
