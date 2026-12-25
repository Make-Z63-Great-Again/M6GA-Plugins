# lang_switch（语言切换）

仅在内存中切换尼康 Z6III（C2.01）菜单语言并解锁设定菜单里的全部 36 种语言选项，不写 SNOR / Flash / NVM。

- 菜单：设定菜单 › 扩展功能 › 系统与调试 › **语言切换**，两行：语言、状态。
- 选项：关闭（机身默认）、仅解锁 36 种语言、简体中文、繁體中文、English、日本語。
- 卡上的文件：`LANG.CFG` 设置，`LANG_SWITCH.LOG` 日志。
- 卸载或关闭时自动还原为开机时的原厂 RAM 语言设置。
- 需要 `camera.system.language` v1、`card.files`（写入）和 `z63.menu`。

构建：`python -B scripts/build_plugin.py lang_switch --compile`（需要 `FENESTRA_SDK_DIR`）。
