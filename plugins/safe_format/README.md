# safe_format

“格卡保护”的菜单开关，默认关闭。判断和保护都在 Port 里，见 Fenestra 仓库的 `docs/z63-safe-format.md`。

- 打开后，格式化带 `FENESTRA` 文件夹的卡只清空 `DCIM` 和 `MISC`，插件和其他文件夹保留。CFexpress 卡和 SD 卡都适用。
- 没有 `FENESTRA` 文件夹的卡照原厂格式化。
- 要真正格式化带插件的卡，先关掉这个开关。
- 需要修复过的 Port（safe-format-fix-20261223 系列分支）。旧 Port 上打开它不起作用。
- 只在模拟器里测过，没有上过真机。
