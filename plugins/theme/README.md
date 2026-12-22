# theme

更换尼康 Z6III（C2.01）自己的界面：图标、配色、字体、画面元素的位置和菜单背景图。功能默认不起作用：没有选过风格时，相机界面不做任何改动。

- 风格文件：`A:\FENESTRA\THEMES\*.Z6T`，用独立仓库 z6iii-theme-loader 的 `pc/z6theme.py` 制作。
- 菜单：系统类里的“显示风格”页。按 OK 换下一个风格，停止按键约 1 秒后生效；转一圈回到“Nikon 默认”。
- 选择保存在插件自己的设置记录里（`camera.card.config` 的 path 2），开机后自动应用。
- 插件只读取和检查风格文件；界面的表、钩子和恢复都由 Port 的 `camera.ui.theme` 负责（`include/port_ui_theme.h`）。插件停止或出错时，Port 自动换回原厂界面。

构建：`python -B scripts/build_plugin.py theme --compile`（需要 `FENESTRA_SDK_DIR`）。
